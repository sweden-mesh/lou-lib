#pragma once
// A second place to fetch the same release from (L24-8): `set ota.mirror <base URL>`.
//
// The channel (GitHub's releases, over TLS) is always asked first. Only when its manifest or
// image fetch fails is the same file name asked for under the mirror, over plain HTTP or
// TLS: a node whose network blocks GitHub, or that has no heap left for GitHub's chain, can
// still be updated from a host its owner runs. The mirror is trusted with nothing. The
// manifest it serves must carry the release key's signatures, the image must match the
// signed SHA-256, and from a mirror only a later release by the signed version text is
// taken, so whoever runs the mirror can withhold an update but never choose an older or
// another build.
//
// Pure functions, host-tested in test_ota_mirror; the fetches are ESP32ManifestOTA.cpp's.
// The pure headers in src/helpers/ are fuzz targets: these guard NULL and short buffers.
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include "OtaVerifyLogic.h"

#define OTA_MIRROR_MAX 96   // the base URL; the variant's manifest name or an image's file goes after it

// Is `url` a mirror base this node accepts? http:// or https://, a host, at most
// OTA_MIRROR_MAX characters of printable ASCII, and nothing a file name could not follow:
// no query, no fragment, no space.
static inline bool otaMirrorValid(const char* url) {
  if (url == NULL) return false;
  const size_t len = strlen(url);
  if (len > OTA_MIRROR_MAX) return false;
  size_t scheme;
  if (strncmp(url, "http://", 7) == 0) scheme = 7;
  else if (strncmp(url, "https://", 8) == 0) scheme = 8;
  else return false;
  if (url[scheme] == 0 || url[scheme] == '/' || url[scheme] == ':') return false;
  for (size_t i = 0; i < len; i++) {
    const unsigned char c = (unsigned char)url[i];
    if (c <= ' ' || c >= 0x7f || c == '?' || c == '#') return false;
  }
  return true;
}

static inline bool otaMirrorSet(const char* mirror) {
  return mirror != NULL && mirror[0] != 0;
}

static inline bool otaUrlIsHttps(const char* url) {
  return url != NULL && strncmp(url, "https://", 8) == 0;
}

// Where fetch number `attempt` (0, 1, ...) of a manifest or an image goes when every one
// before it failed: the channel, then the mirror when one is set, then nowhere.
enum OtaSource { OTA_FROM_CHANNEL = 0, OTA_FROM_MIRROR = 1, OTA_FROM_NONE = 2 };

static inline OtaSource otaSourceFor(int attempt, const char* mirror) {
  if (attempt == 0) return OTA_FROM_CHANNEL;
  if (attempt == 1 && otaMirrorSet(mirror)) return OTA_FROM_MIRROR;
  return OTA_FROM_NONE;
}

// The last path segment of a URL: an image's file name, the same under the mirror as
// under the release.
static inline const char* otaUrlFileName(const char* url) {
  if (url == NULL) return "";
  const char* slash = strrchr(url, '/');
  return slash ? slash + 1 : url;
}

// "<base>/<name>", one slash between them whatever the base ends in. False, and `out`
// empty, when it does not fit or there is no name.
static inline bool otaMirrorJoin(char* out, size_t out_size, const char* base, const char* name) {
  if (out == NULL || out_size == 0) return false;
  out[0] = 0;
  if (base == NULL || name == NULL || name[0] == 0) return false;
  size_t blen = strlen(base);
  while (blen > 0 && base[blen - 1] == '/') blen--;
  const int n = snprintf(out, out_size, "%.*s/%s", (int)blen, base, name);
  if (n <= 0 || (size_t)n >= out_size) {
    out[0] = 0;
    return false;
  }
  return true;
}

// The host (and port) of a URL, for a failure report that says which host failed.
static inline void otaUrlHost(const char* url, char* out, size_t out_size) {
  if (out == NULL || out_size == 0) return;
  out[0] = 0;
  if (url == NULL) return;
  const char* p = strstr(url, "://");
  p = p ? p + 3 : url;
  size_t n = 0;
  while (p[n] && p[n] != '/' && n < out_size - 1) n++;
  memcpy(out, p, n);
  out[n] = 0;
}

// Both failures in one line, the channel's first: "ERR: manifest HTTP -1 (github.com);
// mirror: manifest HTTP 404 (10.0.0.5)". The second's own "ERR: " is dropped.
static inline void otaFallbackReport(char* out, size_t out_size, const char* first, const char* second) {
  if (out == NULL || out_size == 0) return;
  if (first == NULL) first = "";
  if (second == NULL) second = "";
  if (strncmp(second, "ERR: ", 5) == 0) second += 5;
  snprintf(out, out_size, "%s; mirror: %s", first, second);
}

// The release order of a version, from its signed text alone: the revision (otaRevisionOf),
// then within it each release candidate before the release, `lou-23rc` < `lou-23rc2` <
// `lou-23`. -1 when the text carries no revision.
#define OTA_RANK_RELEASE 999

static inline long otaReleaseRank(const char* version) {
  const int rev = otaRevisionOf(version);
  if (rev < 0) return -1;
  const char* p = strstr(version, "-lou-");
  p = p ? p + 5 : strstr(version, "-ar-") + 4;
  while (*p >= '0' && *p <= '9') p++;
  long rc = OTA_RANK_RELEASE;
  if (p[0] == 'r' && p[1] == 'c') {
    rc = 0;
    for (p += 2; *p >= '0' && *p <= '9'; p++) {
      rc = rc * 10 + (*p - '0');
      if (rc >= OTA_RANK_RELEASE) rc = OTA_RANK_RELEASE - 1;   // still a candidate, however numbered
    }
  }
  return (long)rev * (OTA_RANK_RELEASE + 1) + rc;
}

// May a manifest read from the mirror be taken? Only a strictly later release than the
// running one. The channel's own rule (otaUpdateVerdict) also takes a different hash within
// the same revision, and the build number it compares is not signed: a mirror could offer
// an earlier candidate of this revision back through either.
static inline bool otaMirrorNewer(const char* own_version, const char* avail_version) {
  const long own = otaReleaseRank(own_version), avail = otaReleaseRank(avail_version);
  return own >= 0 && avail > own;
}
