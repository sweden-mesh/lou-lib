#pragma once
// Old copies of the radio's private key in the nRF52's second file system (lou-26, NRF-STORE-6).
//
// Some companions once kept /_main.id there. Moving it back removes the file, but a removed file's bytes
// stay in the flash until its block is used again, and the bootloader shows that area as CURRENT.UF2.
// Writing over the file first does not help: littlefs writes to a new block and leaves the old one. So the
// flash itself is searched for the key, at each start: radios that moved theirs long ago are helped too.
#include <stddef.h>
#include <stdint.h>
#include <string.h>

// Looks through `size` bytes of flash, seen at `mem`, for the key. `zero(offset, len)` writes zeros over a
// copy. Returns how many were found. The file is 96 bytes and a block 128, so the key is whole in one block
// and starts on a word.
template <class Zero>
int wipeKeyCopies(const uint8_t* mem, size_t size, const uint8_t* key, size_t len, Zero zero) {
  size_t same = 1;
  while (same < len && key[same] == key[0]) same++;
  if (same >= len) return 0;   // no key (all zeros), or it would match empty flash
  int found = 0;
  for (size_t i = 0; i + len <= size; i += 4) {
    if (mem[i] != key[0] || memcmp(mem + i, key, len) != 0) continue;
    zero(i, len);
    found++;
  }
  return found;
}
