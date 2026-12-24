// Host tests for src/helpers/GetConfig.h: `get config` format 1 (docs/get-config.md).
//
// The vectors below are also the shared vector file test/data/get-config-v1.json, which the
// website's client reads: the last test writes the file from these vectors and compares it with
// the one in test/data byte for byte. To write it again after a deliberate change, run the
// suite with LOU_GET_CONFIG_WRITE=1 in a base (tools/lou-tests.sh) and copy the base's
// test/data/get-config-v1.json back into lou-lib.
#include <gtest/gtest.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <vector>
#include "helpers/GetConfig.h"

static const char* kVectorPath = "test/data/get-config-v1.json";

// ---- inputs ------------------------------------------------------------------------------------

static const LouConfigRegion kLoutestRegions[] = {
  {"*", true, false, false}, {"eu", true, false, false}, {"se", true, false, true},
  {"se-jkp", true, true, false}, {"europe", true, false, false}, {"se-deny", false, false, false},
};
static const char* const kLoutestSlots[LOU_CONFIG_SLOTS] = {"analyzer-us", "analyzer-eu", "none", "none", "none", "none"};

// SE-JKP-LOUTEST as read over USB on 2026-12-22 (planning/meshcore-jkp.se/over-the-mesh-lean-read-20261223.md §3).
static LouConfig loutest() {
  LouConfig c;
  louConfigInit(c);
  c.board = "Xiao S3 WIO";
  c.name = "SE-JKP-LOUTEST";
  c.lat = 57.70432;
  c.lon = 14.1797;
  c.regions = kLoutestRegions;
  c.n_regions = 6;
  c.freq_mhz = 869.618f;
  c.bw_khz = 62.5f;
  c.sf = 8;
  c.cr = 8;
  c.tx = 22;
  c.af = 1.0f;
  c.flood_max_unscoped = 16;
  c.flood_advert_interval_h = 47;
  c.advert_interval_min = 0;
  c.beacon_min = 10;
  c.rx_gain = 1;
  c.path_hash_mode = 2;
  c.loop_detect = 1;
  c.cmd = 0;
  c.cmd_key = 0;
  c.relay = 1;
  c.iata = "JKG";
  c.slots = kLoutestSlots;
  c.owner_info = "";
  return c;
}

static const char* const kLoutestLine =
    "c1,Xiao S3 WIO,SE-JKP-LOUTEST,57.70432,14.1797,* eu se! se-jkp@ europe,869618,62.5,8,8,22,1,16,47,0,10,"
    "121001,JKG,analyzer-us analyzer-eu,0:";

// LOUTEST as a build without the Observer's MQTT: no IATA, no slots, no relay.
static LouConfig withoutObserver() {
  LouConfig c = loutest();
  c.iata = nullptr;
  c.slots = nullptr;
  c.relay = -1;
  return c;
}

static LouConfig owner40() {
  LouConfig c = loutest();
  c.owner_info = "Louie, 070-000 00 00, louie@example.org.";   // 40 bytes, commas kept
  return c;
}

static const LouConfigRegion kTreeRegions[] = {
  {"*", false, false, false},      {"eu", true, false, false},       {"europe", true, false, false},
  {"se", true, false, true},       {"se-jkp", true, false, false},   {"se-jkp-jkg", true, true, false},
  {"se-jkp-vmo", true, false, false}, {"se-jkp-gno", true, false, false}, {"se-jkp-nsj", true, false, false},
  {"se-jkp-eks", true, false, false}, {"se-jkp-vgo", true, false, false}, {"se-jkp-aneby", true, false, false},
};
static const char* const kSixSlots[LOU_CONFIG_SLOTS] = {"analyzer-us", "analyzer-eu", "meshmapper", "meshrank", "waev", "custom"};
static const char kOwner119[] =
    "Ägare: Lars Öberg, Bankeryd. Nås på 070-000 00 00 eller lars@example.org.|Solpanel 10 W, batteri 2x18650, mast 8 m.";

// Heavy but plausible: a 30-byte name, an 11-region tree (the wildcard denies floods), six
// slots, owner.info at its 119 bytes.
static LouConfig heavy() {
  LouConfig c = loutest();
  c.name = "SE-JKP-Bankeryd-Kyrkbacken-AB1";
  c.regions = kTreeRegions;
  c.n_regions = 12;
  c.slots = kSixSlots;
  c.owner_info = kOwner119;
  return c;
}

static const char* const kLongSlots[LOU_CONFIG_SLOTS] = {
  "meshcore-analyzer-eu", "dutchmeshcore-1", "dutchmeshcore-2", "atvirastinklas", "meshcore-ca-1", "meshcore-ca-2"};

// Every field at its longest: the longest board name found (21), a 31-byte name, the longest
// coordinates, heavy()'s 11-region tree, the most digits each number can take, IATA 7, the six
// longest distinct presets (only one preset name has 20 bytes, and a preset may not be in two
// slots) and owner.info 119 bytes.
static LouConfig worst() {
  LouConfig c = loutest();
  c.board = "Waveshare RP2040-LoRa";
  c.name = "SE-JKP-Bankeryd-Kyrkbacken-AB12";
  c.lat = -89.12345;
  c.lon = -179.12345;
  c.regions = kTreeRegions;
  c.n_regions = 12;
  c.freq_mhz = 2412.345f;
  c.bw_khz = 31.25f;
  c.sf = 12;
  c.tx = -128;
  c.af = 0.123457f;
  c.flood_max_unscoped = 64;
  c.flood_advert_interval_h = 168;
  c.advert_interval_min = 240;
  c.beacon_min = 1440;
  c.loop_detect = 3;
  c.cmd = 1;
  c.cmd_key = 1;
  c.relay = 2;
  c.iata = "ABCDEFG";
  c.slots = kLongSlots;
  c.owner_info = kOwner119;
  return c;
}

// What the path refuses, and what the split on ',' cannot take.
static const char* const kGapSlots[LOU_CONFIG_SLOTS] = {"none", "meshmapper", nullptr, "", "none", "none"};
static LouConfig escapes() {
  LouConfig c;
  louConfigInit(c);
  c.board = "Board, Rev 2";            // a comma: written as a space
  c.name = "Bad\x01" "byte\xff";        // a control byte and a broken sequence: '?'
  c.lat = -0.000004;                   // rounds to 0, never "-0"
  c.lon = 0;
  c.slots = kGapSlots;
  c.owner_info = "rad 1\nrad 2, tab\there";   // newline written as '|', comma kept, tab '?'
  return c;
}

// A two-byte character on the 145-byte edge of the first page.
static LouConfig utf8Edge() {
  LouConfig c = loutest();
  static std::string owner;
  owner.assign(6, 'x');   // the owner's text starts at byte 138 of the body: 'å' is bytes 144-145
  owner += "åäö";
  c.owner_info = owner.c_str();
  return c;
}

struct Vector {
  const char* name;
  const char* about;
  LouConfig cfg;
};

static std::vector<Vector> vectors() {
  LouConfig none;
  louConfigInit(none);
  return {
    {"loutest", "SE-JKP-LOUTEST as read over USB on 2026-12-22", loutest()},
    {"loutest-without-observer", "LOUTEST on a build without the Observer's MQTT: IATA, slots and relay empty",
     withoutObserver()},
    {"loutest-owner-40", "LOUTEST with a 40-byte owner.info holding commas", owner40()},
    {"heavy", "a 30-byte name, an 11-region tree, six slots, owner.info 119 bytes", heavy()},
    {"worst", "every field at its longest, an 11-region tree, owner.info 119 bytes", worst()},
    {"escapes", "a comma in the board, a control byte and a broken sequence in the name, a newline and a tab in owner.info",
     escapes()},
    {"utf8-edge", "LOUTEST with a two-byte character across the first page's 145-byte edge", utf8Edge()},
    {"nothing", "a build that has none of the fields", none},
  };
}

static std::string line(const LouConfig& c) {
  char buf[2048];
  size_t n = louConfigLine(c, buf, sizeof(buf));
  EXPECT_EQ(n, strlen(buf));
  return buf;
}

static std::vector<std::string> pages(const LouConfig& c) {
  std::vector<std::string> out;
  char buf[LOU_CONFIG_PAGE_BYTES + 1];
  int n = louConfigPage(c, 0, buf, sizeof(buf));
  for (int p = 0; p < n; p++) {
    EXPECT_EQ(n, louConfigPage(c, p, buf, sizeof(buf)));
    out.push_back(buf);
  }
  return out;
}

// ---- a reader, as the page will read it -----------------------------------------------------------

struct Parsed {
  bool ok = false;
  std::vector<std::string> f;   // fields 0-17
  std::string owner;
  bool owner_given = false;
};

static Parsed parse(const std::string& l) {
  Parsed p;
  if (l.compare(0, 3, "c1,") != 0) return p;
  size_t i = 3;
  for (int k = 0; k < 18; k++) {
    size_t j = l.find(',', i);
    if (j == std::string::npos) return p;
    p.f.push_back(l.substr(i, j - i));
    i = j + 1;
  }
  if (i < l.size()) {
    size_t colon = l.find(':', i);
    if (colon == std::string::npos) return p;
    size_t n = strtoul(l.substr(i, colon - i).c_str(), nullptr, 10);
    if (colon + 1 + n > l.size()) return p;
    p.owner = l.substr(colon + 1, n);
    p.owner_given = true;
    if (colon + 1 + n != l.size() && l[colon + 1 + n] != ',') return p;   // later formats append
  }
  p.ok = true;
  return p;
}

static std::string joined(const std::vector<std::string>& ps) {
  if (ps.size() == 1) return ps[0];
  std::string body;
  for (const std::string& p : ps) body += p.substr(LOU_CONFIG_PAGE_HEAD);
  return "c1," + body;
}

// ---- the format, rule by rule ---------------------------------------------------------------------

TEST(GetConfigFormat, LoutestIsTheNotesLine) {
  EXPECT_EQ(kLoutestLine, line(loutest()));
  EXPECT_EQ(140u, line(loutest()).size());
}

TEST(GetConfigFormat, FieldsAreInTheirFixedOrder) {
  Parsed p = parse(line(loutest()));
  ASSERT_TRUE(p.ok);
  const char* want[18] = {"Xiao S3 WIO", "SE-JKP-LOUTEST", "57.70432", "14.1797", "* eu se! se-jkp@ europe",
                          "869618", "62.5", "8", "8", "22", "1", "16", "47", "0", "10", "121001", "JKG",
                          "analyzer-us analyzer-eu"};
  for (int k = 0; k < 18; k++) EXPECT_EQ(want[k], p.f[k]) << "field " << k;
  EXPECT_TRUE(p.owner_given);
  EXPECT_EQ("", p.owner);
}

TEST(GetConfigFormat, WhatTheBuildLacksIsEmpty) {
  LouConfig c;
  louConfigInit(c);
  EXPECT_EQ("c1,,,,,,,,,,,,,,,,------,,,", line(c));
  EXPECT_EQ("c1,Xiao S3 WIO,SE-JKP-LOUTEST,57.70432,14.1797,* eu se! se-jkp@ europe,869618,62.5,8,8,22,1,16,47,0,10,"
            "12100-,,,0:", line(withoutObserver()));
}

TEST(GetConfigFormat, PositionHasFiveDecimalsAndNoTrailingZeros) {
  LouConfig c;
  louConfigInit(c);
  c.lat = 0;
  c.lon = 14.1797;
  EXPECT_NE(std::string::npos, line(c).find(",0,14.1797,"));
  c.lat = 57.704324;     // rounded, not cut
  c.lon = -12.345675;
  EXPECT_NE(std::string::npos, line(c).find(",57.70432,-12.34568,"));
  c.lat = -0.000004;     // never "-0"
  c.lon = 18.5;
  EXPECT_NE(std::string::npos, line(c).find(",0,18.5,"));
}

TEST(GetConfigFormat, RegionsAreTheOnesThatFloodPlusHomeAndDefault) {
  const LouConfigRegion r[] = {
    {"*", false, false, false}, {"eu", true, false, false}, {"se", false, false, true},
    {"se-jkp", false, true, false}, {"x", false, false, false}, {"both", true, true, true},
  };
  LouConfig c;
  louConfigInit(c);
  c.regions = r;
  c.n_regions = 6;
  EXPECT_EQ("c1,,,,,eu se!. se-jkp@. both@!,,,,,,,,,,,------,,,", line(c));
  c.n_regions = 0;
  EXPECT_EQ("c1,,,,,,,,,,,,,,,,------,,,", line(c));
}

TEST(GetConfigFormat, RadioIsKilohertzThreeDecimalBandwidthAndTheShortestAirtimeFactor) {
  LouConfig c;
  louConfigInit(c);
  c.freq_mhz = 869.618f;   // 869.617981 as a float
  c.bw_khz = 7.8f;
  c.af = 0.3f;
  EXPECT_EQ("c1,,,,,,869618,7.8,,,,0.3,,,,,------,,,", line(c));
  c.freq_mhz = 433.0f;
  c.bw_khz = 31.25f;
  c.af = 1.0f;
  EXPECT_EQ("c1,,,,,,433000,31.25,,,,1,,,,,------,,,", line(c));
  c.bw_khz = 125.0f;
  c.af = 2.5f;
  EXPECT_EQ("c1,,,,,,433000,125,,,,2.5,,,,,------,,,", line(c));
  c.af = 0.123457f;   // as many decimals as the float needs, and no more
  EXPECT_EQ(0.123457f, strtof("0.123457", nullptr));
  EXPECT_NE(std::string::npos, line(c).find(",0.123457,"));
  c.af = 1.0f / 3;   // 0.333333 would read back as another float
  EXPECT_NE(std::string::npos, line(c).find(",0.33333334,"));
}

TEST(GetConfigFormat, IntegersAreDecimalAndSigned) {
  LouConfig c;
  louConfigInit(c);
  c.sf = 12;
  c.cr = 5;
  c.tx = -128;
  c.flood_max_unscoped = 0;
  c.flood_advert_interval_h = 168;
  c.advert_interval_min = 240;
  c.beacon_min = 1440;
  EXPECT_EQ("c1,,,,,,,,12,5,-128,,0,168,240,1440,------,,,", line(c));
}

TEST(GetConfigFormat, FlagsAreOneCharacterEachInTheirOrder) {
  LouConfig c;
  louConfigInit(c);
  c.rx_gain = 0;
  c.path_hash_mode = 1;
  c.loop_detect = 3;
  c.cmd = 1;
  c.cmd_key = 0;
  c.relay = 2;
  EXPECT_NE(std::string::npos, line(c).find(",013102,"));
  c.loop_detect = -1;
  c.relay = 10;   // out of range: never more than one character
  EXPECT_NE(std::string::npos, line(c).find(",01-10-,"));
}

TEST(GetConfigFormat, SlotsDropNoneAndTrailingEmpties) {
  LouConfig c;
  louConfigInit(c);
  c.slots = kGapSlots;
  EXPECT_EQ("c1,,,,,,,,,,,,,,,,------,, meshmapper,", line(c));
  const char* const all_none[LOU_CONFIG_SLOTS] = {"none", "none", "none", "none", "none", "none"};
  c.slots = all_none;
  EXPECT_EQ("c1,,,,,,,,,,,,,,,,------,,,", line(c));
  c.slots = kLongSlots;
  EXPECT_NE(std::string::npos,
            line(c).find(",meshcore-analyzer-eu dutchmeshcore-1 dutchmeshcore-2 atvirastinklas meshcore-ca-1 meshcore-ca-2,"));
}

TEST(GetConfigFormat, OwnerCarriesItsByteLengthAndANewlineAsBar) {
  LouConfig c;
  louConfigInit(c);
  c.owner_info = "Lars, 070|rad\n2 åäö";
  EXPECT_EQ("c1,,,,,,,,,,,,,,,,------,,,22:Lars, 070|rad|2 åäö", line(c));
  Parsed p = parse(line(c));
  ASSERT_TRUE(p.ok);
  EXPECT_EQ("Lars, 070|rad|2 åäö", p.owner);
  c.owner_info = "";
  EXPECT_EQ("c1,,,,,,,,,,,,,,,,------,,,0:", line(c));
}

TEST(GetConfigFormat, CommasOutsideTheOwnerBecomeSpaces) {
  LouConfig c;
  louConfigInit(c);
  c.board = "Board, Rev 2";
  c.name = "a,b";
  EXPECT_EQ("c1,Board  Rev 2,a b,,,,,,,,,,,,,,------,,,", line(c));
}

TEST(GetConfigFormat, WhatACompanionRefusesBecomesAQuestionMark) {
  LouConfig c;
  louConfigInit(c);
  c.name = "a\x01" "b\xff" "c\xc3" "d\xe0\x80\x80" "e\x7f" "fé";
  EXPECT_EQ("c1,,a?b?c?d???e?fé,,,,,,,,,,,,,,------,,,", line(c));
  c.name = nullptr;
  c.owner_info = "x\ty\rz";
  EXPECT_EQ("c1,,,,,,,,,,,,,,,,------,,,5:x?y?z", line(c));
}

TEST(GetConfigCrc8, IsCrc8Smbus) {
  EXPECT_EQ(0xF4, louConfigCrc8((const uint8_t*)"123456789", 9));
  EXPECT_EQ(0x00, louConfigCrc8(nullptr, 0));
  uint8_t half = louConfigCrc8((const uint8_t*)"1234", 4);
  EXPECT_EQ(0xF4, louConfigCrc8((const uint8_t*)"56789", 5, half));
}

// ---- pages ---------------------------------------------------------------------------------------

TEST(GetConfigPages, OnePageIsTheBareLine) {
  std::vector<std::string> ps = pages(loutest());
  ASSERT_EQ(1u, ps.size());
  EXPECT_EQ(kLoutestLine, ps[0]);
}

TEST(GetConfigPages, A152ByteLineIsOnePageAnd153AreTwo) {
  LouConfig c = loutest();
  std::string owner(11, 'o');   // 140 - "0:" + "11:" + 11 = 152
  c.owner_info = owner.c_str();
  EXPECT_EQ(152u, line(c).size());
  EXPECT_EQ(1u, pages(c).size());
  owner += 'o';
  c.owner_info = owner.c_str();
  EXPECT_EQ(153u, line(c).size());
  EXPECT_EQ(2u, pages(c).size());
}

TEST(GetConfigPages, PagedAnswersCarryPageCountAndCrcOfTheJoinedText) {
  LouConfig c = owner40();
  std::string l = line(c);
  EXPECT_EQ(181u, l.size());   // the note says 180: it left out the length's second digit
  std::vector<std::string> ps = pages(c);
  ASSERT_EQ(2u, ps.size());
  std::string body = l.substr(3);
  char crc[3];
  snprintf(crc, sizeof(crc), "%02x", louConfigCrc8((const uint8_t*)body.data(), body.size()));
  EXPECT_EQ(std::string("c102") + crc + ",", ps[0].substr(0, 7));
  EXPECT_EQ(std::string("c112") + crc + ",", ps[1].substr(0, 7));
  EXPECT_EQ(LOU_CONFIG_PAGE_BYTES, ps[0].size());
  EXPECT_EQ(l, joined(ps));
}

// Whole characters only, as a v1.19 companion demands of a message (mesh::isValidUtf8TextAndPadding).
static bool validUtf8(const std::string& s) {
  for (size_t i = 0; i < s.size();) {
    unsigned char c = s[i];
    size_t n = c < 0x80 ? 1 : (c >= 0xC2 && c <= 0xDF) ? 2 : (c >= 0xE0 && c <= 0xEF) ? 3 : (c >= 0xF0 && c <= 0xF4) ? 4 : 0;
    if (n == 0 || i + n > s.size()) return false;
    for (size_t k = 1; k < n; k++) if (((unsigned char)s[i + k] & 0xC0) != 0x80) return false;
    i += n;
  }
  return true;
}

TEST(GetConfigPages, PagesNeverSplitACharacter) {
  for (const Vector& v : vectors()) {
    for (const std::string& p : pages(v.cfg)) {
      EXPECT_LE(p.size(), (size_t)LOU_CONFIG_PAGE_BYTES) << v.name;
      EXPECT_TRUE(validUtf8(p)) << v.name << ": a page cuts a character";
    }
  }
  std::vector<std::string> ps = pages(utf8Edge());
  ASSERT_EQ(2u, ps.size());
  EXPECT_EQ(LOU_CONFIG_PAGE_BYTES - 1, ps[0].size());   // the 'å' did not fit, so it starts page 1
  EXPECT_EQ("åäö", ps[1].substr(LOU_CONFIG_PAGE_HEAD));
}

TEST(GetConfigPages, LoutestHeavyAndWorstTakeOneThreeAndFourPages) {
  EXPECT_EQ(1u, pages(loutest()).size());
  EXPECT_EQ(3u, pages(heavy()).size());
  EXPECT_EQ(4u, pages(worst()).size());
  for (const Vector& v : vectors()) EXPECT_EQ(line(v.cfg), joined(pages(v.cfg))) << v.name;
}

TEST(GetConfigPages, APageOutsideTheAnswerIsEmptyAndASmallBufferIsRefused) {
  char buf[LOU_CONFIG_PAGE_BYTES + 1];
  EXPECT_EQ(1, louConfigPage(loutest(), 1, buf, sizeof(buf)));
  EXPECT_STREQ("", buf);
  EXPECT_EQ(4, louConfigPage(worst(), 4, buf, sizeof(buf)));
  EXPECT_STREQ("", buf);
  EXPECT_EQ(4, louConfigPage(worst(), -1, buf, sizeof(buf)));
  EXPECT_STREQ("", buf);
  EXPECT_EQ(0, louConfigPage(loutest(), 0, buf, LOU_CONFIG_PAGE_BYTES));
  EXPECT_STREQ("", buf);
}

TEST(GetConfigPages, AnAnswerBeyondThirtySixPagesIsRefused) {
  std::vector<LouConfigRegion> r(40, LouConfigRegion{"se-jkp-a-very-long-region-name", true, false, false});
  static const char* const slots[LOU_CONFIG_SLOTS] = {"a", "b", "c", "d", "e", "f"};
  LouConfig c = worst();
  c.regions = r.data();
  c.n_regions = 40;
  c.slots = slots;
  char buf[LOU_CONFIG_PAGE_BYTES + 1];
  int n = louConfigPage(c, 0, buf, sizeof(buf));   // 40 x 31 bytes of regions
  EXPECT_GT(n, 8);
  EXPECT_LE(n, LOU_CONFIG_MAX_PAGES);
  std::vector<LouConfigRegion> many(200, LouConfigRegion{"se-jkp-a-very-long-region-name", true, false, false});
  c.regions = many.data();
  c.n_regions = 200;
  EXPECT_EQ(0, louConfigPage(c, 0, buf, sizeof(buf)));
  EXPECT_STREQ("", buf);
}

// ---- the command, as the bases' CLI calls it (L24-72) ------------------------------------------

TEST(GetConfigCommand, TheBareCommandIsPageZeroAndOneDigitNamesAPage) {
  EXPECT_EQ(0, louConfigCommand("get config"));
  EXPECT_EQ(0, louConfigCommand("get config 0"));
  EXPECT_EQ(1, louConfigCommand("get config 1"));
  EXPECT_EQ(9, louConfigCommand("get config 9"));
  EXPECT_EQ(10, louConfigCommand("get config a"));
  EXPECT_EQ(35, louConfigCommand("get config z"));
}

TEST(GetConfigCommand, OnlyConfigExactlyIsOurs) {
  for (const char* c : {"get configx", "get config.x", "get confi", "get conf", "get", "get ", "",
                        "set config", "get Config", "get  config", " get config", "config"}) {
    EXPECT_EQ(LOU_CONFIG_CMD_NONE, louConfigCommand(c)) << c;
  }
  EXPECT_EQ(LOU_CONFIG_CMD_NONE, louConfigCommand(nullptr));
}

TEST(GetConfigCommand, AnythingElseAfterTheSpaceIsABadPage) {
  for (const char* c : {"get config ", "get config 10", "get config A", "get config -1", "get config  1",
                        "get config 1 ", "get config ?", "get config 01"}) {
    EXPECT_EQ(LOU_CONFIG_CMD_BAD, louConfigCommand(c)) << c;
  }
}

TEST(GetConfigCommand, TheAnswerIsThePageOrOneErrorLine) {
  char buf[LOU_CONFIG_PAGE_BYTES + 1];
  louConfigAnswer(loutest(), 0, buf, sizeof(buf));
  EXPECT_STREQ(kLoutestLine, buf);
  louConfigAnswer(loutest(), 1, buf, sizeof(buf));
  EXPECT_STREQ("Err - no page 1, pages 0-0", buf);
  louConfigAnswer(worst(), 3, buf, sizeof(buf));
  EXPECT_EQ(pages(worst())[3], std::string(buf));
  louConfigAnswer(worst(), 4, buf, sizeof(buf));
  EXPECT_STREQ("Err - no page 4, pages 0-3", buf);
  louConfigAnswer(worst(), 35, buf, sizeof(buf));
  EXPECT_STREQ("Err - no page z, pages 0-3", buf);
  louConfigAnswer(loutest(), LOU_CONFIG_CMD_BAD, buf, sizeof(buf));
  EXPECT_STREQ("Err - use: get config [page 0-9, a-z]", buf);
  std::vector<LouConfigRegion> many(200, LouConfigRegion{"se-jkp-a-very-long-region-name", true, false, false});
  LouConfig c = worst();
  c.regions = many.data();
  c.n_regions = 200;
  louConfigAnswer(c, 0, buf, sizeof(buf));
  EXPECT_STREQ("Err - config too long", buf);
  char small[LOU_CONFIG_PAGE_BYTES] = "x";
  louConfigAnswer(loutest(), 0, small, sizeof(small));
  EXPECT_STREQ("", small);
}

// ---- the line reads back as the values it was made from (the shortest unique representation) ----

TEST(GetConfigRoundTrip, CleanVectorsReadBackExactly) {
  for (const char* n : {"loutest", "loutest-owner-40", "heavy", "worst"}) {
    for (const Vector& v : vectors()) {
      if (strcmp(v.name, n) != 0) continue;
      const LouConfig& c = v.cfg;
      Parsed p = parse(line(c));
      ASSERT_TRUE(p.ok) << n;
      EXPECT_EQ(c.board, p.f[0]) << n;
      EXPECT_EQ(c.name, p.f[1]) << n;
      EXPECT_NEAR(c.lat, strtod(p.f[2].c_str(), nullptr), 0.000005) << n;
      EXPECT_NEAR(c.lon, strtod(p.f[3].c_str(), nullptr), 0.000005) << n;
      EXPECT_EQ(lroundf(c.freq_mhz * 1000.0f), strtol(p.f[5].c_str(), nullptr, 10)) << n;
      EXPECT_EQ(c.bw_khz, strtof(p.f[6].c_str(), nullptr)) << n;
      EXPECT_EQ(c.sf, atoi(p.f[7].c_str())) << n;
      EXPECT_EQ(c.cr, atoi(p.f[8].c_str())) << n;
      EXPECT_EQ(c.tx, atoi(p.f[9].c_str())) << n;
      EXPECT_EQ(c.af, strtof(p.f[10].c_str(), nullptr)) << n;
      EXPECT_EQ(c.beacon_min, atoi(p.f[14].c_str())) << n;
      EXPECT_EQ(c.iata, p.f[16]) << n;
      EXPECT_EQ(c.owner_info, p.owner) << n;
    }
  }
}

// ---- the shared vector file ----------------------------------------------------------------------

static std::string jstr(const std::string& s) {
  std::string o = "\"";
  for (unsigned char ch : s) {
    if (ch == '"' || ch == '\\') {
      o += '\\';
      o += (char)ch;
    } else if (ch < 0x20) {
      char b[8];
      snprintf(b, sizeof(b), "\\u%04x", ch);
      o += b;
    } else {
      o += (char)ch;
    }
  }
  return o + "\"";
}

static std::string jnum(const std::string& s) { return s.empty() ? "null" : s; }
static std::string jflag(char ch) { return ch == '-' ? "null" : std::string(1, ch); }

static std::vector<std::string> words(const std::string& s) {
  std::vector<std::string> w;
  size_t i = 0;
  while (i <= s.size() && !s.empty()) {
    size_t j = s.find(' ', i);
    if (j == std::string::npos) j = s.size();
    w.push_back(s.substr(i, j - i));
    i = j + 1;
  }
  return w;
}

// The fields as the page should read them from the line.
static std::string jfields(const Parsed& p) {
  const char* num_names[] = {"freq_khz", "bw", "sf", "cr", "tx", "af", "flood_max_unscoped", "flood_advert_interval",
                             "advert_interval", "beacon"};
  std::string o = "{\"board\": " + jstr(p.f[0]) + ", \"name\": " + jstr(p.f[1]) + ", \"lat\": " + jnum(p.f[2]) +
                  ", \"lon\": " + jnum(p.f[3]) + ",\n        \"regions\": [";
  std::vector<std::string> rs = words(p.f[4]);
  for (size_t i = 0; i < rs.size(); i++) {
    std::string r = rs[i];
    bool home = false, dflt = false, floods = true;
    while (!r.empty() && strchr("@!.", r.back())) {
      if (r.back() == '@') home = true;
      if (r.back() == '!') dflt = true;
      if (r.back() == '.') floods = false;
      r.pop_back();
    }
    o += std::string(i ? ", " : "") + "{\"name\": " + jstr(r) + ", \"home\": " + (home ? "true" : "false") +
         ", \"default\": " + (dflt ? "true" : "false") + ", \"floods\": " + (floods ? "true" : "false") + "}";
  }
  o += "],\n        ";
  for (int k = 0; k < 10; k++) o += std::string(k ? ", \"" : "\"") + num_names[k] + "\": " + jnum(p.f[5 + k]);
  const char* flag_names[] = {"rx_gain", "path_hash_mode", "loop_detect", "cmd", "cmd_key", "relay"};
  o += ",\n        ";
  for (int k = 0; k < 6; k++) o += std::string(k ? ", \"" : "\"") + flag_names[k] + "\": " + jflag(p.f[15][k]);
  o += ",\n        \"iata\": " + jstr(p.f[16]) + ", \"slots\": [";
  std::vector<std::string> ss = words(p.f[17]);
  for (size_t i = 0; i < ss.size(); i++) o += std::string(i ? ", " : "") + jstr(ss[i]);
  o += "], \"owner_info\": " + (p.owner_given ? jstr(p.owner) : std::string("null")) + "}";
  return o;
}

static std::string vectorFile() {
  std::string o =
      "{\n"
      "  \"about\": \"get config, format 1: lou-lib docs/get-config.md. Written by lou-lib test/test_get_config; "
      "do not edit by hand.\",\n"
      "  \"format\": 1,\n"
      "  \"page_bytes\": 152,\n"
      "  \"page_head_bytes\": 7,\n"
      "  \"crc8\": {\"poly\": 7, \"init\": 0, \"over\": \"the joined text of the pages after their heads\"},\n"
      "  \"vectors\": [\n";
  std::vector<Vector> vs = vectors();
  for (size_t i = 0; i < vs.size(); i++) {
    std::string l = line(vs[i].cfg);
    std::vector<std::string> ps = pages(vs[i].cfg);
    Parsed p = parse(l);
    EXPECT_TRUE(p.ok) << vs[i].name;
    if (!p.ok) continue;
    o += "    {\"name\": " + jstr(vs[i].name) + ", \"about\": " + jstr(vs[i].about) + ",\n";
    o += "      \"bytes\": " + std::to_string(l.size()) + ", \"line\": " + jstr(l) + ",\n";
    o += "      \"pages\": [";
    for (size_t k = 0; k < ps.size(); k++) o += std::string(k ? ",\n                " : "") + jstr(ps[k]);
    o += "],\n      \"fields\": " + jfields(p) + "}" + (i + 1 < vs.size() ? "," : "") + "\n";
  }
  return o + "  ]\n}\n";
}

TEST(GetConfigVectors, TheSharedFileIsTheseVectors) {
  std::string want = vectorFile();
  if (getenv("LOU_GET_CONFIG_WRITE")) {
    FILE* f = fopen(kVectorPath, "w");
    ASSERT_NE(nullptr, f);
    fwrite(want.data(), 1, want.size(), f);
    fclose(f);
  }
  std::string have;
  FILE* f = fopen(kVectorPath, "r");
  ASSERT_NE(nullptr, f) << "run from the repository root";
  char buf[512];
  size_t n;
  while ((n = fread(buf, 1, sizeof(buf), f)) > 0) have.append(buf, n);
  fclose(f);
  EXPECT_EQ(want, have);
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
