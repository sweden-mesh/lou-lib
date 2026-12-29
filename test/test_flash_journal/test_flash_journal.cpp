// A flash page rewritten through the journal (src/helpers/FlashJournal.h, lou-25): a power cut at any
// flash operation leaves the page as it was or as it was to be, after the next start.
#include <gtest/gtest.h>
#include <algorithm>
#include <vector>
#include "helpers/FlashJournal.h"

static const uint32_t PG = FLASH_JOURNAL_PAGE, BASE = 0xCF000, STORE = BASE + FLASH_JOURNAL_SIZE, STORE_END = STORE + 2 * PG;

static const uint32_t LOG_PAGE = FLASH_JOURNAL_PLACES * PG;
struct Cut {};
struct FakeFlash : FlashJournalIo {
  std::vector<uint8_t> mem = std::vector<uint8_t>(STORE_END - BASE, 0xFF);
  std::vector<int> wear = std::vector<int>((STORE_END - BASE) / PG, 0);
  int ops = 0, cut_at = 0, part = 0;   // part: 0 not begun, 1 half done, 2 done, then the power goes
  int refuse = 0, refuse2 = 0;         // the operations that report failure and do nothing
  int refuse_to = 0;                   // with it: every operation from refuse to refuse_to
  int lost = 0;                        // the write that reports success and stores nothing
  uint32_t dead = 0;                   // a page whose writes report success and store wrong bits
  bool rewrites_word = false;
  unsigned seed = 7;
  unsigned rnd() { return (seed = seed * 1103515245u + 12345u) >> 8; }

  bool erase(uint32_t p) override {
    EXPECT_EQ(p % PG, 0u);
    bool cut = ++ops == cut_at;
    if (ops == refuse || ops == refuse2 || (ops > refuse && ops <= refuse_to)) return false;
    if (!cut || part) {
      wear[(p - BASE) / PG]++;
      for (uint32_t i = 0; i < PG; i++) mem[p - BASE + i] |= cut && part == 1 ? (rnd() & rnd()) : 0xFF;
    }
    if (cut) throw Cut();
    return true;
  }
  bool write(uint32_t a, const void* src, uint32_t n) override {
    // The core writes in two halves of whole words: anything smaller than two words is lost there.
    EXPECT_EQ(a % 4, 0u); EXPECT_EQ(n % 8, 0u);
    const uint8_t* s = (const uint8_t*)src;
    bool cut = ++ops == cut_at;
    if (ops == refuse || ops == refuse2 || (ops > refuse && ops <= refuse_to)) return false;
    if (ops == lost) return true;
    uint32_t len = !cut ? n : part == 0 ? 0 : part == 1 ? n / 8 * 4 : n;
    for (uint32_t i = 0; i < len; i++) {
      if (mem[a - BASE + i] != 0xFF && s[i] != 0xFF) rewrites_word = true;
      mem[a - BASE + i] &= (a & ~(PG - 1)) == dead ? (s[i] & 0xFE) : s[i];
    }
    if (cut) throw Cut();
    return true;
  }
  void read(void* d, uint32_t a, uint32_t n) override { memcpy(d, &mem[a - BASE], n); }
  uint32_t chip = 0x1234567;           // what only this chip knows
  uint32_t sum(uint32_t p, const uint8_t* d) override {
    uint32_t x = chip ^ p;
    for (uint32_t i = 0; i < PG; i++) x = (x ^ d[i]) * 16777619u;
    return x;
  }
  void mask(uint32_t p, uint32_t sum, uint8_t* d) override {
    uint32_t x = chip ^ p * 2654435761u ^ sum;
    for (uint32_t i = 0; i < PG; i++) { x = x * 1664525u + 1013904223u; d[i] ^= (uint8_t)(x >> 24); }
  }
  std::vector<uint8_t> page(uint32_t p) { return std::vector<uint8_t>(&mem[p - BASE], &mem[p - BASE] + PG); }
};

static std::vector<uint8_t> data(int v) {
  std::vector<uint8_t> d(PG);
  for (uint32_t i = 0; i < PG; i++) d[i] = (uint8_t)(v * 31 + i * 7 + (i >> 8));
  return d;
}
static bool start(FakeFlash& f) {
  uint8_t buf[PG];
  return FlashJournal(f, BASE, STORE, STORE_END).recover(buf);
}

TEST(FlashJournal, WritesThePageAndLeavesNothingToPutBack) {
  FakeFlash f; FlashJournal j(f, BASE, STORE, STORE_END);
  EXPECT_FALSE(start(f));
  EXPECT_TRUE(j.save(STORE, data(1).data()));
  EXPECT_EQ(f.page(STORE), data(1));
  EXPECT_FALSE(start(f));
  EXPECT_FALSE(f.rewrites_word);
}

// Before the first save, in the first notes, around a full log, and with old program code in the spare pages.
TEST(FlashJournal, ACutAnywhereLeavesTheOldPageOrTheNew) {
  for (int before : { 0, 1, 3, 4, 126, 127, 128, 129, -1 }) {
    FakeFlash base;
    FlashJournal prep(base, BASE, STORE, STORE_END);
    if (before < 0) for (uint32_t i = 0; i < FLASH_JOURNAL_SIZE; i++) base.mem[i] = (uint8_t)base.rnd();
    ASSERT_TRUE(prep.save(STORE + PG, data(50).data()) || before == 0);
    for (int i = 1; i < before; i++) ASSERT_TRUE(prep.save(STORE + PG * (i % 2), data(i).data()));
    const auto old0 = base.page(STORE), old1 = base.page(STORE + PG);
    base.ops = 0;
    FakeFlash whole = base;
    FlashJournal(whole, BASE, STORE, STORE_END).save(STORE, data(200).data());
    for (int cut = 1; cut <= whole.ops; cut++) for (int part = 0; part < 3; part++) {
      FakeFlash f = base; f.cut_at = cut; f.part = part;
      EXPECT_THROW(FlashJournal(f, BASE, STORE, STORE_END).save(STORE, data(200).data()), Cut);
      f.cut_at = 0; f.ops = 0;
      FakeFlash once = f;
      start(once);
      auto now = once.page(STORE);
      EXPECT_TRUE(now == old0 || now == data(200)) << before << " saves before, cut " << cut << "/" << part;
      EXPECT_EQ(once.page(STORE + PG), old1);
      EXPECT_FALSE(start(once)) << "put back twice";
      EXPECT_TRUE(FlashJournal(once, BASE, STORE, STORE_END).save(STORE, data(201).data()));
      EXPECT_EQ(once.page(STORE), data(201));
      EXPECT_FALSE(start(once));
      for (int c2 = 1; c2 <= once.ops && c2 <= 4; c2++) for (int p2 = 0; p2 < 3; p2++) {   // the power goes while it is put back
        FakeFlash again = f; again.cut_at = c2; again.part = p2;
        try { start(again); } catch (Cut&) {}
        again.cut_at = 0;
        start(again);
        EXPECT_EQ(again.page(STORE), now) << cut << "/" << part << " then " << c2 << "/" << p2;
      }
    }
  }
}

TEST(FlashJournal, SpreadsTheWear) {
  FakeFlash f; FlashJournal j(f, BASE, STORE, STORE_END);
  for (int i = 0; i < 1280; i++) ASSERT_TRUE(j.save(STORE, data(i).data()));
  for (int i = 0; i < 4; i++) EXPECT_EQ(f.wear[i], 320);
  EXPECT_LE(f.wear[4], 10);
  EXPECT_EQ(f.wear[5], 1280);
}

TEST(FlashJournal, AWornSparePageDoesNotStopASave) {
  FakeFlash f; FlashJournal j(f, BASE, STORE, STORE_END);
  f.dead = BASE;
  EXPECT_TRUE(j.save(STORE, data(3).data()));
  EXPECT_EQ(f.page(STORE), data(3));
  EXPECT_FALSE(start(f));
}

// One worn spare place of the four: the next one is used, and a cut still leaves the old page or the new, around a full log too.
TEST(FlashJournal, AWornSparePageIsPassedOver) {
  for (uint32_t worn = 0; worn < 4; worn++) for (int before : { 0, 1, 2, 3, 95, 96, 97 }) {
    FakeFlash base; base.dead = BASE + worn * PG;
    FlashJournal prep(base, BASE, STORE, STORE_END);
    for (int i = 0; i <= before; i++) ASSERT_TRUE(prep.save(STORE, data(i).data()));
    base.ops = 0;
    FakeFlash whole = base;
    ASSERT_TRUE(FlashJournal(whole, BASE, STORE, STORE_END).save(STORE, data(200).data()));
    EXPECT_FALSE(start(whole));
    for (int cut = 1; cut <= whole.ops; cut++) for (int part = 0; part < 3; part++) {
      FakeFlash f = base; f.cut_at = cut; f.part = part;
      EXPECT_THROW(FlashJournal(f, BASE, STORE, STORE_END).save(STORE, data(200).data()), Cut);
      f.cut_at = 0;
      start(f);
      EXPECT_TRUE(f.page(STORE) == data(before) || f.page(STORE) == data(200)) << worn << ", " << before << " before, cut " << cut << "/" << part;
    }
  }
}

// The flash refuses one operation, whichever: the page is right all the same, and stays right.
TEST(FlashJournal, OneRefusedOperationDoesNotStopASave) {
  for (int before : { 2, 128 }) for (int n = 1; n <= 8; n++) {
    FakeFlash f; FlashJournal j(f, BASE, STORE, STORE_END);
    for (int i = 0; i < before; i++) ASSERT_TRUE(j.save(STORE, data(i).data()));
    f.ops = 0; f.refuse = n;
    EXPECT_TRUE(j.save(STORE, data(77).data())) << n;
    f.refuse = 0;
    start(f);
    EXPECT_EQ(f.page(STORE), data(77)) << n;
  }
}

// One save's cross-out is refused, and in the next save something else: the older page never comes back.
TEST(FlashJournal, TwoRefusedOperationsDoNotBringAnOldPageBack) {
  for (int before : { 2, 126, 127, 128 }) for (int a = 1; a <= 14; a++) for (int b = a + 1; b <= 14; b++) {
    FakeFlash f; FlashJournal j(f, BASE, STORE, STORE_END);
    for (int i = 0; i < before; i++) ASSERT_TRUE(j.save(STORE, data(i).data()));
    f.ops = 0; f.refuse = a; f.refuse2 = b;
    bool first = j.save(STORE, data(70).data()), second = j.save(STORE, data(77).data());
    f.refuse = f.refuse2 = 0;
    start(f);
    if (second) EXPECT_EQ(f.page(STORE), data(77)) << before << ": " << a << " and " << b;
    (void)first;
  }
}

// The log page is worn and stores the note wrong: the save goes through, and nothing is put back from it.
TEST(FlashJournal, AWornLogDoesNotStopASave) {
  FakeFlash f; FlashJournal j(f, BASE, STORE, STORE_END);
  f.dead = BASE + LOG_PAGE;
  EXPECT_TRUE(j.save(STORE, data(3).data()));
  EXPECT_EQ(f.page(STORE), data(3));
  EXPECT_FALSE(start(f));
}

// Page A could not be written, and its note stays open. Page B is then saved without a note of its own:
// that must not close A's note, or the next start leaves A broken.
TEST(FlashJournal, AnotherPagesOpenNoteIsLeftAlone) {
  FakeFlash f; FlashJournal j(f, BASE, STORE, STORE_END);
  f.refuse = 5; f.refuse_to = 10;   // A: written page refused, erase refused; B: the erase of all four spare pages refused
  EXPECT_FALSE(j.save(STORE, data(1).data()));
  EXPECT_TRUE(j.save(STORE + PG, data(2).data()));
  EXPECT_TRUE(start(f));
  EXPECT_EQ(f.page(STORE), data(1));
  EXPECT_EQ(f.page(STORE + PG), data(2));
}

// The log is full and its erase is refused, save after save: the last note is crossed out once, not
// again and again (a word may be written twice between two erases).
TEST(FlashJournal, AClosedNoteIsNotCrossedOutAgain) {
  FakeFlash f; FlashJournal j(f, BASE, STORE, STORE_END);
  for (int i = 0; i < FLASH_JOURNAL_NOTES; i++) ASSERT_TRUE(j.save(STORE, data(i).data()));
  for (int i = 0; i < 5; i++) {
    f.ops = 0; f.refuse = 1;   // the log's erase; then the page's erase and write are all that is left
    ASSERT_TRUE(j.save(STORE, data(50 + i).data()));
    EXPECT_EQ(f.ops, 3);
  }
  EXPECT_EQ(f.page(STORE), data(54));
}

// A save is six operations: spare page erased and written, note, page erased and written, crossed out.
// The first save is not crossed out, and the second one's note is reported as written but is not there.
TEST(FlashJournal, ANoteThatWasNeverStoredDoesNotLeaveTheOldOneOpen) {
  FakeFlash f; FlashJournal j(f, BASE, STORE, STORE_END);
  f.refuse = 6; f.lost = 9;
  EXPECT_TRUE(j.save(STORE, data(1).data()));
  EXPECT_TRUE(j.save(STORE, data(2).data()));
  start(f);
  EXPECT_EQ(f.page(STORE), data(2));
}

// The page reads right but its last words may be weak: with an open note it is written again.
TEST(FlashJournal, AnOpenNoteAlwaysWritesThePageAgain) {
  FakeFlash f; FlashJournal j(f, BASE, STORE, STORE_END);
  f.cut_at = 5; f.part = 2;   // the page is written, the note not crossed out
  EXPECT_THROW(j.save(STORE, data(3).data()), Cut);
  f.cut_at = 0;
  const int before = f.wear[5];
  EXPECT_TRUE(start(f));
  EXPECT_EQ(f.wear[5], before + 1);
  EXPECT_EQ(f.page(STORE), data(3));
}

TEST(FlashJournal, APageThatDoesNotTakeTheDataIsTriedAgainAtTheNextStart) {
  FakeFlash f; FlashJournal j(f, BASE, STORE, STORE_END);
  f.dead = STORE;
  EXPECT_FALSE(j.save(STORE, data(3).data()));
  EXPECT_FALSE(start(f));
  f.dead = 0;
  EXPECT_TRUE(start(f));
  EXPECT_EQ(f.page(STORE), data(3));
}

TEST(FlashJournal, LooksAfterItsOwnPagesOnly) {
  FakeFlash f; FlashJournal j(f, BASE, STORE + PG, STORE_END);
  EXPECT_FALSE(j.looksAfter(STORE));
  EXPECT_TRUE(j.looksAfter(STORE + PG));
  EXPECT_FALSE(j.looksAfter(STORE_END));
  // A note for a page outside them is not followed.
  uint8_t buf[PG];
  FakeFlash g; FlashJournal wide(g, BASE, STORE, STORE_END);
  g.cut_at = 4; g.part = 2;   // the page erased, nothing written
  EXPECT_THROW(wide.save(STORE, data(4).data()), Cut);
  g.cut_at = 0;
  EXPECT_FALSE(FlashJournal(g, BASE, STORE + PG, STORE_END).recover(buf));
  EXPECT_TRUE(start(g));
  EXPECT_EQ(g.page(STORE), data(4));
}

// The power goes after the note is whole and the page is erased, then something in the note or in the
// spare page is no longer what was written: nothing is put back from it.
static FakeFlash halfDone(int before = 0) {
  FakeFlash f; FlashJournal j(f, BASE, STORE, STORE_END);
  for (int i = 0; i < before; i++) j.save(STORE, data(i).data());
  f.ops = 0; f.cut_at = 4; f.part = 2;
  EXPECT_THROW(j.save(STORE, data(9).data()), Cut);
  f.cut_at = 0;
  return f;
}
static const uint32_t LOG = FLASH_JOURNAL_PLACES * PG;

TEST(FlashJournal, NothingIsPutBackFromADamagedNoteOrSparePage) {
  FakeFlash whole = halfDone(), f = whole;
  EXPECT_TRUE(start(f));
  EXPECT_EQ(f.page(STORE), data(9));
  f = whole; f.mem[100] ^= 1;          // the spare page
  EXPECT_FALSE(start(f));
  f = whole; f.mem[LOG + 5] ^= 0x10;   // the page's address in the note: now the next page
  EXPECT_FALSE(start(f));
  EXPECT_EQ(f.page(STORE + PG), std::vector<uint8_t>(PG, 0xFF));
}

// A note names its place. One copied to another row, as old program code there could be, is not followed.
TEST(FlashJournal, ANoteInTheWrongRowIsNotFollowed) {
  FakeFlash f = halfDone();
  memcpy(&f.mem[LOG + FLASH_JOURNAL_NOTE], &f.mem[LOG], FLASH_JOURNAL_NOTE);
  memcpy(&f.mem[PG], &f.mem[0], PG);
  EXPECT_FALSE(start(f));
}

// The spare page stored a wrong bit and the power goes while the page itself is written: a note would
// point to bad data, so its row stays empty, and the next place gets the note.
TEST(FlashJournal, NoNoteForASparePageThatIsWrong) {
  FakeFlash f; FlashJournal j(f, BASE, STORE, STORE_END);
  f.dead = BASE;
  EXPECT_TRUE(j.save(STORE, data(3).data()));
  for (uint32_t i = 0; i < FLASH_JOURNAL_NOTE; i++) ASSERT_EQ(f.mem[LOG + i], 0xFF) << i;
  EXPECT_EQ(f.mem[LOG + FLASH_JOURNAL_NOTE], 1);
}

// The bootloader shows the spare places to a computer. Whatever happens to the save, no piece of the page
// (16 looked for, spread over it) stands there as it is, and the caller's buffer is as it was.
static bool shows(const FakeFlash& f, const std::vector<uint8_t>& d) {
  for (uint32_t i = 0; i + 8 <= PG; i += 256)
    if (std::search(f.mem.begin(), f.mem.begin() + FLASH_JOURNAL_SIZE, d.begin() + i, d.begin() + i + 8) != f.mem.begin() + FLASH_JOURNAL_SIZE) return true;
  return false;
}
TEST(FlashJournal, TheSparePlacesNeverShowThePage) {
  { FakeFlash f; memcpy(&f.mem[PG + 40], &data(5)[768], 8); ASSERT_TRUE(shows(f, data(5))); }   // the look itself works
  FakeFlash full;   // the next save erases the log first: seven operations instead of six
  { FlashJournal j(full, BASE, STORE, STORE_END); for (int i = 0; i < (int)FLASH_JOURNAL_NOTES; i++) j.save(STORE, data(100).data()); }
  EXPECT_FALSE(shows(full, data(100)));
  full.ops = 0;
  for (bool log_full : { false, true }) for (int cut = 0; cut <= 7; cut++) for (int part = 0; part < 3; part++) for (int refuse = 0; refuse <= 7; refuse++) {
    FakeFlash f = log_full ? full : FakeFlash(); FlashJournal j(f, BASE, STORE, STORE_END);
    f.cut_at = cut; f.part = part; f.refuse = refuse;
    auto d = data(5);
    bool cut_off = false;
    try { j.save(STORE, d.data()); } catch (Cut&) { cut_off = true; }
    EXPECT_FALSE(shows(f, data(5))) << cut << "/" << part << " refused " << refuse;
    if (!cut_off) EXPECT_EQ(d, data(5));
    f.cut_at = f.refuse = 0;
    start(f);
    EXPECT_FALSE(shows(f, data(5)));
  }
}

// Two files from the same radio, before and after a change: what both have in common must not show what
// the mask is. Another chip can not read them at all.
TEST(FlashJournal, OtherContentHasAnotherMaskAndAnotherChipReadsNothing) {
  auto a = data(5), b = a; b[2000] ^= 1;
  FakeFlash f, g;
  FlashJournal(f, BASE, STORE, STORE_END).save(STORE, a.data());
  FlashJournal(g, BASE, STORE, STORE_END).save(STORE, b.data());
  int same = 0;
  for (uint32_t i = 0; i < PG; i++) same += f.mem[i] == g.mem[i];
  EXPECT_LT(same, 64);
  FakeFlash other = halfDone();
  other.chip ^= 1;
  EXPECT_FALSE(start(other));
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
