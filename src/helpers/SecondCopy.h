#pragma once
#include "FlashJournal.h"

// A copy of the radio's key and settings outside the storage that can be erased (lou-25, NRF-STORE-2).
//
// When the nRF52 core can't open its file system it erases all of it, the key included. Two flash pages below
// FlashJournal's hold a copy each, written in turn, so a power cut while one is written leaves the other.
//
// A page: mark, serial number, lengths and checksum, then the key and the settings, masked for this chip alone.
// Last a row of marks. An open mark means that the key file is being removed or rewritten: a storage that
// looks erased on purpose is then a put-back that was cut off. A sound key in the storage always wins.
//
// Pure; pinned by test/test_second_copy. The nRF52 side is in FlashJournalNrf52.cpp.

#define SECOND_COPY_MAGIC   0x32504F43u   // "COP2"
#define SECOND_COPY_HEAD    32u
#define SECOND_COPY_MARKS   16u           // 16 bytes each: two words that open it, two that cross it out
#define SECOND_COPY_END     (FLASH_JOURNAL_PAGE - SECOND_COPY_MARKS * 16u)
#define SECOND_COPY_ROOM    (SECOND_COPY_END - SECOND_COPY_HEAD)
#define SECOND_COPY_KEY     96u           // the key file: public half, private half
#define SECOND_COPY_PUBLIC  32u

// The radio's storage, as far as the copy needs it.
struct SecondCopyStore {
  virtual bool open() = 0;           // never erases
  virtual bool blank() = 0;          // every page of it is erased flash
  virtual bool format() = 0;         // erases all of it, open or not, and opens it
  virtual bool erasedOnPurpose() = 0;  // its root lists without error and holds nothing but Bluetooth's folder
  virtual uint32_t read(bool key, uint8_t* dst, uint32_t room) = 0;   // 0: missing, unreadable or too long
  virtual bool write(bool key, const uint8_t* src, uint32_t len) = 0;
  virtual bool soundKey(const uint8_t* file) = 0;
};

// The public half follows from the private half. `derive(pub, prv)` is ed25519_derive_pub on a radio.
template <class D> bool secondCopyKeySound(D derive, const uint8_t* file) {
  uint8_t pub[SECOND_COPY_PUBLIC];
  derive(pub, file + SECOND_COPY_PUBLIC);
  return memcmp(pub, file, sizeof(pub)) == 0;
}
// The key file with its private half first, as LocalIdentity::readFrom(bytes) wants it.
inline void secondCopyKeyPrivateFirst(uint8_t* to, const uint8_t* file) {
  memcpy(to, file + SECOND_COPY_PUBLIC, SECOND_COPY_KEY - SECOND_COPY_PUBLIC);
  memcpy(to + SECOND_COPY_KEY - SECOND_COPY_PUBLIC, file, SECOND_COPY_PUBLIC);
}

// A save removes the settings file and makes it anew, so a power cut leaves an empty or a short one, and the
// reader calls that a success. Sound: one whole { } with nothing after it.
inline bool secondCopySettingsSound(const uint8_t* s, uint32_t len) {
  int depth = 0;
  bool text = false, begun = false, ended = false;
  for (uint32_t i = 0; i < len; i++) {
    const uint8_t c = s[i];
    if (text) {
      if (c == '\\') i++;
      else if (c == '"') text = false;
      continue;
    }
    if (c == ' ' || c == '\r' || c == '\n' || c == '\t') continue;
    if (ended || (!begun && c != '{')) return false;
    begun = true;
    if (c == '"') text = true;
    else if (c == '{' || c == '[') depth++;
    else if ((c == '}' || c == ']') && --depth == 0) ended = true;
  }
  return ended;
}

enum SecondCopyResult {
  SECOND_COPY_AS_TODAY,      // nothing to do, or no copy to do it with
  SECOND_COPY_PUT_BACK,      // the key, or the settings, came from the copy
  SECOND_COPY_FORGOTTEN,     // the storage was erased on purpose: so are the pages
  SECOND_COPY_FROM_MEMORY,   // the storage takes no key: the radio runs on the copy's
};

class SecondCopy {
  FlashJournalIo& _io;
  uint32_t _base;
  uint8_t* _buf;     // two pages: the copy that was read last, and a file or the page being written
  int _loaded = -1;  // the page whose copy lies in _buf

  uint32_t at(int page) const { return _base + (uint32_t)page * FLASH_JOURNAL_PAGE; }
  uint8_t* second() { return _buf + FLASH_JOURNAL_PAGE; }
  static uint32_t* words(uint8_t* p) { return (uint32_t*)p; }

  bool blank(int page) {
    uint32_t w[16];
    for (uint32_t i = 0; i < FLASH_JOURNAL_PAGE; i += sizeof(w)) {
      _io.read(w, at(page) + i, sizeof(w));
      for (int k = 0; k < 16; k++) if (w[k] != 0xFFFFFFFFu) return false;
    }
    return true;
  }
  // The contents as they are, or masked: the same call goes both ways. The head and the row of marks stay.
  void mask(int page, uint8_t* p, uint32_t sum) {
    uint8_t head[SECOND_COPY_HEAD];
    memcpy(head, p, sizeof(head));
    _io.mask(at(page), sum, p);
    memcpy(p, head, sizeof(head));
    memset(p + SECOND_COPY_END, 0xFF, FLASH_JOURNAL_PAGE - SECOND_COPY_END);
  }
  uint32_t sumOf(int page, uint8_t* p) {
    const uint32_t was = words(p)[3];
    words(p)[3] = 0;
    const uint32_t sum = _io.sum(at(page), p);
    words(p)[3] = was;
    return sum;
  }
  bool load(int page) {
    _loaded = -1;
    _io.read(_buf, at(page), FLASH_JOURNAL_PAGE);
    if (words(_buf)[0] != SECOND_COPY_MAGIC || settingsLen() > SECOND_COPY_ROOM - SECOND_COPY_KEY) return false;
    mask(page, _buf, words(_buf)[3]);
    if (sumOf(page, _buf) != words(_buf)[3]) return false;
    _loaded = page;
    return true;
  }
  // The whole page with the higher serial number, read into _buf. -1: none.
  int newest() {
    uint32_t serial = 0;
    int best = -1;
    for (int p = 0; p < 2; p++) {
      if (load(p) && (best < 0 || words(_buf)[1] > serial)) { best = p; serial = words(_buf)[1]; }
    }
    if (best >= 0 && _loaded != best) load(best);
    return best;
  }
  // Writes the copy in _buf to `page` with this serial number and reads it back. _buf stays as it is.
  bool put(int page, uint32_t serial) {
    uint8_t* out = second();
    memcpy(out, _buf, FLASH_JOURNAL_PAGE);
    words(out)[1] = serial;
    memset(out + SECOND_COPY_END, 0xFF, FLASH_JOURNAL_PAGE - SECOND_COPY_END);
    const uint32_t sum = words(out)[3] = sumOf(page, out);
    mask(page, out, sum);
    if (!_io.erase(at(page)) || !_io.write(at(page), out, SECOND_COPY_END)) return false;
    uint32_t w[16];
    for (uint32_t i = 0; i < FLASH_JOURNAL_PAGE; i += sizeof(w)) {
      _io.read(w, at(page) + i, sizeof(w));
      if (memcmp(w, out + i, sizeof(w)) != 0) return false;
    }
    return true;
  }
  uint32_t markAt(int page, uint32_t n) const { return at(page) + SECOND_COPY_END + n * 16u; }
  // The first mark after the last one that holds anything; `open`: whether that last one is open.
  uint32_t nextMark(int page, bool& open) {
    uint32_t w[4];
    open = false;
    for (uint32_t n = SECOND_COPY_MARKS; n > 0; n--) {
      _io.read(w, markAt(page, n - 1), sizeof(w));
      if ((w[0] & w[1] & w[2] & w[3]) == 0xFFFFFFFFu) continue;
      open = w[0] == SECOND_COPY_MAGIC && w[1] == SECOND_COPY_MAGIC && (w[2] & w[3]) == 0xFFFFFFFFu;
      return n;
    }
    return 0;
  }
  bool setMark(int page, uint32_t n) {
    const uint32_t w[2] = { SECOND_COPY_MAGIC, SECOND_COPY_MAGIC };
    bool open;
    return _io.write(markAt(page, n), w, sizeof(w)) && nextMark(page, open) == n + 1 && open;
  }
  uint32_t settingsLen() const { return ((const uint32_t*)_buf)[2]; }
  const uint8_t* key() const { return _buf + SECOND_COPY_HEAD; }
  const uint8_t* settings() const { return key() + SECOND_COPY_KEY; }

  bool storeKeySound(SecondCopyStore& store) {
    return store.read(true, second(), FLASH_JOURNAL_PAGE) == SECOND_COPY_KEY && store.soundKey(second());
  }
  // Puts back what the storage lacks. False: the key does not read back.
  bool putBack(SecondCopyStore& store) {
    store.write(true, key(), SECOND_COPY_KEY);
    if (store.read(true, second(), FLASH_JOURNAL_PAGE) != SECOND_COPY_KEY || memcmp(second(), key(), SECOND_COPY_KEY) != 0) return false;
    crossOut();
    putBackSettings(store);
    return true;
  }
  bool putBackSettings(SecondCopyStore& store) {
    const uint32_t len = store.read(false, second(), FLASH_JOURNAL_PAGE);
    if (settingsLen() == 0 || secondCopySettingsSound(second(), len)) return false;
    return store.write(false, settings(), settingsLen());
  }

public:
  // `buf` holds two pages and is aligned to words.
  SecondCopy(FlashJournalIo& io, uint32_t base, uint8_t* buf) : _io(io), _base(base), _buf(buf) {}

  // The copy's key, or NULL.
  const uint8_t* copiedKey() { return newest() < 0 ? NULL : key(); }

  bool markOpen() {
    bool open = false;
    const int p = newest();
    if (p >= 0) nextMark(p, open);
    return open;
  }
  // Before anything that removes or rewrites the key file. True when a copy stands ready, with its mark made.
  bool mark() {
    const int p = newest();
    if (p < 0) return false;
    bool open;
    const uint32_t n = nextMark(p, open);
    if (open || (n < SECOND_COPY_MARKS && setMark(p, n))) return true;
    // The row is full, or the page takes no more: a fresh row in the other one.
    return put(1 - p, words(_buf)[1] + 1) && setMark(1 - p, 0);
  }
  void crossOut() {
    const int p = newest();
    bool open = false;
    const uint32_t n = p < 0 ? 0 : nextMark(p, open), done[2] = { 0, 0 };
    if (open) _io.write(markAt(p, n - 1) + 8, done, sizeof(done));
  }

  // The radio is to lose its key. Works without `buf`. The older page first: a cut in between leaves the newer one,
  // so an open mark that no longer counts, in the older, can't come into charge.
  void forget() {
    uint32_t serial[2];
    for (int p = 0; p < 2; p++) {
      uint32_t w[2];
      _io.read(w, at(p), sizeof(w));
      serial[p] = w[0] == SECOND_COPY_MAGIC ? w[1] : 0;
    }
    const int first = serial[0] > serial[1] ? 1 : 0;
    for (int i = 0; i < 2; i++) {
      const int p = i ? 1 - first : first;
      if (blank(p)) continue;
      _io.erase(at(p));
      const uint32_t none[2] = { 0, 0 };
      if (!blank(p)) _io.write(at(p), none, sizeof(none));   // a worn page: at least it is no copy any more
    }
    _loaded = -1;
  }

  // Once the storage holds the key the radio runs on: the copy follows it, and an open mark is crossed out.
  // Nothing is written when nothing differs. False: the storage has no sound key, or a page could not be written.
  bool refresh(SecondCopyStore& store) {
    if (!storeKeySound(store)) return false;
    crossOut();
    uint8_t now[SECOND_COPY_KEY];
    memcpy(now, second(), sizeof(now));
    int p = newest();
    const bool same_key = p >= 0 && memcmp(key(), now, sizeof(now)) == 0;
    const uint32_t len = store.read(false, second(), FLASH_JOURNAL_PAGE);
    // Settings that are not sound, or too long for a page, never replace those the copy has. Under another key they go:
    // older firmware may have erased the radio in between.
    const bool good = len <= SECOND_COPY_ROOM - SECOND_COPY_KEY && secondCopySettingsSound(second(), len);
    const bool new_settings = good && !(len == settingsLen() && memcmp(settings(), second(), len) == 0);
    bool ok = true;
    if (!same_key || new_settings) {
      const uint32_t serial = p < 0 ? 1 : words(_buf)[1] + 1;
      const uint32_t keep = good ? len : 0;
      memset(_buf, 0, SECOND_COPY_HEAD);
      words(_buf)[0] = SECOND_COPY_MAGIC;
      words(_buf)[2] = keep;
      memcpy(_buf + SECOND_COPY_HEAD, now, sizeof(now));
      uint8_t* to = _buf + SECOND_COPY_HEAD + SECOND_COPY_KEY;
      memcpy(to, second(), keep);
      memset(to + keep, 0, FLASH_JOURNAL_PAGE - SECOND_COPY_HEAD - SECOND_COPY_KEY - keep);
      const int older = p < 0 ? 0 : 1 - p;
      if (!put(older, serial)) {
        // A worn page. The storage has the key, so the copy that is out of date may be written over.
        ok = false;
        put(1 - older, serial);
      }
      p = newest();
    }
    // The other page: an old key must not stay in it, and one copy alone is lost if its own page is cut off.
    if (ok && !(load(1 - p) && memcmp(key(), now, sizeof(now)) == 0)) ok = load(p) && put(1 - p, words(_buf)[1] + 1);
    memset(now, 0, sizeof(now));
    return ok;
  }

  // At the start, instead of the core's own opening, which erases a storage that does not open.
  SecondCopyResult start(SecondCopyStore& store) {
    const bool opened = store.open();
    if (opened && storeKeySound(store)) {
      crossOut();
      uint8_t now[SECOND_COPY_KEY];
      memcpy(now, second(), sizeof(now));
      const bool same = newest() >= 0 && memcmp(key(), now, sizeof(now)) == 0;
      memset(now, 0, sizeof(now));
      return same && putBackSettings(store) ? SECOND_COPY_PUT_BACK : SECOND_COPY_AS_TODAY;
    }
    if (newest() < 0) {
      if (!opened) store.format();
      return SECOND_COPY_AS_TODAY;
    }
    if (!markOpen() && (opened ? store.erasedOnPurpose() : store.blank())) {
      forget();
      if (!opened) store.format();
      return SECOND_COPY_FORGOTTEN;
    }
    mark();
    // After a format that failed the storage must not be touched: littlefs has freed its buffers.
    if (!opened && !store.format()) return SECOND_COPY_FROM_MEMORY;
    if (putBack(store)) return SECOND_COPY_PUT_BACK;
    if (!opened || !markOpen()) return SECOND_COPY_FROM_MEMORY;
    // It opens but takes no key: its root is damaged, or it is full. Emptied, under the open mark, it may take it.
    return store.format() && putBack(store) ? SECOND_COPY_PUT_BACK : SECOND_COPY_FROM_MEMORY;
  }
};
