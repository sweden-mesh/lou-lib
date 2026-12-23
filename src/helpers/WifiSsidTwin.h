#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <helpers/UTF8Helpers.h>

// A Wi-Fi name typed on a Latin-1 console ("å" as E5) is not the name an access point sends in
// UTF-8 ("å" as C3 A5), and the join fails with "SSID not found" (L24-12; Liljeholmen
// 2026-11-25). The twin is the same name in the other encoding: a valid UTF-8 name with only
// U+0080..U+00FF beyond ASCII becomes Latin-1, and any other name with a byte above 0x7F is read
// as Latin-1 and becomes UTF-8. An ASCII name has no twin, nor does one with a character outside
// Latin-1, nor one whose twin is longer than an SSID's 32 bytes.

#define WIFI_SSID_MAX 32

// The twin of `ssid` in `out` (out_size bytes, NUL-terminated); its length, or 0 for none.
static inline size_t wifiSsidTwin(const char* ssid, char* out, size_t out_size) {
  if (ssid == NULL || out == NULL || out_size == 0) return 0;
  const uint8_t* in = (const uint8_t*)ssid;
  size_t len = strlen(ssid);
  if (len > WIFI_SSID_MAX) return 0;
  bool high = false, latin1_only = true;
  for (size_t i = 0; i < len; i++) {
    if (in[i] < 0x80) continue;
    high = true;
    if (!mesh::isUtf8Continuation(in[i]) && in[i] != 0xC2 && in[i] != 0xC3) latin1_only = false;
  }
  if (!high) return 0;
  const bool utf8 = mesh::validUtf8PrefixLength(ssid, len) == len;
  if (utf8 && !latin1_only) return 0;

  size_t n = 0;
  for (size_t i = 0; i < len; i++) {
    uint8_t c = in[i];
    if (c >= 0x80 && utf8) {
      c = (uint8_t)(((c & 0x03) << 6) | (in[++i] & 0x3F));
    } else if (c >= 0x80) {
      if (n + 2 > WIFI_SSID_MAX || n + 2 >= out_size) return 0;
      out[n++] = (char)(0xC0 | (c >> 6));
      out[n++] = (char)(0x80 | (c & 0x3F));
      continue;
    }
    if (n + 1 >= out_size) return 0;
    out[n++] = (char)c;
  }
  out[n] = 0;
  return n;
}
