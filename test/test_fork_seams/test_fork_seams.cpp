// Where the fork's features meet: the switches and the token that names a combination.
#include <gtest/gtest.h>
#include <string.h>
#include <string>

#include <ForkFeatures.h>
#include "helpers/ForkText.h"

TEST(ForkFeatureToken, EveryCombinationHasItsName) {
  EXPECT_STREQ(forkFeatureToken(false, false, false), "base");
  EXPECT_STREQ(forkFeatureToken(false, false, true), "rc");
  EXPECT_STREQ(forkFeatureToken(false, true, false), "ar");
  EXPECT_STREQ(forkFeatureToken(false, true, true), "arrc");
  EXPECT_STREQ(forkFeatureToken(true, false, false), "as");
  EXPECT_STREQ(forkFeatureToken(true, false, true), "asrc");
  EXPECT_STREQ(forkFeatureToken(true, true, false), "asar");
  EXPECT_STREQ(forkFeatureToken(true, true, true), "asarrc");
}

// The codes always run as, ar, rc: a token is read two letters at a time, and a
// second spelling of one combination would be a second image name for it.
TEST(ForkFeatureToken, CodesInFixedOrderAndNeverADash) {
  static const char* const order[] = { "as", "ar", "rc" };
  for (int bits = 0; bits < 8; bits++) {
    const bool on[3] = { (bits & 4) != 0, (bits & 2) != 0, (bits & 1) != 0 };
    std::string want;
    for (int i = 0; i < 3; i++) if (on[i]) want += order[i];
    if (want.empty()) want = "base";   // an image with none has a name too, or its version names nothing
    const char* got = forkFeatureToken(on[0], on[1], on[2]);
    EXPECT_EQ(want, got) << bits;
    EXPECT_EQ(nullptr, strchr(got, '-')) << got;
  }
}

TEST(ForkFeatureToken, ThisBuildNamesItsOwnSwitches) {
  std::string want;
#ifdef WITH_AUTO_REPLY
  want += "ar";
#endif
#ifdef WITH_MQTT_COMMAND
  want += "rc";
#endif
  if (want.empty()) want = "base";
  EXPECT_EQ(want, FORK_FEATURE_TOKEN);
}

// ---- reading an on/off argument --------------------------------------------

TEST(ParseOnOff, AcceptsBothValuesInAnyCase) {
  bool v = false;
  EXPECT_TRUE(forkParseOnOff("on", &v));
  EXPECT_TRUE(v);
  EXPECT_TRUE(forkParseOnOff("off", &v));
  EXPECT_FALSE(v);
  EXPECT_TRUE(forkParseOnOff("ON", &v));
  EXPECT_TRUE(v);
  EXPECT_TRUE(forkParseOnOff("Off", &v));
  EXPECT_FALSE(v);
}

TEST(ParseOnOff, ToleratesWhitespaceATerminalMayAdd) {
  bool v = false;
  EXPECT_TRUE(forkParseOnOff("on\r\n", &v));
  EXPECT_TRUE(v);
  EXPECT_TRUE(forkParseOnOff("  off  ", &v));
  EXPECT_FALSE(v);
}

TEST(ParseOnOff, RejectsAWordThatMerelyStartsWithTheValue) {
  bool v = true;
  EXPECT_FALSE(forkParseOnOff("onions", &v));
  EXPECT_FALSE(forkParseOnOff("offset", &v));
  EXPECT_TRUE(v);   // a rejected argument leaves the setting alone
}

TEST(ParseOnOff, RejectsEmptyAndDegenerateInput) {
  bool v = true;
  EXPECT_FALSE(forkParseOnOff("", &v));
  EXPECT_FALSE(forkParseOnOff("   ", &v));
  EXPECT_FALSE(forkParseOnOff("o", &v));
  EXPECT_FALSE(forkParseOnOff(NULL, &v));
  EXPECT_FALSE(forkParseOnOff("on", NULL));
  EXPECT_TRUE(v);
}

// ---- the fixed-length codes auto-reply reads ---------------------------------------

TEST(FixedLength, ARegionCodeIsThreeAlphanumerics) {
  EXPECT_TRUE(forkAlnumOfLength("JKG", 3));
  EXPECT_TRUE(forkAlnumOfLength("se1", 3));
  EXPECT_FALSE(forkAlnumOfLength("JK", 3));
  EXPECT_FALSE(forkAlnumOfLength("JKGX", 3));
  EXPECT_FALSE(forkAlnumOfLength("J-G", 3));
  EXPECT_FALSE(forkAlnumOfLength("", 3));
  EXPECT_FALSE(forkAlnumOfLength(NULL, 3));
}

TEST(FixedLength, AKeyIsSixtyFourHexDigits) {
  const std::string key(64, 'a');
  EXPECT_TRUE(forkHexOfLength(key.c_str(), 64));
  EXPECT_TRUE(forkHexOfLength(std::string(64, 'F').c_str(), 64));
  EXPECT_FALSE(forkHexOfLength(std::string(63, 'a').c_str(), 64));
  EXPECT_FALSE(forkHexOfLength(std::string(65, 'a').c_str(), 64));
  EXPECT_FALSE(forkHexOfLength((std::string(63, 'a') + "g").c_str(), 64));
  EXPECT_FALSE(forkHexOfLength(NULL, 64));
}

TEST(ForkFeatureToken, TheVersionNamesTheFeatures) {
  char f[8];
  EXPECT_TRUE(forkFeaturesOfVersion("esp32s3-v1.17.1-lou-14-arrc-1a2b3c4d", f, sizeof(f)));
  EXPECT_STREQ("arrc", f);
  EXPECT_TRUE(forkFeaturesOfVersion("esp32s3-v1.17.1-lou-14-ar-1a2b3c4d", f, sizeof(f)));
  EXPECT_STREQ("ar", f);
  // As an Observer image embeds it: build.sh puts the base's own tag before the hash.
  EXPECT_TRUE(forkFeaturesOfVersion("esp32s3-v1.17.1-lou-14-rc-observer-1a2b3c4d", f, sizeof(f)));
  EXPECT_STREQ("rc", f);
  EXPECT_TRUE(forkFeaturesOfVersion("nrf52-v1.17.1-lou-15-asarrc-1a2b3c4d", f, sizeof(f)));
  EXPECT_STREQ("asarrc", f);
  EXPECT_TRUE(forkFeaturesOfVersion("esp32s3-v1.19.0-lou-25-base-observer-1a2b3c4d", f, sizeof(f)));
  EXPECT_STREQ("base", f);
  for (const char* rc : {"esp32s3-v1.19.0-lou-25rc-base-1a2b3c4d", "esp32s3-v1.19.0-lou-25rc12-base-observer-1a2b3c4d"}) {
    EXPECT_TRUE(forkFeaturesOfVersion(rc, f, sizeof(f))) << rc;   // a candidate names them too
    EXPECT_STREQ("base", f);
  }
  EXPECT_FALSE(forkFeaturesOfVersion("esp32s3-v1.19.0-lou-25r1-base-1a2b3c4d", f, sizeof(f)));
  EXPECT_FALSE(forkFeaturesOfVersion("esp32s3-v1.19.0-lou-25rc1base-1a2b3c4d", f, sizeof(f)));
  EXPECT_FALSE(forkFeaturesOfVersion("esp32s3-v1.17.1-ar-13-16a05810", f, sizeof(f)));
  EXPECT_STREQ("", f);
  EXPECT_FALSE(forkFeaturesOfVersion("esp32s3-v1.17.1-lou-14-rcar-1a2b3c4d", f, sizeof(f)));  // wrong order
  EXPECT_FALSE(forkFeaturesOfVersion("esp32s3-v1.17.1-lou-14-1a2b3c4d", f, sizeof(f)));       // no features
  EXPECT_FALSE(forkFeaturesOfVersion("esp32s3-v1.17.1-lou-14-arrc", f, sizeof(f)));           // no hash
  EXPECT_FALSE(forkFeaturesOfVersion("esp32s3-v1.17.1-lou-14-arrc-x", f, 4));                 // no room
  EXPECT_FALSE(forkFeaturesOfVersion(NULL, f, sizeof(f)));
}

// The serial console's line, as forkConsoleKey builds it from what a terminal sends.
static std::string typed(const std::string& bytes, std::string* echo = NULL) {
  char line[160] = {0};
  size_t len = 0;
  unsigned char esc = 0;
  for (char c : bytes) {
    ForkConsoleKey k = forkConsoleKey(line, &len, &esc, c);
    if (echo != NULL) *echo += k == FORK_KEY_KEEP ? std::string(1, c) : k == FORK_KEY_ERASE ? "<" : "";
  }
  return std::string(line, len);
}

TEST(ForkConsole, ACorrectedLineIsTheLineThePersonSees) {
  // Bench, LOUTEST 2026-11-16: `set cmd.x` corrected to ` on` read as
  // `unknown config: cmd on`, the erased bytes still in it.
  EXPECT_EQ("set cmd on\r", typed("set cmd.x\b\b on\r"));
  EXPECT_EQ("get cmd.slot\r", typed("get cmd.slox\x7ft\r"));
  std::string echo;
  typed("ab\x7f" "c", &echo);
  EXPECT_EQ("ab<c", echo);                                   // the erase is echoed as one
  EXPECT_EQ("", typed("\b\x7f"));                            // nothing to erase is nothing
}

TEST(ForkConsole, AnArrowKeyLeavesNothingInTheLine) {
  EXPECT_EQ("get cmd.slot\r", typed("\x1b[Aget cmd.slot\r"));
  EXPECT_EQ("time\r", typed("ti\x1b[D\x1b[Cme\r"));
  EXPECT_EQ("ver\r", typed("\x1bOAver\r"));                  // SS3, as some terminals send
  EXPECT_EQ("ver\r", typed("\x1b[1;5Cver\r"));               // a sequence with parameters
  EXPECT_EQ("ver\r", typed("\x1b[@ver\r"));                  // '@' is a final byte too
}

TEST(ForkConsole, OtherControlBytesAreDroppedAndUtf8IsKept) {
  EXPECT_EQ("set name SE-JKP-V\xc3\xa4ster\r", typed("\nset name SE-JKP-V\xc3\xa4ster\r"));
  EXPECT_EQ("ver\r", typed("v\te\x01r\r"));
  EXPECT_EQ("set name V\r", typed("set name V\xc3\xa4\b\r"));  // erases the whole character
}

// ---- what only a local caller starts (OTM-6c) -----------------------------------

TEST(OpensBoardToRange, ManualOtaInEveryForm) {
  EXPECT_TRUE(forkOpensBoardToRange("start ota", true, false));
  EXPECT_TRUE(forkOpensBoardToRange("start ota ap", true, false));
  EXPECT_TRUE(forkOpensBoardToRange("start ota", false, false));
  EXPECT_TRUE(forkOpensBoardToRange("start otax", true, false));   // core's CLI matches the prefix
}

// nRF52: `start ota` is BLE DFU, which a remote admin starts as on stock MeshCore (operator
// 2026-11-17); the ESP32's hotspot and uploader stay serial-only.
TEST(OpensBoardToRange, Nrf52BleDfuIsAllowedEsp32OtaIsNot) {
  EXPECT_FALSE(forkOpensBoardToRange("start ota", true, true));
  EXPECT_FALSE(forkOpensBoardToRange("start ota", false, true));
  EXPECT_TRUE(forkOpensBoardToRange("start ota", false, false));
  EXPECT_TRUE(forkOpensBoardToRange("start ota ap", true, false));
  EXPECT_TRUE(forkOpensBoardToRange("start webconfig ap", true, true));   // never on nRF52, still refused
}

TEST(OpensBoardToRange, TheSetupAccessPointButNotTheLanPortal) {
  EXPECT_TRUE(forkOpensBoardToRange("start webconfig ap", true, false));
  EXPECT_TRUE(forkOpensBoardToRange("start webconfig ap", false, false));
  EXPECT_TRUE(forkOpensBoardToRange("start webconfig", false, false));   // no network: the setup AP
  EXPECT_FALSE(forkOpensBoardToRange("start webconfig", true, false));   // the LAN portal, password
}

TEST(OpensBoardToRange, NothingElse) {
  EXPECT_FALSE(forkOpensBoardToRange("stop ota", false, false));
  EXPECT_FALSE(forkOpensBoardToRange("stop webconfig", false, false));
  EXPECT_FALSE(forkOpensBoardToRange("ota update", false, false));
  EXPECT_FALSE(forkOpensBoardToRange("ota check", false, false));
  EXPECT_FALSE(forkOpensBoardToRange("start", false, false));
  EXPECT_FALSE(forkOpensBoardToRange("start ot", false, false));
  EXPECT_FALSE(forkOpensBoardToRange("", false, false));
  EXPECT_FALSE(forkOpensBoardToRange(NULL, false, false));
}

// The boot screen (L24-89). 'out' starts as the stock screen's text, which must stay when the
// build is no lou build.
static std::string bootText(const char* version, bool narrow, size_t cap = 32) {
  char out[64] = "stock";
  const bool ok = forkBootVersion(version, narrow, out, cap);
  EXPECT_EQ(ok, strcmp(out, "stock") != 0) << (version ? version : "NULL");
  return out;
}

TEST(BootVersion, ALouBuildNamesBothVersions) {
  EXPECT_EQ("v1.19.0 lou-24", bootText("esp32s3-v1.19.0-lou-24-arrc-observer-1a2b3c4d", false));
  EXPECT_EQ("v1.19.0 lou-24rc94", bootText("esp32s3-v1.19.0-lou-24rc94-1a2b3c4d", false));
  EXPECT_EQ("v1.19.0 lou-24rc94", bootText("v1.19.0-lou-24rc94", false));   // a companion: no chip first
  EXPECT_EQ("lou-25", bootText("c6-lou-25-1a2b3c4d", false));               // a chip is not a version,
  EXPECT_EQ("lou-25", bootText("vision-lou-25", false));                    // nor is a word on v
  EXPECT_EQ("lou-25", bootText("lou-25-1a2b3c4d", false));                  // no MeshCore version to show
}

TEST(BootVersion, ANarrowScreenGetsTheLouPartAlone) {
  EXPECT_EQ("lou-24", bootText("nrf52-v1.19.0-lou-24-1a2b3c4d", true));
  EXPECT_EQ("lou-24rc94", bootText("v1.19.0-lou-24rc94-1a2b3c4d", true));
  EXPECT_LE(bootText("v1.19.0-lou-24rc94-1a2b3c4d", true).size(), 12u);     // 72 px at 6 px a character
}

TEST(BootVersion, AStockBuildKeepsItsOwnText) {
  for (const char* v : {"v1.19.0", "v1.19.0-1a2b3c4d", "v1.19.0-observer-1a2b3c4d", "", "-", "lou", "lou-", "v1.19.0-lou",
                        "v1.19.0-lou-", "v1.19.0-lou-x", "v1.19.0-clou-24", "v1.19.0-lou24"}) {
    EXPECT_EQ("stock", bootText(v, false)) << v;
    EXPECT_EQ("stock", bootText(v, true)) << v;
  }
  EXPECT_EQ("stock", bootText(NULL, false));
  EXPECT_FALSE(forkBootVersion("v1.19.0-lou-24", false, NULL, 32));
}

TEST(BootVersion, WholeOrNotAtAll) {
  const char* v = "esp32s3-v1.19.0-lou-24rc94-1a2b3c4d";                    // 18 characters and the end
  EXPECT_EQ("v1.19.0 lou-24rc94", bootText(v, false, 19));
  EXPECT_EQ("stock", bootText(v, false, 18));
  EXPECT_EQ("lou-24rc94", bootText(v, true, 11));
  EXPECT_EQ("stock", bootText(v, true, 10));
  EXPECT_EQ("stock", bootText(v, true, 0));
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
