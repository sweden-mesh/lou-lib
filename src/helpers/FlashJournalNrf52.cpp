// Puts FlashJournal.h under the nRF52 core's page cache (lou-25, NRF-STORE-1). The base's
// platformio.ini defines LOU_FLASH_JOURNAL and has the linker send these calls here:
//   -Wl,--wrap=flash_cache_write -Wl,--wrap=flash_cache_flush -Wl,--wrap=flash_cache_read
//   -Wl,--wrap=_ZN18InternalFileSystem5beginEv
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

// The spare pages lie in the program's own area. An image that reaches them does without.
static bool roomForJournal() {
  uint32_t end = (uint32_t)&__etext + ((uint32_t)&__data_end__ - (uint32_t)&__data_start__);
  return end <= JOURNAL_AT;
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
  if (!s_journal.looksAfter(fc->cache_addr) || !roomForJournal()) {
    __real_flash_cache_flush(fc);
    return;
  }
  if (!fc->verify(fc->cache_addr, fc->cache_buf, FLASH_CACHE_SIZE)) {
    ledOn(LED_BUILTIN);
    s_journal.save(fc->cache_addr, fc->cache_buf);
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

bool wrapBegin(InternalFileSystem* fs) {
  static bool looked = false;
  if (!looked) {
    looked = true;
    flash_nrf5x_flush();   // nothing to write yet: hands us the core's cache, whose buffer is free
    if (s_cache && roomForJournal()) s_journal.recover(s_cache->cache_buf);
  }
  return realBegin(fs);
}

#endif
