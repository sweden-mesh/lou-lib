#pragma once

// OTA update mode (lou-23rc2, docs/ota.md): `ota update` reboots the node into a boot that
// starts only the network link and the download, so no TLS fetch ever shares the heap with
// the MQTT sessions. The decisions, the one-shot trigger kept in RTC memory and the result
// kept in NVS are here; ESP32ManifestOTA.cpp does the I/O. Host-tested in test_ota_auto
// (test_ota_update_mode.cpp).

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "ForkArrival.h"

// A board without PSRAM running two TLS sessions has no room for a third handshake (40-50 KB,
// one 16 KiB record buffer) nor, once fragmented, for the 24 KiB task stack: in the field
// "OTA task spawn failed" and "manifest HTTP -1" (Heltec V3, WSL3). There the manifest is
// read only in update mode.
static inline bool otaDryRunNeedsUpdateMode(bool has_psram, int tls_sessions) {
  return !has_psram && tls_sessions >= 2;
}

// Any reboot from an image still pending verification rolls it back (ESP-IDF marks it
// aborted), so update mode starts only from a proven image, or one with no state at all
// (flashed by cable). Marking it valid first would defeat the proof rule.
static inline const char* otaUpdateModeRefusal(bool image_pending) {
  return image_pending ? "ERR: this image is not proven yet and a reboot now would roll it "
                         "back; ota update once it is marked valid"
                       : NULL;
}

// ---- The trigger: one RTC_NOINIT record, read and cleared first thing at boot --------------
// It survives esp_restart() but not a power cut, after which the record is garbage and fails
// its check: a power cut always boots normally. A spent trigger keeps its counter, so the next
// request while power holds is numbered after it.
#define OTA_UM_TRIGGER_MAGIC 0x55504421u   // "UPD!"
#define OTA_UM_TRIGGER_SPENT 0x55504400u
#define OTA_UM_TRIGGER_ENDED 0x55504445u   // the update mode wrote its result before it restarted
#define OTA_UM_CHANNEL_MAX   7

// `ota switch base|full` (LOU-BASE-5): the bit beside the channel (0-3) that asks for this
// board's other image. An Observer board has two: base, and the full one with every feature.
#define OTA_UM_SWITCH      0x04
#define OTA_UM_BASE        "base"
#define OTA_UM_FULL        "asarrc"

static inline uint8_t otaUmChannelOf(uint8_t requested) { return requested & (OTA_UM_SWITCH - 1); }

// The image a switch from one of own_token leads to.
static inline const char* otaSwitchTarget(const char* own_token) {
  return own_token != NULL && strcmp(own_token, OTA_UM_BASE) == 0 ? OTA_UM_FULL : OTA_UM_BASE;
}

// own_variant (`<env>-<own token>`) with the target's token instead, the name its manifest has.
// False, and nothing to ask for, when it does not end in the own token or does not fit.
static inline bool otaSwitchVariant(const char* own_variant, const char* own_token,
                                    char* out, size_t out_size) {
  if (out == NULL || out_size == 0) return false;
  out[0] = 0;
  if (own_variant == NULL || own_token == NULL || !own_token[0]) return false;
  const size_t lv = strlen(own_variant), lt = strlen(own_token);
  if (lv < lt + 2 || own_variant[lv - lt - 1] != '-' || strcmp(own_variant + lv - lt, own_token) != 0) return false;
  const int n = snprintf(out, out_size, "%.*s%s", (int)(lv - lt), own_variant, otaSwitchTarget(own_token));
  if (n > 0 && (size_t)n < out_size) return true;
  out[0] = 0;
  return false;
}

// What `ota switch <arg>` answers. True when the switch is to be made. plane_on: signed commands
// are answered now, and end with base.
static inline bool otaSwitchAsk(const char* arg, const char* own_token, bool plane_on, char* reply, size_t size) {
  const bool base = arg != NULL && strcmp(arg, "base") == 0, full = arg != NULL && strcmp(arg, "full") == 0;
  if (!base && !full) {
    snprintf(reply, size, "ERR: usage ota switch base|full (without or with auto-reply, remote control, auto-scope)");
    return false;
  }
  const bool own_base = strcmp(otaSwitchTarget(own_token), OTA_UM_FULL) == 0;
  if (base == own_base) {
    snprintf(reply, size, "OK: this node already runs %s; nothing changed", own_base ? "base" : "an image with features");
    return false;
  }
  snprintf(reply, size, "Switching to %s: rebooting into update mode (~1 min offline). %s", base ? "base" : "full",
           full ? "Auto-reply and remote control start off."
                : plane_on ? "Remote control ends with it; back only over USB or an admin login."
                           : "Check 'get ota' and 'ver' after.");
  return true;
}

struct OtaUmTrigger {
  uint32_t magic;
  uint8_t channel;
  uint8_t counter;
  uint16_t check;
};

static inline uint16_t otaUmTriggerCheck(uint32_t magic, uint8_t channel, uint8_t counter) {
  return (uint16_t)~(((uint16_t)counter << 8 | channel) ^ (uint16_t)(magic >> 16) ^ (uint16_t)magic);
}

static inline bool otaUmTriggerChecks(const OtaUmTrigger& t) {
  return (t.magic == OTA_UM_TRIGGER_MAGIC || t.magic == OTA_UM_TRIGGER_SPENT ||
          t.magic == OTA_UM_TRIGGER_ENDED) &&
         t.channel <= OTA_UM_CHANNEL_MAX && t.counter != 0 &&
         t.check == otaUmTriggerCheck(t.magic, t.channel, t.counter);
}

// The record to write just before the restart.
static inline OtaUmTrigger otaUmTriggerArm(const OtaUmTrigger& prev, uint8_t channel) {
  OtaUmTrigger t;
  t.magic = OTA_UM_TRIGGER_MAGIC;
  t.channel = channel <= OTA_UM_CHANNEL_MAX ? channel : 0;
  t.counter = otaUmTriggerChecks(prev) && prev.counter != 0xFF ? (uint8_t)(prev.counter + 1) : 1;
  t.check = otaUmTriggerCheck(t.magic, t.channel, t.counter);
  return t;
}

// At boot: true when this boot is update mode, with the channel and the request's number.
// Only a software restart counts (a panic or watchdog after the trigger was written boots
// normally). The record is spent in every case, so a crash in update mode cannot loop.
static inline bool otaUmTriggerTake(OtaUmTrigger* t, bool software_reset, uint8_t* channel,
                                    uint8_t* counter) {
  if (t == NULL) return false;
  const bool armed = t->magic == OTA_UM_TRIGGER_MAGIC && otaUmTriggerChecks(*t);
  if (armed) {
    t->magic = OTA_UM_TRIGGER_SPENT;   // spent and ended records stay as they are
    t->check = otaUmTriggerCheck(t->magic, t->channel, t->counter);
  } else if (!otaUmTriggerChecks(*t)) {
    memset(t, 0, sizeof(*t));
  }
  if (!armed || !software_reset) return false;
  if (channel) *channel = t->channel;
  if (counter) *counter = t->counter;
  return true;
}

// The update mode wrote its result: what is left is no longer an update mode in progress.
static inline void otaUmTriggerEnd(OtaUmTrigger* t) {
  if (t == NULL || !otaUmTriggerChecks(*t)) return;
  t->magic = OTA_UM_TRIGGER_ENDED;
  t->check = otaUmTriggerCheck(t->magic, t->channel, t->counter);
}

// At boot, before otaUmTriggerTake: an update mode that began (spent) but never wrote its
// result (not ended), followed by a panic or watchdog reset, died where it ran. True once,
// with its number; the record is ended, so the next reset does not report it again.
static inline bool otaUmTriggerCrashed(OtaUmTrigger* t, bool crash_reset, uint8_t* counter) {
  if (t == NULL || !crash_reset || t->magic != OTA_UM_TRIGGER_SPENT || !otaUmTriggerChecks(*t)) {
    return false;
  }
  if (counter) *counter = t->counter;
  otaUmTriggerEnd(t);
  return true;
}

// ---- The boot itself ------------------------------------------------------------------------
// ESPHome's safe mode gives up after 5 minutes. A 1.3 MB image over a slow link takes about
// two; the network wait and three TLS handshakes per fetch fit in the rest.
#define OTA_UM_DEADLINE_MS 360000UL

static inline bool otaUmDeadlinePassed(uint32_t started_ms, uint32_t now_ms) {
  return (uint32_t)(now_ms - started_ms) >= OTA_UM_DEADLINE_MS;
}

// ---- How it ended, and where ---------------------------------------------------------------
enum OtaUmOutcome : uint8_t {
  OTA_UM_WRITTEN = 1,   // the new image is written, verified and made bootable
  OTA_UM_CURRENT,       // nothing to take (up to date, older, not this node's)
  OTA_UM_FAILED,
  OTA_UM_DEADLINE,
};

enum OtaUmStep : uint8_t {
  OTA_UM_STEP_START = 0,   // the task did not start
  OTA_UM_STEP_NETWORK,
  OTA_UM_STEP_MANIFEST,
  OTA_UM_STEP_CHECK,       // signature, combination, partitions, version
  OTA_UM_STEP_DOWNLOAD,
  OTA_UM_STEP_FINISH,      // hash compared, slot made bootable
  OTA_UM_STEP_COUNT
};

static inline const char* otaUmStepName(uint8_t step) {
  static const char* const names[OTA_UM_STEP_COUNT] = {
    "the task start", "the network", "the manifest", "the checks", "the download", "the finish" };
  return step < OTA_UM_STEP_COUNT ? names[step] : "?";
}

#define OTA_UM_TRIED_LEN  48   // the version on offer, as the manifest names it

// What the fetch's return and reply say happened: a refusal that is no fault ("OK: already
// up to date") is not a failure.
static inline uint8_t otaUmOutcomeOf(bool written, const char* reply) {
  if (written) return OTA_UM_WRITTEN;
  return reply && strncmp(reply, "OK:", 3) == 0 ? OTA_UM_CURRENT : OTA_UM_FAILED;
}

// ", largest block 16372 B of 41200 B free", appended when it fits whole.
static inline void otaHeapAppend(char* reply, size_t size, uint32_t free_heap, uint32_t largest) {
  if (reply == NULL || size == 0) return;
  char note[56];
  int n = snprintf(note, sizeof(note), ", largest block %lu B of %lu B free",
                   (unsigned long)largest, (unsigned long)free_heap);
  size_t have = strnlen(reply, size);
  if (have + (size_t)n < size) memcpy(reply + have, note, (size_t)n + 1);
}

// ---- The result: one NVS record, written before every reboot out of update mode ------------
#define OTA_UM_DETAIL_LEN 80

struct OtaUmResult {
  uint8_t outcome;
  uint8_t step;
  uint8_t counter;
  uint32_t largest_block;   // largest free internal block at the last heap note, bytes
  uint32_t free_heap;       // free internal heap then, bytes
  uint32_t elapsed_ms;      // from the update-mode boot to the result
  char tried[OTA_UM_TRIED_LEN];     // the version on offer, once the manifest was read
  char detail[OTA_UM_DETAIL_LEN];   // the reply the fetch ended with
};

#define OTA_UM_RESULT_VER 1
#define OTA_UM_RESULT_LEN (4 + 12 + OTA_UM_TRIED_LEN + OTA_UM_DETAIL_LEN + 1)

static inline void otaUmPut32(uint8_t* p, uint32_t v) {
  p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}

static inline uint32_t otaUmGet32(const uint8_t* p) {
  return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static inline uint8_t otaUmSum(const uint8_t* buf, size_t len) {
  uint8_t s = 0xA5;
  for (size_t i = 0; i < len; i++) s = (uint8_t)((s << 1 | s >> 7) ^ buf[i]);
  return s;
}

static inline void otaUmResultEncode(const OtaUmResult& r, uint8_t buf[OTA_UM_RESULT_LEN]) {
  memset(buf, 0, OTA_UM_RESULT_LEN);
  buf[0] = OTA_UM_RESULT_VER;
  buf[1] = r.outcome;
  buf[2] = r.step;
  buf[3] = r.counter;
  otaUmPut32(buf + 4, r.largest_block);
  otaUmPut32(buf + 8, r.free_heap);
  otaUmPut32(buf + 12, r.elapsed_ms);
  memcpy(buf + 16, r.tried, strnlen(r.tried, OTA_UM_TRIED_LEN - 1));
  memcpy(buf + 16 + OTA_UM_TRIED_LEN, r.detail, strnlen(r.detail, OTA_UM_DETAIL_LEN - 1));
  buf[OTA_UM_RESULT_LEN - 1] = otaUmSum(buf, OTA_UM_RESULT_LEN - 1);
}

static inline bool otaUmResultDecode(const uint8_t* buf, size_t len, OtaUmResult* r) {
  if (buf == NULL || r == NULL || len != OTA_UM_RESULT_LEN || buf[0] != OTA_UM_RESULT_VER ||
      buf[OTA_UM_RESULT_LEN - 1] != otaUmSum(buf, OTA_UM_RESULT_LEN - 1) ||
      buf[1] < OTA_UM_WRITTEN || buf[1] > OTA_UM_DEADLINE || buf[2] >= OTA_UM_STEP_COUNT) {
    return false;
  }
  r->outcome = buf[1];
  r->step = buf[2];
  r->counter = buf[3];
  r->largest_block = otaUmGet32(buf + 4);
  r->free_heap = otaUmGet32(buf + 8);
  r->elapsed_ms = otaUmGet32(buf + 12);
  memcpy(r->tried, buf + 16, OTA_UM_TRIED_LEN);
  r->tried[OTA_UM_TRIED_LEN - 1] = 0;
  memcpy(r->detail, buf + 16 + OTA_UM_TRIED_LEN, OTA_UM_DETAIL_LEN);
  r->detail[OTA_UM_DETAIL_LEN - 1] = 0;
  return true;
}

// A failure waits for its owner: the automatic update does not enter update mode again until
// the result has been read (`get ota`), so a broken release cannot become a reboot a day.
static inline bool otaUmResultHoldsAuto(const OtaUmResult& r) {
  return r.outcome == OTA_UM_FAILED || r.outcome == OTA_UM_DEADLINE;
}

// The same build when the trailing commit hashes agree (7 or 8 hex, as the names carry them).
static inline bool otaUmSameBuild(const char* running, const char* tried) {
  if (running == NULL || tried == NULL) return false;
  const char* a = strrchr(running, '-');
  const char* b = strrchr(tried, '-');
  if (a == NULL || b == NULL) return false;
  a++; b++;
  // Both images of a board carry one commit hash, so after a switch their features tell them apart.
  char ra[FORK_ARRIVAL_TOKEN_MAX], rb[FORK_ARRIVAL_TOKEN_MAX];
  if (forkFeaturesOfVersion(running, ra, sizeof(ra)) && forkFeaturesOfVersion(tried, rb, sizeof(rb)) &&
      strcmp(ra, rb) != 0) return false;
  size_t la = strlen(a), lb = strlen(b);
  size_t m = la < lb ? la : lb;
  return m >= 7 && strncmp(a, b, m) == 0;
}

// The owner's line, without the "> " a reply adds. running is this image's version: a written
// image that is not the one running came back by rollback.
static inline int otaUmResultFormat(const OtaUmResult& r, const char* running, char* buf, size_t len) {
  if (buf == NULL || len == 0) return 0;
  const unsigned secs = (unsigned)(r.elapsed_ms / 1000);
  switch (r.outcome) {
    case OTA_UM_WRITTEN:
      return snprintf(buf, len, "update mode #%u: %s written and verified in %u s%s", r.counter,
                      r.tried, secs, otaUmSameBuild(running, r.tried) ? "" : ", then rolled back");
    case OTA_UM_CURRENT:
      return snprintf(buf, len, "update mode #%u: nothing taken, %s (%u s)", r.counter, r.detail, secs);
    case OTA_UM_DEADLINE:
      return snprintf(buf, len, "update mode #%u: deadline %u s reached at %s, largest block %lu B",
                      r.counter, (unsigned)(OTA_UM_DEADLINE_MS / 1000), otaUmStepName(r.step),
                      (unsigned long)r.largest_block);
    default:
      return snprintf(buf, len, "update mode #%u: failed at %s after %u s: %s", r.counter,
                      otaUmStepName(r.step), secs, r.detail);
  }
}
