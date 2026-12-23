#include "GetConfig.h"
#include <string.h>

// For size, whatever the board's build says: the nRF52 core compiles with -Ofast, which puts Sink
// and its crc loop into every field.
#pragma GCC optimize("Os")

// No printf: newlib-nano on the nRF52 boards prints neither floats nor 64-bit integers.

namespace {

// Takes the line's body (what follows "c1,") one whole character at a time, so a page never
// ends inside a UTF-8 sequence. Counts it, runs the crc over it, splits it into chunks of
// LOU_CONFIG_PAGE_BODY bytes and copies either all of it or one chunk into out.
struct Sink {
  size_t len = 0;
  uint8_t crc = 0;
  int chunk = 0;
  size_t fill = 0;
  int want = -1;          // the chunk to copy; -1: none
  bool all = false;       // copy everything that fits
  char* out = nullptr;
  size_t cap = 0;         // bytes out may take, the NUL not counted
  size_t used = 0;
  bool full = false;      // copy-all ran out of room: nothing after that is copied

  void put(const char* b, size_t n) {
    crc = louConfigCrc8((const uint8_t*)b, n, crc);
    len += n;
    if (fill + n > LOU_CONFIG_PAGE_BODY) {
      chunk++;
      fill = 0;
    }
    fill += n;
    if (out == nullptr || full || !(all || chunk == want)) return;
    if (used + n > cap) {
      full = true;
      return;
    }
    memcpy(out + used, b, n);
    used += n;
  }
  void put(char c) { put(&c, 1); }
  void put(const char* s) { put(s, strlen(s)); }
};

void putUint(Sink& s, uint64_t v) {
  char tmp[21];
  int i = sizeof(tmp);
  do {
    tmp[--i] = (char)('0' + v % 10);
    v /= 10;
  } while (v);
  s.put(tmp + i, sizeof(tmp) - i);
}

void putInt(Sink& s, int32_t v) {
  if (v == LOU_CONFIG_NONE) return;
  if (v < 0) s.put('-');
  putUint(s, v < 0 ? (uint64_t)(-(int64_t)v) : (uint64_t)v);
}

uint64_t pow10u(int d) {
  uint64_t p = 1;
  while (d-- > 0) p *= 10;
  return p;
}

// v x 10^dec, rounded half away from zero.
int64_t roundScaled(double v, int dec) {
  double x = v * (double)pow10u(dec);
  return (int64_t)(x < 0 ? x - 0.5 : x + 0.5);
}

// r / 10^dec in decimal: trailing zeros and a bare point dropped, never "-0".
void putScaled(Sink& s, int64_t r, int dec) {
  uint64_t p = pow10u(dec), a = r < 0 ? (uint64_t)(-r) : (uint64_t)r;
  if (r < 0) s.put('-');
  putUint(s, a / p);
  uint64_t f = a % p;
  if (f == 0) return;
  char tmp[20];
  for (int i = dec - 1; i >= 0; i--) {
    tmp[i] = (char)('0' + f % 10);
    f /= 10;
  }
  int n = dec;
  while (tmp[n - 1] == '0') n--;
  s.put('.');
  s.put(tmp, n);
}

void putFixed(Sink& s, double v, int dec) {
  if (v != v) return;   // NaN: the build lacks it
  putScaled(s, roundScaled(v, dec), dec);
}

// The fewest decimals that read back as the same float.
void putShortest(Sink& s, float v) {
  if (v != v) return;
  int dec = 0;
  for (; dec < 9; dec++) {
    if ((float)((double)roundScaled(v, dec) / (double)pow10u(dec)) == v) break;
  }
  putScaled(s, roundScaled(v, dec), dec);
}

// Length of the valid UTF-8 sequence at t (the rules of mesh::validUtf8PrefixLength), 0 if none.
size_t utf8Len(const uint8_t* t) {
  uint8_t c = t[0];
  size_t n;
  if (c <= 0x7F) return 1;
  if (c >= 0xC2 && c <= 0xDF) n = 2;
  else if (c >= 0xE0 && c <= 0xEF) n = 3;
  else if (c >= 0xF0 && c <= 0xF4) n = 4;
  else return 0;
  for (size_t i = 1; i < n; i++) {
    if ((t[i] & 0xC0) != 0x80) return 0;   // also stops at the NUL
  }
  if (n == 3 && ((c == 0xE0 && t[1] < 0xA0) || (c == 0xED && t[1] > 0x9F))) return 0;
  if (n == 4 && ((c == 0xF0 && t[1] < 0x90) || (c == 0xF4 && t[1] > 0x8F))) return 0;
  return n;
}

// Text as the line carries it: what a v1.19 companion would refuse (a broken sequence, a control
// byte) becomes '?'; in the owner's text a newline becomes '|' as `get owner.info` writes it; in
// any other field a ',' becomes ' ', since the fields are split on ','. Byte for byte, so the
// owner's length is its strlen.
void putText(Sink& s, const char* text, bool owner) {
  const uint8_t* t = (const uint8_t*)text;
  while (*t) {
    size_t n = utf8Len(t);
    char c = (char)*t;
    if (n == 0) {
      c = '?';
      n = 1;
    } else if (n == 1) {
      if (owner && c == '\n') c = '|';
      else if (*t < 0x20 || *t == 0x7F) c = '?';
      else if (!owner && c == ',') c = ' ';
    }
    if (n == 1) s.put(c);
    else s.put((const char*)t, n);
    t += n;
  }
}

void putFlag(Sink& s, int8_t v) { s.put(v >= 0 && v <= 9 ? (char)('0' + v) : '-'); }

bool slotSet(const char* p) { return p != nullptr && *p && strcmp(p, "none") != 0; }

void body(const LouConfig& c, Sink& s) {
  if (c.board) putText(s, c.board, false);
  s.put(',');
  if (c.name) putText(s, c.name, false);
  s.put(',');
  putFixed(s, c.lat, 5);
  s.put(',');
  putFixed(s, c.lon, 5);
  s.put(',');
  if (c.regions) {
    bool first = true;
    for (int i = 0; i < c.n_regions; i++) {
      const LouConfigRegion& r = c.regions[i];
      if (!(r.floods || r.home || r.dflt) || r.name == nullptr) continue;
      if (!first) s.put(' ');
      first = false;
      putText(s, r.name, false);
      if (r.home) s.put('@');
      if (r.dflt) s.put('!');
      if (!r.floods) s.put('.');
    }
  }
  s.put(',');
  putFixed(s, (double)c.freq_mhz * 1000.0, 0);
  s.put(',');
  putFixed(s, c.bw_khz, 3);
  s.put(',');
  putInt(s, c.sf);
  s.put(',');
  putInt(s, c.cr);
  s.put(',');
  putInt(s, c.tx);
  s.put(',');
  putShortest(s, c.af);
  s.put(',');
  putInt(s, c.flood_max_unscoped);
  s.put(',');
  putInt(s, c.flood_advert_interval_h);
  s.put(',');
  putInt(s, c.advert_interval_min);
  s.put(',');
  putInt(s, c.beacon_min);
  s.put(',');
  putFlag(s, c.rx_gain);
  putFlag(s, c.path_hash_mode);
  putFlag(s, c.loop_detect);
  putFlag(s, c.cmd);
  putFlag(s, c.cmd_key);
  putFlag(s, c.relay);
  s.put(',');
  if (c.iata) putText(s, c.iata, false);
  s.put(',');
  if (c.slots) {
    int last = -1;
    for (int i = 0; i < LOU_CONFIG_SLOTS; i++) {
      if (slotSet(c.slots[i])) last = i;
    }
    for (int i = 0; i <= last; i++) {
      if (i) s.put(' ');
      if (slotSet(c.slots[i])) putText(s, c.slots[i], false);
    }
  }
  s.put(',');
  if (c.owner_info) {
    putUint(s, strlen(c.owner_info));
    s.put(':');
    putText(s, c.owner_info, true);
  }
}

const char kBase36[] = "0123456789abcdefghijklmnopqrstuvwxyz";
const char kHexDigits[] = "0123456789abcdef";

}  // namespace

void louConfigInit(LouConfig& c) {
  memset(&c, 0, sizeof(c));
  const double nan = __builtin_nan("");
  c.lat = c.lon = nan;
  c.freq_mhz = c.bw_khz = c.af = (float)nan;
  c.sf = c.cr = c.tx = LOU_CONFIG_NONE;
  c.flood_max_unscoped = c.flood_advert_interval_h = c.advert_interval_min = c.beacon_min = LOU_CONFIG_NONE;
  c.rx_gain = c.path_hash_mode = c.loop_detect = c.cmd = c.cmd_key = c.relay = -1;
}

uint8_t louConfigCrc8(const uint8_t* data, size_t len, uint8_t crc) {
  for (size_t i = 0; i < len; i++) {
    crc ^= data[i];
    for (int b = 0; b < 8; b++) crc = (crc & 0x80) ? (uint8_t)((crc << 1) ^ 0x07) : (uint8_t)(crc << 1);
  }
  return crc;
}

size_t louConfigLine(const LouConfig& c, char* out, size_t out_size) {
  Sink s;
  if (out != nullptr && out_size >= 4) {
    memcpy(out, "c1,", 3);
    s.out = out + 3;
    s.cap = out_size - 4;
    s.all = true;
  }
  body(c, s);
  if (s.out != nullptr) s.out[s.used] = 0;
  else if (out != nullptr && out_size > 0) out[0] = 0;
  return 3 + s.len;
}

int louConfigPage(const LouConfig& c, int page, char* out, size_t out_size) {
  if (out == nullptr || out_size <= LOU_CONFIG_PAGE_BYTES) {
    if (out != nullptr && out_size > 0) out[0] = 0;
    return 0;
  }
  out[0] = 0;
  Sink m;
  body(c, m);
  if (3 + m.len <= LOU_CONFIG_PAGE_BYTES) {   // one page: the bare line
    if (page != 0) return 1;
    louConfigLine(c, out, out_size);
    return 1;
  }
  int pages = m.chunk + 1;
  if (pages > LOU_CONFIG_MAX_PAGES) return 0;
  if (page < 0 || page >= pages) return pages;
  Sink s;
  s.want = page;
  s.out = out + LOU_CONFIG_PAGE_HEAD;
  s.cap = LOU_CONFIG_PAGE_BODY;
  body(c, s);
  out[0] = 'c';
  out[1] = '0' + LOU_CONFIG_FORMAT;
  out[2] = kBase36[page];
  out[3] = kBase36[pages];
  out[4] = kHexDigits[m.crc >> 4];
  out[5] = kHexDigits[m.crc & 15];
  out[6] = ',';
  out[LOU_CONFIG_PAGE_HEAD + s.used] = 0;
  return pages;
}

int louConfigCommand(const char* command) {
  static const char kCmd[] = "get config";
  const size_t n = sizeof(kCmd) - 1;
  if (command == nullptr || strncmp(command, kCmd, n) != 0) return LOU_CONFIG_CMD_NONE;
  const char* arg = command + n;
  if (*arg == 0) return 0;
  if (*arg != ' ') return LOU_CONFIG_CMD_NONE;
  arg++;
  if (arg[0] == 0 || arg[1] != 0) return LOU_CONFIG_CMD_BAD;
  const char* d = strchr(kBase36, arg[0]);
  return d != nullptr ? (int)(d - kBase36) : LOU_CONFIG_CMD_BAD;
}

void louConfigAnswer(const LouConfig& c, int page, char* reply, size_t reply_size) {
  if (reply == nullptr || reply_size <= LOU_CONFIG_PAGE_BYTES) {
    if (reply != nullptr && reply_size > 0) reply[0] = 0;
    return;
  }
  if (page < 0) {
    strcpy(reply, "Err - use: get config [page 0-9, a-z]");
    return;
  }
  int pages = louConfigPage(c, page, reply, reply_size);
  if (pages == 0) {
    strcpy(reply, "Err - config too long");
  } else if (page >= pages) {
    strcpy(reply, "Err - no page ");
    size_t at = strlen(reply);
    reply[at++] = kBase36[page];
    strcpy(reply + at, ", pages 0-");
    at = strlen(reply);
    reply[at++] = kBase36[pages - 1];
    reply[at] = 0;
  }
}
