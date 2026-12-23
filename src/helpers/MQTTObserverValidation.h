#pragma once

#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include <helpers/UTF8Helpers.h>

// Pure, dependency-free validators for the observer's CLI/web configuration
// inputs. Factored out of CommonCLI_Observer.cpp so the exact logic the setters
// enforce can be unit-tested on the host (see test/test_observer_validation)
// rather than only through the full CLI object.

// IATA region code: exactly three ASCII alphanumerics. The value is placed
// directly into MQTT topic paths (meshcore/{iata}/...), so anything else (wrong
// length, spaces, topic separators) is rejected. Case is preserved here; the
// setter uppercases after validation.
static inline bool mqttIataValid(const char* s) {
  if (!s || strlen(s) != 3) return false;
  for (int i = 0; i < 3; i++) {
    char c = s[i];
    if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'))) {
      return false;
    }
  }
  return true;
}

// Owner public key: exactly 64 hex characters (a 32-byte Ed25519 key), any case.
static inline bool mqttOwnerKeyValid(const char* s) {
  if (!s || strlen(s) != 64) return false;
  for (int i = 0; i < 64; i++) {
    char c = s[i];
    if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'F') || (c >= 'a' && c <= 'f'))) {
      return false;
    }
  }
  return true;
}

// NTP hostname: non-empty, <= 63 chars, made of letters/digits/'.'/'-', with no
// leading or trailing dot. ("none" is handled as a clear by the caller.)
static inline bool mqttNtpHostnameValid(const char* host) {
  if (!host || host[0] == '\0') return false;
  size_t len = strlen(host);
  if (len > 63) return false;
  if (host[0] == '.' || host[len - 1] == '.') return false;
  for (size_t i = 0; i < len; i++) {
    char c = host[i];
    if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
          (c >= '0' && c <= '9') || c == '.' || c == '-')) {
      return false;
    }
  }
  return true;
}

// A value fits its fixed destination buffer, which must hold the string plus a
// NUL terminator (so the usable length is bufsize - 1). Used to reject an
// over-long submission up front instead of silently truncating it.
static inline bool mqttValueFits(const char* s, size_t bufsize) {
  return s != NULL && bufsize > 0 && strlen(s) < bufsize;
}

// A Wi-Fi name is stored as the bytes it was typed in, and a phone or access
// point names it in UTF-8. Bytes that are not UTF-8 will not match its name.
static inline bool wifiSsidValidUtf8(const char* s) {
  if (s == NULL) return false;
  size_t len = strlen(s);
  return mesh::validUtf8PrefixLength(s, len) == len;
}

// A name a terminal may show wrongly: anything outside printable ASCII, or a
// trailing space nobody can see. Such a name is read back in hex as well.
static inline bool wifiSsidNeedsHex(const char* s) {
  if (s == NULL || s[0] == '\0') return false;
  size_t len = strlen(s);
  if (s[len - 1] == ' ') return true;
  for (size_t i = 0; i < len; i++) {
    unsigned char c = (unsigned char)s[i];
    if (c < 0x20 || c > 0x7E) return true;
  }
  return false;
}

// The reply to `get wifi.ssid`: "> name", plus " (hex 61 c3 a4)" when the name
// needs it. A 31-byte name takes 132 chars with its hex; out is truncated, never
// overrun.
static inline void wifiSsidFormatReply(const char* s, char* out, size_t out_size) {
  if (out == NULL || out_size == 0) return;
  if (s == NULL) s = "";
  int n = snprintf(out, out_size, "> %s", s);
  if (!wifiSsidNeedsHex(s)) return;
  const char* sep = " (hex ";
  for (const char* p = s; *p && n >= 0 && (size_t)n < out_size; p++) {
    n += snprintf(out + n, out_size - n, "%s%02x", sep, (unsigned char)*p);
    sep = " ";
  }
  if (n >= 0 && (size_t)n < out_size) snprintf(out + n, out_size - n, ")");
}

// Find a preset already assigned to another slot. The caller decides which
// names are singleton presets ("none" and "custom" intentionally are not).
template <size_t SlotCount, size_t PresetSize>
static inline int mqttAssignedPresetSlot(
    const char (&presets)[SlotCount][PresetSize],
    const char* preset_name,
    int ignored_slot) {
  if (preset_name == NULL) return -1;
  for (size_t slot = 0; slot < SlotCount; ++slot) {
    if (static_cast<int>(slot) != ignored_slot &&
        strcmp(presets[slot], preset_name) == 0) {
      return static_cast<int>(slot);
    }
  }
  return -1;
}
