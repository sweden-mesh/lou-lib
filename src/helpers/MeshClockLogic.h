#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <helpers/RtcBackup.h>

// The owner's mesh clock (lou-21, L21-I5; operator 2026-11-30: "take time only from nodes of
// the same owner, no vote of strangers"). A node whose clock is set puts a tag in its adverts
// that only a node holding the same command key can make or check: the advert's Feat1 field
// (2 bytes, which stock parsers read and skip, AdvertDataHelpers.h), holding
//
//   SHA-256("mcc3/clock|" || command key || node key || advert timestamp)[0:2]
//
// The advert's signature already proves the node made the timestamp; the tag says that the
// node is the owner's, and as the timestamp is inside it, it cannot be copied into another
// advert. A node of the same owner then takes the advert's time: always while its own clock
// was never set, and forward only, by more than MESH_CLOCK_STEP_SECS, once it is set.
//
// A clock that is ahead comes back by the owner's own signed `time` (L21-A13), or (L24-11) from
// an owner's node whose time is from a time server right now. Such a node makes the tag of every
// advert with an odd timestamp under MESH_CLOCK_NTP_LABEL instead (meshClockNtpAdvert). Feat2 is
// not free for it: auto-scope's fingerprint is there, and companions read it. A node ahead of
// that advert by more than MESH_CLOCK_BACK_SECS takes its time, at most once in
// MESH_CLOCK_BACK_WINDOW_MS. From lou-26 an advert with that tag counts only when it is not older
// than the newest one heard since the start (meshClockIsLive): an old advert, shared by a companion
// or recorded and sent again, has the tag as well. Images before lou-24 read the second tag as no tag: they still take
// time from the even half of those adverts, and as they never make the second tag, nothing they
// send can set a clock back.
//
// A set clock goes forward by more than MESH_CLOCK_FORWARD_SECS only from that tag too (L24-17,
// operator 2026-12-22): with the plain tag the owner's fastest node set the time of all the others.
#define MESH_CLOCK_LABEL       "mcc3/clock|"
#define MESH_CLOCK_NTP_LABEL   "mcc3/clock-ntp|"
#define MESH_CLOCK_FLOOR       1793491200UL   // 2026-11-01: before lou-21 was built, never set
#define MESH_CLOCK_STEP_SECS   120
#define MESH_CLOCK_BACK_SECS   600
#define MESH_CLOCK_FORWARD_SECS  600
#define MESH_CLOCK_LIVE_SECS   600
#define MESH_CLOCK_LIVE_KEPT_SECS  (7 * 86400UL)
#define MESH_CLOCK_BACK_WINDOW_MS  (60UL * 60UL * 1000UL)

#define MESH_CLOCK_TAG_INPUT   (sizeof(MESH_CLOCK_LABEL) - 1 + 32 + 32 + 4)
#define MESH_CLOCK_TAG_MAX     (sizeof(MESH_CLOCK_NTP_LABEL) - 1 + 32 + 32 + 4)

// What the tag hashes, into `msg` (MESH_CLOCK_TAG_MAX bytes); the caller takes SHA-256 of it
// and the first two bytes, little-endian, are the tag. `ntp`: the time-server tag's input.
static inline size_t meshClockTagInput(const uint8_t command_key[32], const uint8_t node_key[32],
                                       uint32_t timestamp, uint8_t* msg, bool ntp = false) {
  const char* label = ntp ? MESH_CLOCK_NTP_LABEL : MESH_CLOCK_LABEL;
  size_t at = strlen(label);
  memcpy(msg, label, at);
  memcpy(&msg[at], command_key, 32); at += 32;
  memcpy(&msg[at], node_key, 32); at += 32;
  msg[at++] = (uint8_t)timestamp;
  msg[at++] = (uint8_t)(timestamp >> 8);
  msg[at++] = (uint8_t)(timestamp >> 16);
  msg[at++] = (uint8_t)(timestamp >> 24);
  return at;
}

// Whether an advert with `stamp` gets the tag: only from a clock that is set, and only when the
// stamp is that clock's time. After a power cut a node sends a stamp up to an hour past the last one
// it saved (UpkeepLogic.h), and holds it until its clock has passed it: that is not the time, and the
// owner's other nodes took it (2026-12-20, two nodes 57 minutes ahead).
static inline bool meshClockOffers(uint32_t clock, uint32_t stamp) {
  return clock >= MESH_CLOCK_FLOOR && stamp >= clock && stamp - clock <= MESH_CLOCK_STEP_SECS;
}

// Whether an advert with `stamp` gets the time-server tag: the time is from a server now, the
// stamp is that time (not held above the clock, UpkeepLogic.h), and it is odd.
static inline bool meshClockNtpAdvert(bool from_server, uint32_t stamp, uint32_t clock) {
  return from_server && stamp == clock && (stamp & 1) != 0;
}

// The time to set from an advert of the same owner with `timestamp`, or 0 to keep the clock.
// `build`: this image's build day (rtcBuildDayEpoch), 0 for none. A time that cannot be the present
// is not taken: one owner node whose clock ran ahead (a companion in 2072, 2026-12-04) would
// otherwise carry the owner's other nodes there, and none of them could be set back by hand.
// `back`: a step back is due (meshClockBackDue); a set clock then also goes back, when it is
// ahead by more than MESH_CLOCK_BACK_SECS. The caller takes a time behind its clock only from an
// advert with the time-server tag.
static inline uint32_t meshClockTake(uint32_t clock, uint32_t timestamp, uint32_t build = 0,
                                     bool back = false) {
  if (timestamp < MESH_CLOCK_FLOOR || !rtcTimePlausible(timestamp, build)) return 0;
  if (clock < MESH_CLOCK_FLOOR) return timestamp;
  if (timestamp > clock + MESH_CLOCK_STEP_SECS) return timestamp;
  return back && clock > timestamp + MESH_CLOCK_BACK_SECS ? timestamp : 0;
}

// Whether taking `take` (meshClockTake) needs the time-server tag: a step back, or a set clock
// going forward by more than MESH_CLOCK_FORWARD_SECS. A clock never set takes either tag.
static inline bool meshClockNeedsServer(uint32_t clock, uint32_t take) {
  if (clock < MESH_CLOCK_FLOOR) return false;
  return take < clock || take > clock + MESH_CLOCK_FORWARD_SECS;
}

// Whether an advert's Feat1 `tag` lets this node take its time: `plain` and `ntp` are the two tags
// it would have from the owner's node. `server`: the step needs the time-server tag
// (meshClockNeedsServer).
static inline bool meshClockTagAccepted(uint16_t tag, uint16_t plain, uint16_t ntp, bool server) {
  return tag == ntp || (!server && tag == plain);
}

// The last step back, owned by the caller: one in MESH_CLOCK_BACK_WINDOW_MS of uptime.
struct MeshClockBack {
  bool done;
  uint32_t at_ms;
  uint16_t times;
};

static inline bool meshClockBackDue(const MeshClockBack* back, uint32_t now_ms) {
  return !back->done || now_ms - back->at_ms >= MESH_CLOCK_BACK_WINDOW_MS;
}

// The newest time-server time heard since the start, owned by the caller; `at_s` is uptime.
struct MeshClockLive {
  uint32_t time;
  uint32_t at_s;
};

// Whether a time-server time heard now is no older than that one with the time that passed since,
// less ten minutes for its way here and a 64th for an uptime counter that runs fast. A newer one is
// kept in its place. The first one counts, and the first after seven days: a server that was wrong,
// and ahead, must not shut the right time out for longer.
static inline bool meshClockIsLive(MeshClockLive* live, uint32_t time, uint32_t now_s) {
  const uint32_t passed = now_s - live->at_s;
  if (live->time == 0 || passed > MESH_CLOCK_LIVE_KEPT_SECS || time >= live->time + passed) {
    live->time = time;
    live->at_s = now_s;
    return true;
  }
  return time + MESH_CLOCK_LIVE_SECS + passed / 64 >= live->time + passed;
}

static inline void meshClockBackTaken(MeshClockBack* back, uint32_t now_ms) {
  back->done = true;
  back->at_ms = now_ms;
  back->times++;
}

// The app data with the tag in Feat1 (flags bit 0x20, after the position when there is one),
// in `out`; its length, or 0 when the advert already has a Feat1 or the tag does not fit.
static inline size_t meshClockAddTag(const uint8_t* app_data, size_t len, uint16_t tag, uint8_t* out,
                                     size_t out_size) {
  if (app_data == NULL || len == 0 || len + 2 > out_size || (app_data[0] & 0x20) != 0) return 0;
  const size_t at = 1 + ((app_data[0] & 0x10) ? 8 : 0);
  if (at > len) return 0;
  memcpy(out, app_data, at);
  out[0] |= 0x20;
  out[at] = (uint8_t)tag;
  out[at + 1] = (uint8_t)(tag >> 8);
  memcpy(&out[at + 2], &app_data[at], len - at);
  return len + 2;
}
