// Puts FlashJournal.h under the nRF52 core's page cache (lou-25, NRF-STORE-1). The base's
// platformio.ini defines LOU_FLASH_JOURNAL and has the linker send these calls here:
//   -Wl,--wrap=flash_cache_write -Wl,--wrap=flash_cache_flush -Wl,--wrap=flash_cache_read
//   -Wl,--wrap=_ZN18InternalFileSystem5beginEv
// and, with LOU_SECOND_COPY, for SecondCopy.h (lou-25, NRF-STORE-2), at the end of this file:
//   -Wl,--wrap=_ZN17Adafruit_LittleFS6formatEv
#if defined(NRF52840_XXAA) && defined(LOU_FLASH_JOURNAL)

#include <Arduino.h>
#include <InternalFileSystem.h>
#include <SHA256.h>
#include "flash/flash_nrf5x.h"
#include "flash/flash_cache.h"
#include "FlashJournal.h"
#include "FlashJournalMask.h"

#define STORE_FIRST  0xED000u   // the core's InternalFS: seven pages, up to the bootloader
#define STORE_END    0xF4000u
#define EXTRA_FS     0xD4000u   // where the contacts' file system starts on boards that have one
#define JOURNAL_AT   (EXTRA_FS - FLASH_JOURNAL_SIZE)
// The contacts' own spare pages (lou-25, NRF-STORE-8), below the second copy of the key at 0xCD000. They are written with every
// advert heard, so they wear out first, and must not take the key's protection with them.
#define CONTACTS_JOURNAL_AT  (0xCD000u - FLASH_JOURNAL_SIZE)

extern "C" {
extern uint32_t __etext, __data_start__, __data_end__;   // the core's linker script
void __real_flash_cache_flush(flash_cache_t* fc);
int __real_flash_cache_read(flash_cache_t* fc, void* dst, uint32_t addr, uint32_t count);
}
bool realBegin(InternalFileSystem* fs) asm("__real__ZN18InternalFileSystem5beginEv");
bool wrapBegin(InternalFileSystem* fs) asm("__wrap__ZN18InternalFileSystem5beginEv");

static flash_cache_t* s_cache = NULL;   // the core's own, seen at the first flush

struct Nrf52Io : FlashJournalIo {
  bool erase(uint32_t page) override { return s_cache->erase(page); }
  bool write(uint32_t addr, const void* src, uint32_t len) override { return s_cache->program(addr, src, len) == len; }
  void read(void* dst, uint32_t addr, uint32_t len) override { memcpy(dst, (const void*)addr, len); }
  uint32_t sum(uint32_t page, const uint8_t* data) override {
    uint32_t s[8];
    return flashJournalSum<SHA256>(secret(s), page, data, FLASH_JOURNAL_PAGE);
  }
  void mask(uint32_t page, uint32_t sum, uint8_t* data) override {
    uint32_t s[8];
    flashJournalMask<SHA256>(secret(s), page, sum, data, FLASH_JOURNAL_PAGE);
  }
  // The chip's own random numbers, made in the factory. They are not in the flash, so no copy of it has them.
  static const uint32_t* secret(uint32_t s[8]) {
    for (int i = 0; i < 4; i++) { s[i] = NRF_FICR->ER[i]; s[4 + i] = NRF_FICR->IR[i]; }
    return s;
  }
};
static Nrf52Io s_io;
static FlashJournal s_journal(s_io, JOURNAL_AT, STORE_FIRST, STORE_END);
#ifdef EXTRAFS
static FlashJournal s_contacts(s_io, CONTACTS_JOURNAL_AT, EXTRA_FS, STORE_FIRST);
#endif

// The spare pages lie in the program's own area. An image that reaches them does without.
static bool roomForJournal(uint32_t at = JOURNAL_AT) {
  uint32_t end = (uint32_t)&__etext + ((uint32_t)&__data_end__ - (uint32_t)&__data_start__);
  return end <= at;
}
static FlashJournal* journalFor(uint32_t page) {
  if (s_journal.looksAfter(page) && roomForJournal()) return &s_journal;
#ifdef EXTRAFS
  if (s_contacts.looksAfter(page) && roomForJournal(CONTACTS_JOURNAL_AT)) return &s_contacts;
#endif
  return NULL;
}

// The core has one page buffer for both file systems, and each of them has its own lock. While one task
// waits for an erase, another (Bluetooth saving a pairing, the loop saving contacts) could change the
// buffer under it. One lock around every use of the buffer; the same task may take it again.
struct CacheLock {
  static SemaphoreHandle_t handle() {
    static StaticSemaphore_t room;
    static SemaphoreHandle_t h = xSemaphoreCreateRecursiveMutexStatic(&room);
    return h;
  }
  CacheLock() { xSemaphoreTakeRecursive(handle(), portMAX_DELAY); }
  ~CacheLock() { xSemaphoreGiveRecursive(handle()); }
};

extern "C" int __wrap_flash_cache_read(flash_cache_t* fc, void* dst, uint32_t addr, uint32_t count) {
  CacheLock lock;
  return __real_flash_cache_read(fc, dst, addr, count);
}

extern "C" void __wrap_flash_cache_flush(flash_cache_t* fc) {
  CacheLock lock;
  s_cache = fc;
  if (fc->cache_addr == FLASH_CACHE_INVALID_ADDR) return;
  FlashJournal* journal = journalFor(fc->cache_addr);
  if (!journal) {
    __real_flash_cache_flush(fc);
    return;
  }
  if (!fc->verify(fc->cache_addr, fc->cache_buf, FLASH_CACHE_SIZE)) {
    ledOn(LED_BUILTIN);
    journal->save(fc->cache_addr, fc->cache_buf);
    ledOff(LED_BUILTIN);
  }
  fc->cache_addr = FLASH_CACHE_INVALID_ADDR;
}

// The core's own loop; there it calls the flush in its own file, which the linker can't redirect.
extern "C" int __wrap_flash_cache_write(flash_cache_t* fc, uint32_t dst, void const* src, uint32_t len) {
  CacheLock lock;
  const uint8_t* from = (const uint8_t*)src;
  uint32_t left = len;
  while (left) {
    const uint32_t page = dst & ~(FLASH_CACHE_SIZE - 1u), offset = dst & (FLASH_CACHE_SIZE - 1u);
    const uint32_t n = left < FLASH_CACHE_SIZE - offset ? left : FLASH_CACHE_SIZE - offset;
    if (page != fc->cache_addr) {
      __wrap_flash_cache_flush(fc);
      fc->cache_addr = page;
      fc->read(fc->cache_buf, page, FLASH_CACHE_SIZE);
    }
    memcpy(fc->cache_buf + offset, from, n);
    from += n;
    dst += n;
    left -= n;
  }
  return len;
}

#ifdef LOU_SECOND_COPY
static bool beginWithCopy(InternalFileSystem* fs);
#else
static bool beginWithCopy(InternalFileSystem* fs) { return realBegin(fs); }
#endif

bool wrapBegin(InternalFileSystem* fs) {
  static bool looked = false;
  if (!looked) {
    looked = true;
    flash_nrf5x_flush();   // nothing to write yet: hands us the core's cache, whose buffer is free
    if (s_cache && roomForJournal()) s_journal.recover(s_cache->cache_buf);
#ifdef EXTRAFS   // here too, and not when that storage opens: both are whole before either is read
    if (s_cache && roomForJournal(CONTACTS_JOURNAL_AT)) s_contacts.recover(s_cache->cache_buf);
#endif
  }
  return beginWithCopy(fs);
}

#ifdef LOU_SECOND_COPY
#define ED25519_NO_SEED 1
#include <ed_25519.h>
// For size: it runs at the start and when a key is saved, and built for speed it took 25 kB.
#pragma GCC optimize ("Os")
#include "SecondCopy.h"
#include "SecondCopyHooks.h"

using namespace Adafruit_LittleFS_Namespace;

#define COPY_AT  (JOURNAL_AT - 2 * FLASH_JOURNAL_PAGE)

bool realFormat(Adafruit_LittleFS* fs) asm("__real__ZN17Adafruit_LittleFS6formatEv");
bool wrapFormat(Adafruit_LittleFS* fs) asm("__wrap__ZN17Adafruit_LittleFS6formatEv");

static bool s_starting = false, s_keep = false, s_from_memory = false;

static bool roomForCopy() {
  return s_cache && (uint32_t)&__etext + ((uint32_t)&__data_end__ - (uint32_t)&__data_start__) <= COPY_AT;
}

// The lock is taken for one operation at a time. Held over a whole copy it would wait for the storage's lock while a
// task that has that one waits for this.
struct CopyIo : Nrf52Io {
  bool erase(uint32_t page) override { CacheLock lock; return Nrf52Io::erase(page); }
  bool write(uint32_t addr, const void* src, uint32_t len) override { CacheLock lock; return Nrf52Io::write(addr, src, len); }
};
static CopyIo s_copy_io;

struct Nrf52Store : SecondCopyStore {
  InternalFileSystem& fs;
  bool opened = false;
  explicit Nrf52Store(InternalFileSystem& f) : fs(f) {}
  static const char* name(bool key) { return key ? "/_main.id" : "/prefs.json"; }

  bool open() override { return opened = fs.Adafruit_LittleFS::begin(); }
  bool blank() override {
    for (const uint32_t* p = (const uint32_t*)STORE_FIRST; p < (const uint32_t*)STORE_END; p++) if (*p != 0xFFFFFFFFu) return false;
    return true;
  }
  bool format() override {
    if (opened) realFormat(&fs);
    return realBegin(&fs);   // one that is not open is erased by the core
  }
  bool erasedOnPurpose() override {
    fs._lockFS();
    lfs_dir_t dir;
    lfs_info info;
    int err = lfs_dir_open(fs._getFS(), &dir, "/");
    bool only = err == 0;
    if (only) {
      while ((err = lfs_dir_read(fs._getFS(), &dir, &info)) > 0) {
        if (strcmp(info.name, ".") && strcmp(info.name, "..") && strcmp(info.name, "adafruit")) only = false;
      }
      lfs_dir_close(fs._getFS(), &dir);
    }
    fs._unlockFS();
    return only && err == 0;
  }
  uint32_t readFile(const char* path, uint8_t* dst, uint32_t room) {
    if (!fs.exists(path)) return 0;
    File file = fs.open(path, FILE_O_READ);
    if (!file) return 0;
    const uint32_t len = file.size();
    const int n = len > room ? 0 : file.read(dst, len);
    file.close();
    return n > 0 && (uint32_t)n == len ? len : 0;
  }
  uint32_t read(bool key, uint8_t* dst, uint32_t room) override { return readFile(name(key), dst, room); }
  bool write(bool key, const uint8_t* src, uint32_t len) override {
    fs.remove(name(key));
    File file = fs.open(name(key), FILE_O_WRITE);
    if (!file) return false;
    const bool ok = file.write(src, len) == len;
    file.close();
    return ok;
  }
  bool soundKey(const uint8_t* file) override { return secondCopyKeySound(ed25519_derive_pub, file); }
};

// Two pages of memory for as long as they are needed. Without them, or without the flash pages, it is as before lou-25.
struct CopyAtWork {
  uint8_t* buf = roomForCopy() ? (uint8_t*)malloc(2 * FLASH_JOURNAL_PAGE) : NULL;
  Nrf52Store store{InternalFS};
  SecondCopy copy{s_copy_io, COPY_AT, buf};
  ~CopyAtWork() {
    if (buf) memset(buf, 0, 2 * FLASH_JOURNAL_PAGE);
    free(buf);
  }
};

static bool beginWithCopy(InternalFileSystem* fs) {
  static bool done = false;   // Bluetooth opens it once more
  s_starting = true;          // also in the core's own opening: its format is no factory reset
  if (!done) {
    done = true;
    CopyAtWork w;
    if (w.buf) s_from_memory = w.copy.start(w.store) == SECOND_COPY_FROM_MEMORY;
  }
  const bool ok = realBegin(fs);   // already open, or as the core does it
  s_starting = false;
  return ok;
}

bool wrapFormat(Adafruit_LittleFS* fs) {
  if (fs == &InternalFS && !s_starting && roomForCopy()) {
    if (s_keep) {
      s_keep = false;
      CopyAtWork w;
      // A copy without its mark: a cut before the key is saved again would look like an erase on purpose.
      if (!w.buf || (!w.copy.mark() && w.copy.copiedKey())) return false;
    } else {
      SecondCopy(s_copy_io, COPY_AT, NULL).forget();
    }
  }
  return realFormat(fs);
}

void secondCopyBeforeKeySave() {
  CopyAtWork w;
  if (w.buf) w.copy.mark();
}

void secondCopyFollow() {
  CopyAtWork w;
  if (w.buf) w.copy.refresh(w.store);
}

bool secondCopyKey(uint8_t key[96]) {
  if (!s_from_memory) return false;
  CopyAtWork w;
  const uint8_t* copied = w.buf ? w.copy.copiedKey() : NULL;
  if (copied) {
    secondCopyKeyPrivateFirst(key, copied);
    Serial.println("The storage takes no key: running on its copy");
  }
  return copied != NULL;
}

void secondCopyKeepThroughFormat() { s_keep = true; }
#endif

#endif
