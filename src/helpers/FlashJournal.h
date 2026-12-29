#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

// A flash page that is rewritten survives a power cut (lou-25, NRF-STORE-1).
//
// The nRF52 core keeps its file system in 128-byte blocks, but flash is erased 4 KB at a time: to
// change one block it erases the page and writes it all back. Both copies of the file system's root
// lie in the first page, so a power cut in between left a storage that did not open, and the core
// then erases all of it, the radio's key included.
//
// Here the new page is first written to a spare place and noted in a log. Only then is the page
// itself erased and written, and the note crossed out. A note that is not crossed out at the next
// start means that the page may be half done: it is written again from the spare place.
//
// Five pages: four spare places used in turn, to spread the wear, and the log with 128 notes. A note
// is mark and place, page, checksum of the data, CRC of the note, and the two words that cross it out. Each
// word is written once between two erases, but for a repeat after a failure or a cut.
//
// The spare places lie in the program's area, and in update mode the bootloader shows that area to a
// computer as the file CURRENT.UF2. They hold whole pages of the storage, the radio's private key
// among them, so they are written masked, and only the chip that wrote them can read them. The file still
// shows what else lies in that area, such as the contacts' file system on boards without a flash chip for it.
//
// Older firmware does not read the log. After a power cut, the firmware that wrote it must start once
// before older firmware is flashed: else a later return puts an old page back. For the contacts' log that is
// lou-26, since lou-25 has only the other one.
//
// Pure; pinned by test/test_flash_journal. The nRF52 side is FlashJournalNrf52.cpp.

#define FLASH_JOURNAL_PAGE    4096u
#define FLASH_JOURNAL_PLACES  4u
#define FLASH_JOURNAL_SIZE    ((FLASH_JOURNAL_PLACES + 1u) * FLASH_JOURNAL_PAGE)
#define FLASH_JOURNAL_NOTE    32u
#define FLASH_JOURNAL_NOTES   (FLASH_JOURNAL_PAGE / FLASH_JOURNAL_NOTE)
#define FLASH_JOURNAL_MARK    0x4C4A5200u   // "LJR" and the place in the lowest byte

// The flash below. `write` takes whole words; both say whether the flash reported success. `sum` is a
// page's checksum, which shows others only whether two saves of a page were alike. `mask` turns a page into what may be seen, and the
// same call turns it back; another sum gives another mask.
struct FlashJournalIo {
  virtual bool erase(uint32_t page) = 0;
  virtual bool write(uint32_t addr, const void* src, uint32_t len) = 0;
  virtual void read(void* dst, uint32_t addr, uint32_t len) = 0;
  virtual uint32_t sum(uint32_t page, const uint8_t* data) = 0;
  virtual void mask(uint32_t page, uint32_t sum, uint8_t* data) = 0;
};

class FlashJournal {
  FlashJournalIo& _io;
  uint32_t _base, _first, _end;   // the five pages; the pages looked after are [_first, _end)

  static uint32_t crc(const void* data, uint32_t len, uint32_t c = 0xFFFFFFFFu) {
    const uint8_t* p = (const uint8_t*)data;
    while (len--) {
      c ^= *p++;
      for (int i = 0; i < 8; i++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
    }
    return c;
  }
  uint32_t place(uint32_t note) const { return _base + (note % FLASH_JOURNAL_PLACES) * FLASH_JOURNAL_PAGE; }
  uint32_t noteAt(uint32_t note) const {
    return _base + FLASH_JOURNAL_PLACES * FLASH_JOURNAL_PAGE + note * FLASH_JOURNAL_NOTE;
  }
  bool same(uint32_t addr, const uint8_t* data) {
    uint32_t w[16];
    for (uint32_t i = 0; i < FLASH_JOURNAL_PAGE; i += sizeof(w)) {
      _io.read(w, addr + i, sizeof(w));
      if (memcmp(w, data + i, sizeof(w)) != 0) return false;
    }
    return true;
  }
  // The first note after the last one that holds anything, whole or torn.
  uint32_t nextNote() {
    uint32_t w[FLASH_JOURNAL_NOTE / 4];
    for (uint32_t n = FLASH_JOURNAL_NOTES; n > 0; n--) {
      _io.read(w, noteAt(n - 1), sizeof(w));
      for (uint32_t i = 0; i < FLASH_JOURNAL_NOTE / 4; i++) if (w[i] != 0xFFFFFFFFu) return n;
    }
    return 0;
  }
  bool rewrite(uint32_t page, const uint8_t* data) {
    for (int i = 0; i < 2; i++) {
      if (_io.erase(page) && _io.write(page, data, FLASH_JOURNAL_PAGE) && same(page, data)) return true;
    }
    return false;
  }
  void crossOut(uint32_t note) {
    const uint32_t done[2] = { 0, 0 };   // two words: the core writes in halves of whole words
    _io.write(noteAt(note) + 16, done, sizeof(done));
  }

public:
  FlashJournal(FlashJournalIo& io, uint32_t base, uint32_t first, uint32_t end)
    : _io(io), _base(base), _first(first), _end(end) {}

  bool looksAfter(uint32_t page) const { return page >= _first && page < _end; }

  // Write a page so that a cut at any point leaves it old or new. False: the page is not right, and
  // the note stays, and a start before the next save tries again. Without a usable spare place the page is
  // written as before, without protection. `data` is masked and turned back on the way.
  bool save(uint32_t page, uint8_t* data) {
    const uint32_t sum = _io.sum(page, data);
    uint32_t n = nextNote();
    bool noted = false;
    for (uint32_t i = 0; i < FLASH_JOURNAL_PLACES && !noted; i++) {   // a worn place is passed over, and its note left empty
      if (i > 0) n++;
      if (n >= FLASH_JOURNAL_NOTES) {
        if (!_io.erase(noteAt(0))) break;
        n = 0;
      }
      _io.mask(page, sum, data);
      noted = _io.erase(place(n)) && _io.write(place(n), data, FLASH_JOURNAL_PAGE) && same(place(n), data);
      _io.mask(page, sum, data);
    }
    if (noted) {
      uint32_t w[4] = { FLASH_JOURNAL_MARK | (n % FLASH_JOURNAL_PLACES), page, sum, 0 };
      w[3] = crc(w, 12);
      noted = _io.write(noteAt(n), w, sizeof(w));
    }
    if (!rewrite(page, data)) return false;
    if (noted) {
      crossOut(n);
    } else if ((n = nextNote()) > 0) {
      // Without a note of its own, an older one for this page that is still open must not come back.
      uint32_t w[5];
      _io.read(w, noteAt(n - 1), sizeof(w));
      if (w[1] == page && w[4] == 0xFFFFFFFFu) crossOut(n - 1);
    }
    return true;
  }

  // At the start, before the file system is opened. `buf` holds one page. True: a page was put back.
  bool recover(uint8_t* buf) {
    uint32_t n = nextNote();
    if (n == 0) return false;
    n--;
    uint32_t w[5];
    _io.read(w, noteAt(n), sizeof(w));
    if (w[4] != 0xFFFFFFFFu || w[3] != crc(w, 12)) return false;
    if (w[0] != (FLASH_JOURNAL_MARK | (n % FLASH_JOURNAL_PLACES))) return false;
    if (!looksAfter(w[1]) || w[1] % FLASH_JOURNAL_PAGE != 0) return false;
    _io.read(buf, place(n), FLASH_JOURNAL_PAGE);
    _io.mask(w[1], w[2], buf);
    if (_io.sum(w[1], buf) != w[2]) return false;
    if (!rewrite(w[1], buf)) return false;   // also when it reads right: the last words may be weak
    crossOut(n);
    return true;
  }
};
