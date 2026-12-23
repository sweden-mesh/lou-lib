// A Wi-Fi name's twin in the other encoding (src/helpers/WifiSsidTwin.h, L24-12).
#include <gtest/gtest.h>
#include <string.h>

#include "helpers/WifiSsidTwin.h"

static std::string twinOf(const char* ssid) {
  char out[WIFI_SSID_MAX + 1];
  memset(out, 'x', sizeof(out));
  const size_t n = wifiSsidTwin(ssid, out, sizeof(out));
  if (n == 0) return "-";
  EXPECT_EQ(n, strlen(out));
  return std::string(out, n);
}

TEST(WifiSsidTwin, Latin1BecomesUtf8) {
  EXPECT_EQ("\xC3\xA5\xC3\xA4\xC3\xB6", twinOf("\xE5\xE4\xF6"));          // åäö
  EXPECT_EQ("\xC3\x85\xC3\x84\xC3\x96", twinOf("\xC5\xC4\xD6"));          // ÅÄÖ
  EXPECT_EQ("Caf\xC3\xA9-M\xC3\xBCller", twinOf("Caf\xE9-M\xFCller"));    // é ü
  EXPECT_EQ("Liljeholmen-g\xC3\xA4st", twinOf("Liljeholmen-g\xE4st"));
}

TEST(WifiSsidTwin, Utf8BecomesLatin1) {
  EXPECT_EQ("\xE5\xE4\xF6", twinOf("\xC3\xA5\xC3\xA4\xC3\xB6"));
  EXPECT_EQ("\xC5\xC4\xD6", twinOf("\xC3\x85\xC3\x84\xC3\x96"));
  EXPECT_EQ("Caf\xE9-M\xFCller", twinOf("Caf\xC3\xA9-M\xC3\xBCller"));
}

TEST(WifiSsidTwin, TheTwinOfTheTwinIsTheName) {
  const char* names[] = { "\xE5\xE4\xF6", "N\xE4t \xC5", "\xC3\xA9t\xC3\xA9", "\xC3\xBC" };
  for (const char* name : names) EXPECT_EQ(name, twinOf(twinOf(name).c_str()));
}

TEST(WifiSsidTwin, AsciiHasNone) {
  EXPECT_EQ("-", twinOf("MyHome-5G"));
  EXPECT_EQ("-", twinOf(""));
}

TEST(WifiSsidTwin, ACharacterOutsideLatin1HasNone) {
  EXPECT_EQ("-", twinOf("Home \xF0\x9F\x8F\xA0"));               // an emoji
  EXPECT_EQ("-", twinOf("\xC5\x81\xC3\xB3""d\xC5\xBA"));         // Łódź: ó is Latin-1, Ł and ź not
}

TEST(WifiSsidTwin, InvalidUtf8IsReadAsLatin1) {
  EXPECT_EQ("\xC3\x83""a", twinOf("\xC3""a"));                   // a lead byte with no continuation
  EXPECT_EQ("\xC3\x80\xC2\xAF", twinOf("\xC0\xAF"));             // an overlong '/' is two Latin-1 bytes
}

TEST(WifiSsidTwin, ThirtyTwoBytesAfterConversion) {
  // 16 Latin-1 "å" are 32 bytes in UTF-8: the limit; 17 are 34 and have no twin.
  std::string sixteen(16, '\xE5'), seventeen(17, '\xE5');
  EXPECT_EQ(32u, twinOf(sixteen.c_str()).size());
  EXPECT_EQ("-", twinOf(seventeen.c_str()));
  std::string near = std::string(30, 'a') + "\xE5";             // 31 bytes, 32 converted
  EXPECT_EQ(32u, twinOf(near.c_str()).size());
  std::string over = std::string(31, 'a') + "\xE5";             // 32 bytes, 33 converted
  EXPECT_EQ("-", twinOf(over.c_str()));
  std::string utf8_full = std::string(30, 'a') + "\xC3\xA5";    // 32 bytes UTF-8, 31 as Latin-1
  EXPECT_EQ(31u, twinOf(utf8_full.c_str()).size());
  std::string too_long(33, 'a');
  too_long[0] = '\xE5';
  EXPECT_EQ("-", twinOf(too_long.c_str())) << "no SSID is over 32 bytes";
  std::string utf8_over = std::string(31, 'a') + "\xC3\xA5";   // 33 bytes, 32 as Latin-1
  EXPECT_EQ("-", twinOf(utf8_over.c_str())) << "nor is the name it came from";
  char wide[64];
  EXPECT_EQ(0u, wifiSsidTwin(seventeen.c_str(), wide, sizeof(wide))) << "whatever room the caller has";
  EXPECT_EQ(0u, wifiSsidTwin(over.c_str(), wide, sizeof(wide)));
}

TEST(WifiSsidTwin, DegenerateInput) {
  char out[WIFI_SSID_MAX + 1];
  EXPECT_EQ(0u, wifiSsidTwin(NULL, out, sizeof(out)));
  EXPECT_EQ(0u, wifiSsidTwin("\xE5", NULL, sizeof(out)));
  EXPECT_EQ(0u, wifiSsidTwin("\xE5", out, 0));
  EXPECT_EQ(0u, wifiSsidTwin("\xE5\xE4", out, 4)) << "4 bytes of UTF-8 and the NUL do not fit in 4";
  EXPECT_EQ(4u, wifiSsidTwin("\xE5\xE4", out, 5));
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
