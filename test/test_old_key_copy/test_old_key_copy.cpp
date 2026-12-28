// Old copies of the private key are found in the flash and written over (src/helpers/OldKeyCopy.h, lou-26).
#include <gtest/gtest.h>
#include <algorithm>
#include <vector>
#include "helpers/OldKeyCopy.h"

static const size_t SIZE = 0x19000, KEY = 64;   // the second file system: 100 KB

struct Flash {
  std::vector<uint8_t> mem = std::vector<uint8_t>(SIZE, 0xFF);
  std::vector<uint8_t> key = std::vector<uint8_t>(KEY);
  std::vector<size_t> zeroed;
  Flash() { for (size_t i = 0; i < KEY; i++) key[i] = (uint8_t)(i * 37 + 11); }
  void put(size_t at) { std::copy(key.begin(), key.end(), mem.begin() + at); }
  bool holds() const { return std::search(mem.begin(), mem.end(), key.begin(), key.end()) != mem.end(); }
  int wipe() {
    return wipeKeyCopies(mem.data(), mem.size(), key.data(), key.size(), [this](size_t at, size_t len) {
      ASSERT_LE(at + len, mem.size());
      zeroed.push_back(at);
      std::fill_n(mem.begin() + at, len, 0);
    });
  }
};

TEST(OldKeyCopy, EveryCopyGoesAndNothingElseChanges) {
  Flash f;
  for (size_t i = 0; i < SIZE; i++) f.mem[i] = (uint8_t)(i * 31 + i / 256);   // other files
  const auto before = f.mem;
  // the first block, one that ends a page, one across a page, and the last place there is
  const std::vector<size_t> at = {32, 4096 - KEY, 5 * 4096 - 32, SIZE - KEY};
  for (size_t a : at) f.put(a);
  EXPECT_EQ(f.wipe(), 4);
  EXPECT_EQ(f.zeroed, at);
  EXPECT_FALSE(f.holds());
  for (size_t i = 0; i < SIZE; i++) {
    bool in_copy = false;
    for (size_t a : at) in_copy |= i >= a && i < a + KEY;
    ASSERT_EQ(f.mem[i], in_copy ? 0 : before[i]) << i;
  }
}

TEST(OldKeyCopy, NothingIsWrittenWhenThereIsNoCopy) {
  Flash f;
  EXPECT_EQ(f.wipe(), 0);
  f.put(4096);
  f.mem[4096 + KEY - 1] ^= 1;       // all but the last byte: another radio's, or damaged
  f.put(8192);
  f.mem[8192] ^= 1;                 // all but the first
  EXPECT_EQ(f.wipe(), 0);
  EXPECT_TRUE(f.zeroed.empty());
}

TEST(OldKeyCopy, ASecondStartFindsNothing) {
  Flash f;
  f.put(1024);
  EXPECT_EQ(f.wipe(), 1);
  EXPECT_EQ(f.wipe(), 0);
  EXPECT_EQ(f.zeroed.size(), 1u);   // so the flash is not worn by it
}

TEST(OldKeyCopy, AnEmptyKeyMatchesNothing) {
  for (int b : {0x00, 0xFF}) {
    Flash f;
    std::fill(f.key.begin(), f.key.end(), (uint8_t)b);
    std::fill(f.mem.begin(), f.mem.end(), (uint8_t)b);
    EXPECT_EQ(f.wipe(), 0) << b;
  }
}

TEST(OldKeyCopy, AnAreaSmallerThanTheKeyIsNotReadPastItsEnd) {
  Flash f;
  f.put(0);
  int writes = 0;
  // the last four bytes of the copy lie outside the area: reading on would find it whole
  EXPECT_EQ(wipeKeyCopies(f.mem.data(), KEY - 4, f.key.data(), KEY, [&](size_t, size_t) { writes++; }), 0);
  EXPECT_EQ(writes, 0);
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
