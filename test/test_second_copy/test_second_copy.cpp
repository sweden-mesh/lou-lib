// The copy of key and settings outside the storage (src/helpers/SecondCopy.h, lou-26). Every row of the table in
// second-copy.md, and a power cut at every step in the pages and in the storage: they share one count of operations.
#include <gtest/gtest.h>
#include <map>
#include <string>
#include <vector>
#include "helpers/SecondCopy.h"

static const uint32_t PG = FLASH_JOURNAL_PAGE, BASE = 0xCD000;
typedef std::string Str;
struct Cut {};

struct World : FlashJournalIo, SecondCopyStore {
  // the two pages
  std::vector<uint8_t> mem = std::vector<uint8_t>(2 * PG, 0xFF);
  int wear[2] = { 0, 0 };
  int dead = -1;                 // a page that takes no writes
  // the storage: file names and contents
  std::map<Str, Str> files;
  bool opens = true, is_blank = false, lists = true, takes_key = true, formats = true, spoils = false, stuck = false, no_erase = false, gone = false;   // gone: a format failed, and nothing may touch it
  int formatted = 0;
  // the power
  int ops = 0, cut_at = 0, part = 0;   // 0: the step has not begun, 1: half done, 2: done
  unsigned seed = 7;
  unsigned rnd() { return (seed = seed * 1103515245u + 12345u) >> 8; }
  bool step(bool& cut) { cut = ++ops == cut_at; return !cut || part; }

  bool erase(uint32_t p) override {
    EXPECT_TRUE(p == BASE || p == BASE + PG);
    bool cut;
    if (step(cut) && !no_erase) {
      wear[(p - BASE) / PG]++;
      for (uint32_t i = 0; i < PG; i++) mem[p - BASE + i] |= cut && part == 1 ? (rnd() & rnd()) : 0xFF;
    }
    if (cut) throw Cut();
    return true;
  }
  bool write(uint32_t a, const void* src, uint32_t n) override {
    EXPECT_EQ(a % 4, 0u); EXPECT_EQ(n % 8, 0u);
    EXPECT_LE(a - BASE + n, 2 * PG);
    bool cut;
    if (step(cut) && (int)((a - BASE) / PG) != dead) {
      const uint32_t len = cut && part == 1 ? n / 8 * 4 : n;
      for (uint32_t i = 0; i < len; i++) {
        EXPECT_TRUE(mem[a - BASE + i] == 0xFF || (no_erase && ((const uint8_t*)src)[i] == 0)) << "written twice between two erases";
        mem[a - BASE + i] &= ((const uint8_t*)src)[i];
      }
    }
    if (cut) throw Cut();
    return true;
  }
  void read(void* d, uint32_t a, uint32_t n) override { memcpy(d, &mem[a - BASE], n); }
  uint32_t chip = 0x1234567;
  uint32_t sum(uint32_t p, const uint8_t* d) override {
    uint32_t x = chip ^ p;
    for (uint32_t i = 0; i < PG; i++) x = (x ^ d[i]) * 16777619u;
    return x;
  }
  void mask(uint32_t p, uint32_t sum, uint8_t* d) override {
    uint32_t x = chip ^ p * 2654435761u ^ sum;
    for (uint32_t i = 0; i < PG; i++) { x = x * 1664525u + 1013904223u; d[i] ^= (uint8_t)(x >> 24); }
  }

  bool open() override { return opens; }
  bool blank() override { return is_blank; }
  bool format() override {
    formatted++;
    bool cut;
    if (step(cut)) { files.clear(); opens = false; is_blank = !cut || part == 2; }
    if (cut) throw Cut();
    if (!formats) { gone = true; return false; }
    stuck = false;
    if (step(cut)) { is_blank = false; opens = !cut || part == 2; lists = true; }
    if (cut) throw Cut();
    return true;
  }
  bool erasedOnPurpose() override {
    if (!lists) return false;
    for (auto& f : files) if (f.first.compare(0, 9, "/adafruit") != 0) return false;
    return true;
  }
  static const char* name(bool key) { return key ? "/_main.id" : "/prefs.json"; }
  uint32_t read(bool key, uint8_t* dst, uint32_t room) override {
    EXPECT_FALSE(gone);
    if (!opens || !files.count(name(key)) || files[name(key)].size() > room) return 0;
    const Str& f = files[name(key)];
    memcpy(dst, f.data(), f.size());
    return f.size();
  }
  // As the firmware saves: remove, make anew, fill.
  bool write(bool key, const uint8_t* src, uint32_t len) override {
    EXPECT_FALSE(gone);
    if (!opens || stuck || (key && !takes_key)) return false;
    const Str whole((const char*)src, len);
    bool cut;
    if (step(cut)) files.erase(name(key));
    if (cut) throw Cut();
    if (step(cut)) files[name(key)] = cut && part == 1 ? Str() : whole.substr(0, cut ? len / 2 : len);
    if (key && spoils && files.count(name(key))) files[name(key)][20] ^= 1;
    if (cut) throw Cut();
    return true;
  }
  bool soundKey(const uint8_t* k) override {
    for (int i = 0; i < 32; i++) if (k[i] != (uint8_t)(k[32 + i] ^ 0x5A)) return false;
    return true;
  }
};

static Str aKey(int n) {
  Str k(96, 0);
  for (int i = 0; i < 64; i++) k[32 + i] = (char)(n * 37 + i * 11 + 1);   // the public half comes first
  for (int i = 0; i < 32; i++) k[i] = (char)(k[32 + i] ^ 0x5A);
  return k;
}
static Str prefs(int n) { return "{name:\"radio " + std::to_string(n) + "\",lat:1.5,mqtt:{on:1}}"; }

struct Copy : SecondCopy {
  std::vector<uint32_t> room;
  explicit Copy(World& w, std::vector<uint32_t>&& r = std::vector<uint32_t>(2 * PG / 4)) : SecondCopy(w, BASE, (uint8_t*)r.data()), room(std::move(r)) {}
};
static SecondCopyResult start(World& w) { return Copy(w).start(w); }
static bool refresh(World& w) { return Copy(w).refresh(w); }
static bool open(World& w) { return Copy(w).markOpen(); }
static Str copied(World& w) { Copy c(w); const uint8_t* k = c.copiedKey(); return k ? Str((const char*)k, 96) : Str(); }
static bool anywhere(World& w, const Str& key) {   // either page, unmasked by this very chip
  for (int p = 0; p < 2; p++) {
    World one = w;
    std::fill(one.mem.begin() + (1 - p) * PG, one.mem.begin() + (2 - p) * PG, 0xFF);
    if (copied(one) == key) return true;
  }
  return false;
}
// A radio that has run lou-26 for a while: key 1, settings 1, both pages written.
static World radio(int marks = 0) {
  World w;
  w.files["/_main.id"] = aKey(1);
  w.files["/prefs.json"] = prefs(1);
  EXPECT_TRUE(refresh(w));
  for (int i = 0; i < marks; i++) { EXPECT_TRUE(Copy(w).mark()); Copy(w).crossOut(); }
  w.ops = 0;
  return w;
}
static void broken(World& w) { w.opens = false; w.files.clear(); }

// Runs `what` with the power cut at each step, `starts` starts after it, and then `check`.
template <class F, class C> static void cutEverywhere(const World& before, F what, C check) {
  World whole = before;
  whole.ops = 0;
  what(whole);
  ASSERT_GT(whole.ops, 0);
  for (int cut = 1; cut <= whole.ops; cut++) for (int part = 0; part < 3; part++) {
    World w = before;
    w.ops = 0; w.cut_at = cut; w.part = part;
    EXPECT_THROW(what(w), Cut);
    w.cut_at = 0; w.ops = 0;
    World once = w;
    start(once);
    const int steps = once.ops;
    SCOPED_TRACE("cut " + std::to_string(cut) + "/" + std::to_string(part));
    check(once);
    for (int c2 = 1; c2 <= steps; c2++) for (int p2 = 0; p2 < 3; p2++) {   // and again during the next start
      World again = w;
      again.cut_at = c2; again.part = p2;
      EXPECT_THROW(start(again), Cut);
      again.cut_at = 0;
      start(again);
      SCOPED_TRACE("then " + std::to_string(c2) + "/" + std::to_string(p2));
      check(again);
    }
  }
}
static void hasKeyAndSettings(World& w) {
  EXPECT_EQ(w.files["/_main.id"], aKey(1));
  EXPECT_EQ(w.files["/prefs.json"], prefs(1));
  EXPECT_FALSE(open(w));
}

TEST(SecondCopy, BothPagesHoldTheKeyAndNothingIsWrittenTwice) {
  World w = radio();
  EXPECT_EQ(copied(w), aKey(1));
  EXPECT_EQ(w.wear[0], 1); EXPECT_EQ(w.wear[1], 1);
  for (int i = 0; i < 5; i++) { EXPECT_EQ(start(w), SECOND_COPY_AS_TODAY); EXPECT_TRUE(refresh(w)); }
  EXPECT_EQ(w.ops, 0) << "a radio that starts over and over writes nothing";
}

TEST(SecondCopy, NothingReadableLiesInThePages) {
  World w = radio();
  const Str raw((const char*)w.mem.data(), w.mem.size());
  EXPECT_EQ(raw.find(aKey(1).substr(0, 8)), Str::npos);
  EXPECT_EQ(raw.find("radio 1"), Str::npos);
  w.chip++;                        // the same flash in another radio
  EXPECT_EQ(copied(w), "");
}

TEST(SecondCopy, NewSettingsGoToTheOlderPageInTurn) {
  World w = radio();
  for (int i = 2; i < 10; i++) { w.files["/prefs.json"] = prefs(i); EXPECT_TRUE(refresh(w)); }
  EXPECT_EQ(w.wear[0], 5); EXPECT_EQ(w.wear[1], 5);
  broken(w);
  EXPECT_EQ(start(w), SECOND_COPY_PUT_BACK);
  EXPECT_EQ(w.files["/prefs.json"], prefs(9));
}

TEST(SecondCopy, ANewKeyLeavesTheOldOneInNeitherPage) {
  World w = radio();
  w.files["/_main.id"] = aKey(2);
  EXPECT_TRUE(refresh(w));
  EXPECT_FALSE(anywhere(w, aKey(1)));
  EXPECT_TRUE(anywhere(w, aKey(2)));
  // also when only one page still has the old key
  World half = radio();
  World other = half;
  other.files["/_main.id"] = aKey(2);
  EXPECT_TRUE(refresh(other));
  std::copy(half.mem.begin(), half.mem.begin() + PG, other.mem.begin());
  EXPECT_TRUE(refresh(other));
  EXPECT_FALSE(anywhere(other, aKey(1)));
}

TEST(SecondCopy, SettingsThatAreNotSoundNeverReplaceGoodOnes) {
  for (const Str& bad : { Str(), Str("{name:\"radio"), Str("{name:\"a\"}x"), Str("x"), Str("x{}"), Str("[]"), Str("}"), Str("{a:\"}"), Str("{a:\"\\\"}"), Str("{a:{b:1}") }) {
    World w = radio();
    w.files["/prefs.json"] = bad;
    EXPECT_TRUE(refresh(w));
    EXPECT_EQ(w.ops, 0) << bad;
    EXPECT_EQ(start(w), SECOND_COPY_PUT_BACK) << bad;
    EXPECT_EQ(w.files["/prefs.json"], prefs(1)) << bad;
  }
  for (const Str& good : { Str("{}"), Str("{a:\"\\\\\"}"), Str("{a:[1,2],b:\"}\"}\r\n") }) {
    World w = radio();
    w.files["/prefs.json"] = good;
    EXPECT_TRUE(refresh(w));
    broken(w);
    start(w);
    EXPECT_EQ(w.files["/prefs.json"], good);
  }
}

TEST(SecondCopy, SettingsUpToThePagesRoom) {
  const uint32_t room = SECOND_COPY_ROOM - SECOND_COPY_KEY;
  for (uint32_t len : { room, room + 1, PG, PG + 1 }) {
    World w = radio();
    const Str big = "{a:\"" + Str(len - 6, 'b') + "\"}";
    ASSERT_EQ(big.size(), len);
    w.files["/prefs.json"] = big;
    EXPECT_TRUE(refresh(w));
    EXPECT_EQ(w.ops > 0, len == room) << len;
    EXPECT_TRUE(refresh(w));
    broken(w);
    start(w);
    EXPECT_EQ(w.files["/prefs.json"], len == room ? big : prefs(1)) << len;
  }
}

TEST(SecondCopy, ARadioWithoutAStoreKeyMakesNoCopy) {
  World w;
  EXPECT_EQ(start(w), SECOND_COPY_AS_TODAY);
  EXPECT_FALSE(refresh(w));
  w.files["/_main.id"] = Str(96, 'x');       // its halves don't belong together
  EXPECT_FALSE(refresh(w));
  w.files["/_main.id"] = aKey(1).substr(0, 95);
  EXPECT_FALSE(refresh(w));
  EXPECT_FALSE(Copy(w).mark());
  EXPECT_EQ(w.ops, 0);
  broken(w);
  EXPECT_EQ(start(w), SECOND_COPY_AS_TODAY);
  EXPECT_EQ(w.formatted, 1) << "without a copy the storage is erased as the core does it";
}

// The table, row by row.
TEST(SecondCopy, ASoundKeyInTheStorageWins) {
  World w = radio();
  EXPECT_TRUE(Copy(w).mark());
  w.files["/_main.id"] = aKey(2);
  EXPECT_EQ(start(w), SECOND_COPY_AS_TODAY);
  EXPECT_FALSE(open(w)) << "left open it would bring the old key back after a later erase";
  EXPECT_EQ(w.files["/_main.id"], aKey(2));
  w.files.erase("/prefs.json");
  EXPECT_EQ(start(w), SECOND_COPY_AS_TODAY) << "the settings belong to another key";
  EXPECT_EQ(w.files.count("/prefs.json"), 0u);
}
TEST(SecondCopy, AStorageThatDoesNotOpen) {
  World w = radio();
  broken(w);
  EXPECT_EQ(start(w), SECOND_COPY_PUT_BACK);
  hasKeyAndSettings(w);
}
TEST(SecondCopy, ADamagedStorage) {
  for (int how = 0; how < 3; how++) {
    World w = radio();
    if (how == 0) w.files.erase("/_main.id");
    if (how == 1) w.files["/_main.id"][40] ^= 1;   // the half that the public one follows from
    if (how == 2) { w.files.clear(); w.lists = false; }
    EXPECT_EQ(start(w), SECOND_COPY_PUT_BACK) << how;
    hasKeyAndSettings(w);
    EXPECT_EQ(w.formatted, 0) << "the rest of the storage stays";
  }
}
TEST(SecondCopy, SoundSettingsInADamagedStorageStay) {
  World w = radio();
  w.files.erase("/_main.id");
  w.files["/prefs.json"] = prefs(5);
  EXPECT_EQ(start(w), SECOND_COPY_PUT_BACK);
  EXPECT_EQ(w.files["/prefs.json"], prefs(5));
}
TEST(SecondCopy, AStorageErasedOnPurposeTakesTheCopyWithIt) {
  for (int how = 0; how < 3; how++) {
    World w = radio(3);
    w.files.clear();
    if (how == 1) w.files["/adafruit/bond_prph/x"] = "pairing";
    if (how == 2) { w.opens = false; w.is_blank = true; }
    EXPECT_EQ(start(w), SECOND_COPY_FORGOTTEN) << how;
    EXPECT_FALSE(anywhere(w, aKey(1)));
    EXPECT_TRUE(w.opens);
    w.ops = 0;
    EXPECT_EQ(start(w), SECOND_COPY_AS_TODAY);
    EXPECT_EQ(w.ops, 0) << "blank pages are not erased again";
  }
}
TEST(SecondCopy, APutBackThatWasCutOffGoesOn) {
  for (bool blank : { false, true }) {
    World w = radio();
    EXPECT_TRUE(Copy(w).mark());
    w.files.clear();
    if (blank) { w.opens = false; w.is_blank = true; }
    EXPECT_EQ(start(w), SECOND_COPY_PUT_BACK);
    hasKeyAndSettings(w);
  }
}
TEST(SecondCopy, AStorageThatTakesNoKey) {
  World w = radio();
  broken(w);
  w.formats = false;
  EXPECT_EQ(start(w), SECOND_COPY_FROM_MEMORY);
  EXPECT_EQ(copied(w), aKey(1));
  World v = radio();
  broken(v);
  v.takes_key = false;
  EXPECT_EQ(start(v), SECOND_COPY_FROM_MEMORY);
  EXPECT_EQ(v.formatted, 1) << "just erased: once is enough";
  EXPECT_EQ(copied(v), aKey(1));
  EXPECT_TRUE(open(v)) << "the next start goes on with it";
  EXPECT_EQ(start(v), SECOND_COPY_FROM_MEMORY);
  World s = radio();
  broken(s);
  s.spoils = true;                              // it takes the key and gives back another
  EXPECT_EQ(start(s), SECOND_COPY_FROM_MEMORY);
  EXPECT_TRUE(open(s));
}

// The power cut, everywhere. 16 marks: the row is full and a mark goes to the other page.
TEST(SecondCopy, ACutWhileAStorageIsPutBack) {
  for (int marks : { 0, 1, 15, 16 }) {
    World w = radio(marks);
    broken(w);
    cutEverywhere(w, [](World& x) { start(x); }, hasKeyAndSettings);
    World d = radio(marks);
    d.files.erase("/_main.id");
    cutEverywhere(d, [](World& x) { start(x); }, hasKeyAndSettings);
  }
}
TEST(SecondCopy, ACutWhileTheCopyIsWritten) {
  World w = radio();
  w.files["/prefs.json"] = prefs(2);
  cutEverywhere(w, [](World& x) { refresh(x); }, [](World& x) {
    EXPECT_EQ(copied(x), aKey(1));
    broken(x);
    EXPECT_EQ(start(x), SECOND_COPY_PUT_BACK);
    EXPECT_EQ(x.files["/_main.id"], aKey(1));
    EXPECT_TRUE(x.files["/prefs.json"] == prefs(1) || x.files["/prefs.json"] == prefs(2));
  });
}
static void changeKey(World& w) {   // what IdentityStore::save does with its two calls
  Copy(w).mark();
  w.write(true, (const uint8_t*)aKey(2).data(), 96);
  refresh(w);
}
TEST(SecondCopy, ACutWhileTheKeyIsChanged) {
  for (int marks : { 0, 16 }) cutEverywhere(radio(marks), changeKey, [](World& x) {
    const Str now = x.files["/_main.id"];
    EXPECT_TRUE(now == aKey(1) || now == aKey(2));
    EXPECT_EQ(x.files["/prefs.json"], prefs(1));
    EXPECT_FALSE(open(x));
    EXPECT_TRUE(refresh(x));
    EXPECT_FALSE(anywhere(x, aKey(now == aKey(1) ? 2 : 1)));
  });
}
TEST(SecondCopy, ACutInRebuild) {
  cutEverywhere(radio(), [](World& x) {
    Copy(x).mark();
    x.format();
    x.write(true, (const uint8_t*)aKey(1).data(), 96);
    x.write(false, (const uint8_t*)prefs(1).data(), prefs(1).size());
    refresh(x);
  }, hasKeyAndSettings);
}
// The pages go first: a cut in between leaves a radio that still has its key, never one that gets it back.
TEST(SecondCopy, ACutInAFactoryReset) {
  for (int marks : { 0, 3, 16 }) cutEverywhere(radio(marks), [](World& x) { Copy(x).forget(); x.format(); }, [](World& x) {
    if (x.files.count("/_main.id")) EXPECT_EQ(x.files["/_main.id"], aKey(1));
    else EXPECT_FALSE(anywhere(x, aKey(1)));
  });
  World w = radio();
  Copy(w).forget();
  w.format();
  EXPECT_EQ(start(w), SECOND_COPY_AS_TODAY);
  EXPECT_TRUE(w.files.empty());
}

TEST(SecondCopy, AnOldMarkInTheOtherPageDoesNotCount) {
  World w = radio();
  EXPECT_TRUE(Copy(w).mark());                  // open in the newer page
  w.files["/_main.id"] = aKey(2);
  w.ops = 0;
  World half = w;                               // the new key's first page is written, then the power goes
  half.cut_at = 3 + 1; half.part = 0;           // crossed out, erased, written, and cut before the second erase
  EXPECT_THROW(refresh(half), Cut);
  half.cut_at = 0;
  EXPECT_EQ(copied(half), aKey(2));
  EXPECT_FALSE(open(half));
}

// Marks that only a worn word or a cut could leave, written straight into the pages. The first mark of page p.
static uint32_t* markOf(World& w, int p) { return (uint32_t*)&w.mem[p * PG + SECOND_COPY_END]; }
static int newer(World& w) { return ((uint32_t*)&w.mem[0])[1] > ((uint32_t*)&w.mem[PG])[1] ? 0 : 1; }

TEST(SecondCopy, HalfAMarkIsNoMark) {
  for (int word : { 0, 1 }) {
    World w = radio();
    markOf(w, newer(w))[word] = SECOND_COPY_MAGIC;
    EXPECT_FALSE(open(w));
    World erased = w;
    erased.files.clear();
    EXPECT_EQ(start(erased), SECOND_COPY_FORGOTTEN);
    EXPECT_TRUE(Copy(w).mark()) << "the next one is used, its words are not written again";
    EXPECT_TRUE(open(w));
  }
}
TEST(SecondCopy, AnEraseCutOffDoesNotLeaveAnOldMarkInCharge) {
  World w = radio();
  uint32_t* m = markOf(w, 1 - newer(w));
  m[0] = m[1] = SECOND_COPY_MAGIC;              // open, in the page that is out of date
  w.files.clear();                              // erased on purpose
  cutEverywhere(w, [](World& x) { start(x); }, [](World& x) { EXPECT_EQ(x.files.count("/_main.id"), 0u); });
}
TEST(SecondCopy, AFollowedKeyClosesTheMark) {
  World w = radio();
  EXPECT_TRUE(Copy(w).mark());
  EXPECT_TRUE(refresh(w));
  EXPECT_FALSE(open(w));
}
// Older firmware erased the radio and made a new key: the old settings, passwords among them, stay away.
TEST(SecondCopy, OldSettingsDoNotComeBackUnderANewKey) {
  for (bool missing : { true, false }) {
    World w = radio();
    w.files["/_main.id"] = aKey(2);
    if (missing) w.files.erase("/prefs.json"); else w.files["/prefs.json"] = "{name:\"cut o";
    EXPECT_TRUE(refresh(w));
    EXPECT_EQ(start(w), SECOND_COPY_AS_TODAY);
    broken(w);
    EXPECT_EQ(start(w), SECOND_COPY_PUT_BACK);
    EXPECT_EQ(w.files.count("/prefs.json"), 0u);
  }
}
TEST(SecondCopy, ANewKeyWithTheSameSettingsHasThemInItsCopy) {
  World w = radio();
  w.files["/_main.id"] = aKey(2);
  EXPECT_TRUE(refresh(w));
  broken(w);
  EXPECT_EQ(start(w), SECOND_COPY_PUT_BACK);
  EXPECT_EQ(w.files["/prefs.json"], prefs(1));
}
// An open storage whose root takes no file until it is emptied.
TEST(SecondCopy, AStorageThatOpensAndTakesNothing) {
  World w = radio();
  w.files.erase("/_main.id");
  w.stuck = true;
  EXPECT_EQ(start(w), SECOND_COPY_PUT_BACK);
  hasKeyAndSettings(w);
  World c = radio();
  c.files.erase("/_main.id");
  c.stuck = true;
  cutEverywhere(c, [](World& x) { start(x); }, hasKeyAndSettings);
  World f = radio();
  f.files.erase("/_main.id");
  f.stuck = true;
  f.formats = false;
  EXPECT_EQ(start(f), SECOND_COPY_FROM_MEMORY);
  // the newer page's marks are used up and the other page is worn: without a mark it is not emptied
  World m = radio(16);
  m.dead = 1 - newer(m);
  m.files.erase("/_main.id");
  m.stuck = true;
  EXPECT_EQ(start(m), SECOND_COPY_FROM_MEMORY);
  EXPECT_EQ(m.formatted, 0);
  EXPECT_EQ(copied(m), aKey(1));
}
// A page that takes no mark: the other one gets a copy with a mark, or the erase that follows would look meant.
TEST(SecondCopy, APageThatTakesNoMark) {
  World w = radio();
  w.dead = newer(w);
  EXPECT_TRUE(Copy(w).mark());
  EXPECT_TRUE(open(w));
  World b = radio();
  b.dead = newer(b);
  broken(b);
  cutEverywhere(b, [](World& x) { start(x); }, [](World& x) { EXPECT_EQ(x.files["/_main.id"], aKey(1)); });
}
TEST(SecondCopy, AFactoryResetNeedsNoMemoryAndNoErase) {
  World w = radio();
  SecondCopy(w, BASE, NULL).forget();
  EXPECT_FALSE(anywhere(w, aKey(1)));
  World v = radio();
  v.no_erase = true;
  SecondCopy(v, BASE, NULL).forget();
  EXPECT_FALSE(anywhere(v, aKey(1))) << "the head is struck out";
}
TEST(SecondCopy, TheKeyFilesOrder) {
  const Str file = aKey(1);
  auto derive = [](uint8_t* pub, const uint8_t* prv) { for (int i = 0; i < 32; i++) pub[i] = prv[i] ^ 0x5A; };
  EXPECT_TRUE(secondCopyKeySound(derive, (const uint8_t*)file.data()));
  uint8_t turned[96];
  secondCopyKeyPrivateFirst(turned, (const uint8_t*)file.data());
  EXPECT_EQ(Str((char*)turned, 96), file.substr(32) + file.substr(0, 32));
  EXPECT_FALSE(secondCopyKeySound(derive, turned));
}
TEST(SecondCopy, ACopyWithoutSettingsMakesNoFile) {
  World w;
  w.files["/_main.id"] = aKey(1);
  EXPECT_TRUE(refresh(w));
  broken(w);
  EXPECT_EQ(start(w), SECOND_COPY_PUT_BACK);
  EXPECT_EQ(w.files.count("/prefs.json"), 0u);
}
TEST(SecondCopy, BlankPagesAreNotErased) {
  World w;
  Copy(w).forget();
  EXPECT_EQ(w.ops, 0);
}
TEST(SecondCopy, ALengthOutsideThePageIsNoCopy) {
  World w = radio();
  for (int p = 0; p < 2; p++) {                 // whole by its checksum, all the same
    uint32_t* h = (uint32_t*)&w.mem[p * PG];
    std::vector<uint8_t> page(w.mem.begin() + p * PG, w.mem.begin() + (p + 1) * PG), plain = page;
    w.mask(BASE + p * PG, h[3], plain.data());
    memcpy(plain.data(), page.data(), SECOND_COPY_HEAD);
    std::fill(plain.begin() + SECOND_COPY_END, plain.end(), 0xFF);
    uint32_t* q = (uint32_t*)plain.data();
    q[2] = SECOND_COPY_ROOM - SECOND_COPY_KEY + 1;
    q[3] = 0;
    q[3] = w.sum(BASE + p * PG, plain.data());
    std::vector<uint8_t> out = plain;
    w.mask(BASE + p * PG, q[3], out.data());
    memcpy(out.data(), plain.data(), SECOND_COPY_HEAD);
    std::fill(out.begin() + SECOND_COPY_END, out.end(), 0xFF);
    std::copy(out.begin(), out.end(), w.mem.begin() + p * PG);
  }
  EXPECT_EQ(copied(w), "");
}

TEST(SecondCopy, ManyMarksAndStarts) {
  World w = radio();
  for (int i = 0; i < 100; i++) {
    EXPECT_TRUE(Copy(w).mark());
    EXPECT_TRUE(open(w));
    EXPECT_TRUE(Copy(w).mark());                // already open: nothing new
    w.files.clear();
    EXPECT_EQ(start(w), SECOND_COPY_PUT_BACK);
    hasKeyAndSettings(w);
  }
  EXPECT_LE(w.wear[0] + w.wear[1], 2 + 100 / 16 + 1);
}

TEST(SecondCopy, AWornPage) {
  for (int dead : { 0, 1 }) {
    World w = radio();
    w.dead = dead;
    w.files["/_main.id"] = aKey(2);
    refresh(w);
    EXPECT_FALSE(anywhere(w, aKey(1))) << "the old key stays nowhere";
    EXPECT_EQ(copied(w), aKey(2)) << "and the new one lies in the page that works";
    broken(w);
    EXPECT_EQ(start(w), SECOND_COPY_PUT_BACK);
    EXPECT_EQ(w.files["/_main.id"], aKey(2));
  }
}

TEST(SecondCopy, PagesFullOfOldProgramCode) {
  World w;
  for (auto& b : w.mem) b = (uint8_t)w.rnd();
  w.files["/_main.id"] = aKey(1);
  EXPECT_EQ(start(w), SECOND_COPY_AS_TODAY);
  EXPECT_TRUE(refresh(w));
  EXPECT_EQ(copied(w), aKey(1));
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
