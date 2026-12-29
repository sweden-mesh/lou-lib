// A list that is written again keeps its old version until the new one is whole. The files here are made up; with the real littlefs and
// power cuts it is tried in the planning repository (nrf52-storage/contacts-sim/real-sim.cpp).
#include <gtest/gtest.h>
#include <algorithm>
#include <cstring>
#include <map>
#include <string>
#include "helpers/KeepOldFile.h"

struct Disk {
  std::map<std::string, std::string> files;
  std::string log;
  bool opens = true, seeks = true, truncates = true, renames = true, bad_close = false, bad_read = false, flips = false, no_memory = false, cut_at_rename = false;
  size_t room = 100000; int busy = 0;       // so many times there is no memory to open a file
  struct File {
    Disk* d = nullptr; std::string name, now; size_t at = 0; bool ok = false, failed = false, writing = false;
    operator bool() const { return ok; }
    bool seek(uint32_t p) { d->log += "seek "; at = p; return d->seeks; }
    bool truncate(uint32_t p) { d->log += "cut "; if (d->truncates) now.resize(p); return d->truncates; }
    size_t write(const char* s) { now.replace(at, std::string::npos, now.substr(0, 0) + s); at = now.size(); return strlen(s); }
    size_t size() const { return now.size(); }
    int read(void* to, size_t n) { n = std::min(n, now.size() - at); if (d->bad_read && at) return 0; memcpy(to, now.data() + at, n); at += n; return (int)n; }
    size_t write(const void* p, size_t n) { if (n > d->room) return 0; d->room -= n; now.replace(at, std::string::npos, std::string((const char*)p, n)); at = now.size(); return n; }
    void close() { if (writing && d->bad_close) now.clear(); if (writing && d->flips && now.size()) now.back() ^= 1; d->log += "close "; if (!failed) d->files[name] = now; ok = false; }     // the new one counts from here
  };
  File open(const char* name, uint8_t mode) {
    EXPECT_TRUE(mode == 7 || mode == 3);
    log += "open "; File f; f.writing = mode == 7;
    if (mode == 3) { f.d = this; f.name = name; f.failed = true; f.ok = !no_memory && busy-- <= 0 && files.count(name) > 0; if (f.ok) f.now = files[name]; return f; } f.d = this; f.name = name; f.ok = opens;
    if (files.count(name)) f.now = files[name];
    f.at = f.now.size();                                                    // as the core: at the end
    return f;
  }
  bool rename(const char* a, const char* b) { if (cut_at_rename) throw 1; if (!renames) return false; files[b] = files[a]; files.erase(a); return true; }
  bool exists(const char* name) { return files.count(name) > 0; }
  bool remove(const char* name) { log += "remove "; files.erase(name); return true; }
};
static bool save(Disk& d, bool fits, int fail_first = 0) {
  int n = 0;
  return keepOldWrite(d, "/l", 7, fits, [&](Disk::File& f) {
    if (n++ < fail_first) { f.failed = true; return false; }
    EXPECT_EQ(d.files.count("/l"), fits && n == 1 ? 1u : 0u) << "the old one is there while the new one is written";
    f.write("new"); return true;
  });
}
TEST(KeepOldFile, TheOldOneIsThereUntilTheNewOneIsClosed) {
  Disk d; d.files["/l"] = "a longer old one";
  EXPECT_TRUE(save(d, true)); EXPECT_EQ(d.files["/l"], "new"); EXPECT_EQ(d.log, "open seek cut close ");
}
TEST(KeepOldFile, WithoutRoomItIsWrittenAsBefore) {
  Disk d; d.files["/l"] = "old"; EXPECT_TRUE(save(d, false)); EXPECT_EQ(d.files["/l"], "new"); EXPECT_EQ(d.log, "remove open close ");
}
TEST(KeepOldFile, WhenItDidNotFitAfterAllItIsWrittenAsBefore) {
  Disk d; d.files["/l"] = "old"; EXPECT_TRUE(save(d, true, 1)); EXPECT_EQ(d.files["/l"], "new"); EXPECT_EQ(d.log, "open seek cut close remove open close ");
  Disk s; s.files["/l"] = "old"; s.seeks = false; int n = 0;
  EXPECT_TRUE(keepOldWrite(s, "/l", 7, true, [&](Disk::File& f) { n++; f.write("new"); return true; })); EXPECT_EQ(n, 1); EXPECT_EQ(s.files["/l"], "new");
  Disk t; t.files["/l"] = "old"; t.truncates = false; n = 0;
  EXPECT_TRUE(keepOldWrite(t, "/l", 7, true, [&](Disk::File& f) { n++; f.write("new"); return true; })); EXPECT_EQ(n, 1); EXPECT_EQ(t.files["/l"], "new");
}
TEST(KeepOldFile, ItSaysWhenNothingCouldBeWritten) {
  Disk d; EXPECT_FALSE(save(d, true, 2)); EXPECT_FALSE(save(d, false, 1));
  Disk e; e.opens = false; e.files["/l"] = "old"; EXPECT_FALSE(save(e, true)); EXPECT_EQ(e.log, "open remove open ");
}
static bool move(Disk& a, Disk& b) { return moveWhole(a, b, "/l", "/t", 3, 7); }
TEST(KeepOldFile, AMovedFileGetsItsNameWhenItIsWhole) {
  for (size_t n : {0u, 1u, 63u, 64u, 65u, 9000u}) {
    Disk a, b; const std::string s(n, 'x'); a.files["/l"] = s; b.files["/t"] = "left by a power cut";
    EXPECT_TRUE(move(a, b)); EXPECT_EQ(b.files["/l"], s); EXPECT_EQ(b.files.count("/t"), 0u); EXPECT_EQ(a.files.count("/l"), 0u);
  }
}
TEST(KeepOldFile, AFileThatCouldNotBeMovedStays) {
  for (int how = 0; how < 6; how++) {
    Disk a, b; a.files["/l"] = std::string(200, 'x');
    if (how == 0) b.room = 100;
    if (how == 1) b.renames = false;
    if (how == 2) b.opens = false;
    if (how == 3) b.bad_close = true;
    if (how == 4) a.bad_read = true;
    if (how == 5) b.flips = true;             // as long, and wrong in the last byte
    EXPECT_FALSE(move(a, b)) << how; EXPECT_EQ(a.files["/l"].size(), 200u) << how;
    EXPECT_EQ(b.files.count("/l"), 0u) << how; EXPECT_EQ(b.files.count("/t"), 0u) << how;
  }
  Disk a, b; EXPECT_FALSE(move(a, b)); EXPECT_EQ(b.files.size(), 0u);          // nothing to move
}
TEST(KeepOldFile, HowMuchAFileHolds) {
  Disk d; EXPECT_EQ(bytesIn(d, "/l", 3), 0); d.files["/l"] = ""; EXPECT_EQ(bytesIn(d, "/l", 3), 0); d.files["/l"] = "xy"; EXPECT_EQ(bytesIn(d, "/l", 3), 2);
  d.no_memory = true; EXPECT_EQ(bytesIn(d, "/l", 3), -1); EXPECT_EQ(bytesIn(d, "/none", 3), 0);
}
static void start(Disk& a, Disk& b) { bringOver(a, b, "/l", "/t", 3, 7); }
TEST(KeepOldFile, TheListInUseWins) {
  Disk a, b; a.files["/l"] = "sixty"; start(a, b); EXPECT_EQ(b.files["/l"], "sixty"); EXPECT_FALSE(a.exists("/l"));
  a.files["/l"] = "three"; b.log = ""; start(a, b); EXPECT_FALSE(a.exists("/l")); EXPECT_EQ(b.files["/l"], "sixty"); EXPECT_EQ(b.log, "open close ");
  b.files["/l"] = ""; start(a, b); EXPECT_EQ(b.files["/l"], "");                      // all contacts deleted: none come back
  Disk c, full; c.files["/l"] = std::string(200, 'x'); full.room = 100; start(c, full); EXPECT_FALSE(full.exists("/l")); EXPECT_TRUE(c.exists("/l"));
  full.room = 1000; start(c, full); EXPECT_EQ(full.files["/l"].size(), 200u);          // tried again at the next start
  Disk d, cut; d.files["/l"] = "sixty"; cut.files["/l"] = ""; start(d, cut); EXPECT_EQ(cut.files["/l"], "sixty"); EXPECT_FALSE(d.exists("/l"));  // the move of an older build, cut off
  Disk n, m; start(n, m); EXPECT_EQ(m.log, "");
}
TEST(KeepOldFile, WhatCannotBeReadNowDecidesNothing) {
  for (const char* in_use : {"", "seventy"}) {
    Disk a, b; a.files["/l"] = "sixty"; b.files["/l"] = in_use; b.no_memory = true; start(a, b);
    EXPECT_EQ(b.files["/l"], in_use); EXPECT_TRUE(a.exists("/l"));
    b.no_memory = false; b.busy = 1; start(a, b); EXPECT_EQ(b.files["/l"], in_use); EXPECT_TRUE(a.exists("/l"));      // only for a moment
  }
}
TEST(KeepOldFile, AWrongCopyNeverGetsTheName) {
  Disk a, b; a.files["/l"] = std::string(200, 'x'); b.flips = b.cut_at_rename = true;
  EXPECT_NO_THROW(EXPECT_FALSE(move(a, b))); EXPECT_FALSE(b.exists("/l")); EXPECT_TRUE(a.exists("/l"));
}
static bool sameFile(Disk& a, Disk& b, const char* name, uint8_t mode) { return sameFile(a, name, b, name, mode); }
TEST(KeepOldFile, SameFileLooksAtEveryByte) {
  for (size_t n : {1u, 64u, 65u, 200u}) for (size_t at = 0; at < n; at++) {
    Disk a, b; a.files["/l"] = b.files["/l"] = std::string(n, 'x'); EXPECT_TRUE(sameFile(a, b, "/l", 3));
    b.files["/l"][at] = 'y'; EXPECT_FALSE(sameFile(a, b, "/l", 3)) << n << " " << at;
  }
  Disk e, none; e.files["/l"] = ""; EXPECT_FALSE(sameFile(e, none, "/l", 3)); EXPECT_FALSE(sameFile(none, e, "/l", 3)); EXPECT_TRUE(sameFile(e, e, "/l", 3));
  Disk a, b; a.files["/l"] = "xx"; EXPECT_FALSE(sameFile(a, b, "/l", 3)); EXPECT_FALSE(sameFile(b, a, "/l", 3)); b.files["/l"] = "x"; EXPECT_FALSE(sameFile(a, b, "/l", 3)); EXPECT_FALSE(sameFile(b, a, "/l", 3));
}
TEST(KeepOldFile, RoomBesideTheOldOne) {
  EXPECT_TRUE(keepOldFits(800, 482, 128, 240 * 152));       // 304 blocks and 9 to spare
  EXPECT_TRUE(keepOldFits(313, 0, 128, 304 * 120 + 0)); EXPECT_FALSE(keepOldFits(312, 0, 128, 304 * 120));
  EXPECT_TRUE(keepOldFits(9, 0, 128, 0)); EXPECT_FALSE(keepOldFits(8, 0, 128, 0));
  EXPECT_FALSE(keepOldFits(800, 801, 128, 0));              // a storage that counts wrong
  EXPECT_FALSE(keepOldFits(800, 0, 8, 100)); EXPECT_FALSE(keepOldFits(800, 0, 0, 100));
}
int main(int argc, char** argv) { ::testing::InitGoogleTest(&argc, argv); return RUN_ALL_TESTS(); }
