#pragma once
#include <stdint.h>
#include <string.h>

// A list that is written again keeps its old version until the new one is whole (lou-26, NRF-STORE-8).
//
// littlefs writes a changed file to new blocks and points at them when the file is closed. A file that is opened and cut to
// nothing therefore still has its old contents after a power cut, but a file that is removed first does not, and that is what the core's
// companion does with its contacts and channels.
//
// Old and new need room side by side: in the 100 KB of an nRF52840 that is up to 240 contacts, both before and after the change.
// Where there is no room, the list is written as before, and a cut then costs it.
// Pure, but for the file calls, which are those of the nRF52 core. Tested with its real littlefs in planning/firmware/nrf52-storage.

// A file that is made for the first time gets its name when it is whole: else a start after a power cut takes the beginning of it
// for all of it. `write(file)` gives how many bytes it wrote, or -1. `right()` looks at what was written, before it gets its name.
template <class FS, class WRITE, class RIGHT>
bool makeWhole(FS& fs, const char* name, const char* while_writing, uint8_t for_reading, uint8_t for_writing, WRITE write, RIGHT right) {
  fs.remove(while_writing);
  int32_t bytes = -1;
  {
    auto file = fs.open(while_writing, for_writing);
    if (file) { bytes = write(file); file.close(); }
  }
  if (bytes >= 0) {
    auto file = fs.open(while_writing, for_reading);     // the core's close() does not say when it failed
    const bool whole = file && (int32_t)file.size() == bytes;
    if (file) file.close();
    if (whole && right() && fs.rename(while_writing, name)) return true;
  }
  fs.remove(while_writing);
  return false;
}
template <class FS, class WRITE>
bool makeWhole(FS& fs, const char* name, const char* while_writing, uint8_t for_reading, uint8_t for_writing, WRITE write) {
  return makeWhole(fs, name, while_writing, for_reading, for_writing, write, [] { return true; });
}

// How much a file holds: 0 also when there is none, -1 when it is there and can't be opened, for want of memory.
template <class FS>
int32_t bytesIn(FS& fs, const char* name, uint8_t for_reading) {
  auto file = fs.open(name, for_reading);
  if (!file) return fs.exists(name) ? -1 : 0;
  const int32_t bytes = file.size();
  file.close();
  return bytes;
}

template <class FS>
bool sameFile(FS& a, const char* name, FS& b, const char* name_b, uint8_t for_reading) {
  auto x = a.open(name, for_reading), y = b.open(name_b, for_reading);
  bool same = x && y && x.size() == y.size();
  uint8_t p[64], q[64];
  for (uint32_t left = same ? x.size() : 0; same && left > 0;) {
    const uint32_t n = left < sizeof(p) ? left : sizeof(p);
    same = (uint32_t)x.read(p, n) == n && (uint32_t)y.read(q, n) == n && memcmp(p, q, n) == 0;
    left -= n;
  }
  if (x) x.close();
  if (y) y.close();
  return same;
}

// Moves a file to another storage. The old one goes when the new one reads the same.
template <class FS>
bool moveWhole(FS& from, FS& to, const char* name, const char* while_writing, uint8_t for_reading, uint8_t for_writing) {
  auto old = from.open(name, for_reading);
  if (!old) return false;
  const bool ok = makeWhole(to, name, while_writing, for_reading, for_writing, [&old](decltype(old)& file) -> int32_t {
    uint8_t buf[64];
    int32_t bytes = 0;
    for (int n; (n = old.read(buf, sizeof(buf))) > 0; bytes += n) if ((int)file.write(buf, n) != n) return -1;
    return bytes == (int32_t)old.size() ? bytes : -1;
  }, [&] { return sameFile(from, name, to, while_writing, for_reading); });
  old.close();
  if (ok) from.remove(name);
  return ok;
}

// At each start: what an older build kept in another storage comes over, once. The list in use wins: an old one beside it was
// copied before a power cut, or made by an older build in between. An empty one in use is a move that such a build was cut off in.
template <class FS>
void bringOver(FS& from, FS& to, const char* name, const char* while_writing, uint8_t for_reading, uint8_t for_writing) {
  if (!from.exists(name)) return;
  const int32_t in_use = bytesIn(to, name, for_reading);
  if (in_use > 0) from.remove(name);
  else if (in_use == 0) moveWhole(from, to, name, while_writing, for_reading, for_writing);
}

// Blocks for a new file of `bytes`: a block of 128 bytes holds 120 of them on average, since it also says where others lie.
// The margin is for the first blocks and for the folder, which littlefs may have to write anew.
inline bool keepOldFits(uint32_t blocks, uint32_t used, uint32_t block_size, uint32_t bytes) {
  if (used > blocks || block_size < 32) return false;
  return blocks - used >= bytes / (block_size - 8) + 1 + 8;
}

// `fits`: what keepOldFits said. `write(file)` writes it all and says whether it could.
template <class FS, class WRITE>
bool keepOldWrite(FS& fs, const char* name, uint8_t for_writing, bool fits, WRITE write) {
  if (fits) {
    auto file = fs.open(name, for_writing);
    if (file && file.seek(0) && file.truncate(0) && write(file)) {
      file.close();
      return true;
    }
    if (file) file.close();   // littlefs keeps the old file after a write that failed
  }
  fs.remove(name);
  auto file = fs.open(name, for_writing);
  if (!file) return false;
  const bool ok = write(file);
  file.close();
  return ok;
}
