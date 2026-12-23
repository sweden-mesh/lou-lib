// Host tests for OtaMirror.h: the base URL `set ota.mirror` accepts, the channel first and
// the mirror only after it, the mirror's file names, the failure report, and the rule that a
// mirror never offers an older or the same build back (L24-8).
#include <gtest/gtest.h>
#include <string>
#include "helpers/OtaMirror.h"

TEST(OtaMirror, AcceptsHttpAndHttpsBases) {
  EXPECT_TRUE(otaMirrorValid("http://10.13.110.25/lou"));
  EXPECT_TRUE(otaMirrorValid("https://mirror.example/ota/"));
  EXPECT_TRUE(otaMirrorValid("http://host:8080"));
}

TEST(OtaMirror, RefusesOtherSchemesAndNoHost) {
  EXPECT_FALSE(otaMirrorValid(NULL));
  EXPECT_FALSE(otaMirrorValid(""));
  EXPECT_FALSE(otaMirrorValid("off"));
  EXPECT_FALSE(otaMirrorValid("ftp://host/x"));
  EXPECT_FALSE(otaMirrorValid("HTTP://host/x"));
  EXPECT_FALSE(otaMirrorValid("host/x"));
  EXPECT_FALSE(otaMirrorValid("http://"));
  EXPECT_FALSE(otaMirrorValid("https://"));
  EXPECT_FALSE(otaMirrorValid("http:///path"));
  EXPECT_FALSE(otaMirrorValid("http://:80/x"));
}

TEST(OtaMirror, RefusesWhatAFileNameCannotFollow) {
  EXPECT_FALSE(otaMirrorValid("http://host/a b"));
  EXPECT_FALSE(otaMirrorValid("http://host/x?y=1"));
  EXPECT_FALSE(otaMirrorValid("http://host/x#y"));
  EXPECT_FALSE(otaMirrorValid("http://host/\x7f"));
  EXPECT_FALSE(otaMirrorValid("http://host/\xc3\xa4"));
  EXPECT_FALSE(otaMirrorValid("http://host/\t"));
}

TEST(OtaMirror, LengthLimit) {
  std::string ok = "http://h/" + std::string(OTA_MIRROR_MAX - 9, 'a');
  ASSERT_EQ(ok.size(), (size_t)OTA_MIRROR_MAX);
  EXPECT_TRUE(otaMirrorValid(ok.c_str()));
  EXPECT_FALSE(otaMirrorValid((ok + "a").c_str()));
}

TEST(OtaMirror, ChannelFirstMirrorOnlyAfterIt) {
  EXPECT_EQ(OTA_FROM_CHANNEL, otaSourceFor(0, "http://m"));
  EXPECT_EQ(OTA_FROM_CHANNEL, otaSourceFor(0, NULL));
  EXPECT_EQ(OTA_FROM_CHANNEL, otaSourceFor(0, ""));
  EXPECT_EQ(OTA_FROM_MIRROR, otaSourceFor(1, "http://m"));
  EXPECT_EQ(OTA_FROM_NONE, otaSourceFor(1, ""));
  EXPECT_EQ(OTA_FROM_NONE, otaSourceFor(1, NULL));
  EXPECT_EQ(OTA_FROM_NONE, otaSourceFor(2, "http://m"));
}

TEST(OtaMirror, HttpsTellsTheClient) {
  EXPECT_TRUE(otaUrlIsHttps("https://github.com/x"));
  EXPECT_FALSE(otaUrlIsHttps("http://10.0.0.5/x"));
  EXPECT_FALSE(otaUrlIsHttps(NULL));
}

TEST(OtaMirror, ImageFileNameIsTheLastSegment) {
  EXPECT_STREQ("H-esp32s3-v1.19.0-lou-23-arrc-1a2b3c4d.bin",
               otaUrlFileName("https://github.com/o/r/releases/download/v1.19.0-lou-23/H-esp32s3-v1.19.0-lou-23-arrc-1a2b3c4d.bin"));
  EXPECT_STREQ("plain.bin", otaUrlFileName("plain.bin"));
  EXPECT_STREQ("", otaUrlFileName("http://h/dir/"));
  EXPECT_STREQ("", otaUrlFileName(NULL));
}

TEST(OtaMirror, JoinPutsOneSlashBetween) {
  char out[64];
  ASSERT_TRUE(otaMirrorJoin(out, sizeof(out), "http://h/lou", "V.json"));
  EXPECT_STREQ("http://h/lou/V.json", out);
  ASSERT_TRUE(otaMirrorJoin(out, sizeof(out), "http://h/lou/", "V.json"));
  EXPECT_STREQ("http://h/lou/V.json", out);
  ASSERT_TRUE(otaMirrorJoin(out, sizeof(out), "http://h//", "V.json"));
  EXPECT_STREQ("http://h/V.json", out);
}

TEST(OtaMirror, JoinRefusesWhatDoesNotFitOrHasNoName) {
  char out[16];
  EXPECT_FALSE(otaMirrorJoin(out, sizeof(out), "http://h/lou", "long-name.json"));
  EXPECT_STREQ("", out);
  ASSERT_TRUE(otaMirrorJoin(out, sizeof(out), "http://h", "abcdef"));   // 15 + NUL fits exactly
  EXPECT_STREQ("http://h/abcdef", out);
  EXPECT_FALSE(otaMirrorJoin(out, sizeof(out), "http://h", "abcdefg"));
  EXPECT_FALSE(otaMirrorJoin(out, sizeof(out), "http://h", ""));
  EXPECT_FALSE(otaMirrorJoin(out, sizeof(out), NULL, "x"));
  EXPECT_FALSE(otaMirrorJoin(NULL, 0, "http://h", "x"));
}

TEST(OtaMirror, HostOfAUrl) {
  char host[32];
  otaUrlHost("https://github.com/sweden-mesh/x", host, sizeof(host));
  EXPECT_STREQ("github.com", host);
  otaUrlHost("http://10.13.110.25:8080/lou/V.json", host, sizeof(host));
  EXPECT_STREQ("10.13.110.25:8080", host);
  otaUrlHost("http://h", host, sizeof(host));
  EXPECT_STREQ("h", host);
  char tiny[4];
  otaUrlHost("http://abcdef/x", tiny, sizeof(tiny));
  EXPECT_STREQ("abc", tiny);
  otaUrlHost(NULL, host, sizeof(host));
  EXPECT_STREQ("", host);
}

TEST(OtaMirror, ReportNamesBothFailures) {
  char out[160];
  otaFallbackReport(out, sizeof(out), "ERR: manifest HTTP -1 (github.com)", "ERR: manifest HTTP 404 (10.0.0.5)");
  EXPECT_STREQ("ERR: manifest HTTP -1 (github.com); mirror: manifest HTTP 404 (10.0.0.5)", out);
  char small[24];
  otaFallbackReport(small, sizeof(small), "ERR: manifest HTTP -1 (github.com)", "ERR: x");
  EXPECT_EQ(23u, strlen(small));
}

TEST(OtaMirror, ReleaseRankOrdersCandidatesBeforeTheRelease) {
  const long rc = otaReleaseRank("esp32s3-v1.19.0-lou-23rc-asarrc-1a2b3c4d");
  const long rc2 = otaReleaseRank("esp32s3-v1.19.0-lou-23rc2-asarrc-1a2b3c4d");
  const long rel = otaReleaseRank("esp32s3-v1.19.0-lou-23-asarrc-1a2b3c4d");
  const long next = otaReleaseRank("esp32s3-v1.19.0-lou-24rc1-arrc-1a2b3c4d");
  EXPECT_LT(rc, rc2);
  EXPECT_LT(rc2, rel);
  EXPECT_LT(rel, next);
  EXPECT_LT(otaReleaseRank("v1.17.1.3-ar-13-abc1234"), otaReleaseRank("esp32s3-v1.17.1-lou-14-arrc-1"));
  EXPECT_EQ(-1, otaReleaseRank("v1.17.1-observer-abc1234"));
  EXPECT_EQ(-1, otaReleaseRank(NULL));
  // a candidate numbered past the scale is still below its release
  EXPECT_LT(otaReleaseRank("v1-lou-23rc12345-x"), rel);
}

TEST(OtaMirror, MirrorTakesOnlyALaterRelease) {
  const char* own = "esp32s3-v1.19.0-lou-23rc2-asarrc-c435adc0";
  EXPECT_TRUE(otaMirrorNewer(own, "esp32s3-v1.19.0-lou-23-asarrc-1a2b3c4d"));
  EXPECT_TRUE(otaMirrorNewer(own, "esp32s3-v1.19.0-lou-23rc3-asarrc-1a2b3c4d"));
  EXPECT_TRUE(otaMirrorNewer(own, "esp32s3-v1.20.0-lou-24-asarrc-1a2b3c4d"));
  // the same build, another build of the same candidate, an earlier candidate, an older release
  EXPECT_FALSE(otaMirrorNewer(own, own));
  EXPECT_FALSE(otaMirrorNewer(own, "esp32s3-v1.19.0-lou-23rc2-asarrc-deadbeef"));
  EXPECT_FALSE(otaMirrorNewer(own, "esp32s3-v1.19.0-lou-23rc-asarrc-1a2b3c4d"));
  EXPECT_FALSE(otaMirrorNewer(own, "esp32s3-v1.19.0-lou-22-asarrc-1a2b3c4d"));
  // the release itself never takes back a candidate of its own revision
  EXPECT_FALSE(otaMirrorNewer("esp32s3-v1.19.0-lou-23-asarrc-1a2b3c4d", "esp32s3-v1.19.0-lou-23rc9-asarrc-1"));
  // nothing to compare is nothing taken
  EXPECT_FALSE(otaMirrorNewer("v1.19.0-observer-abc1234", "esp32s3-v1.19.0-lou-23-asarrc-1"));
  EXPECT_FALSE(otaMirrorNewer(own, "v1.19.0-observer-abc1234"));
}

TEST(OtaMirror, ChannelRuleWouldHaveTakenWhatTheMirrorRefuses) {
  // Why the mirror needs its own rule: within one revision the channel's verdict takes any
  // other hash, and with build numbers the unsigned one decides.
  const char* own = "esp32s3-v1.19.0-lou-23-asarrc-c435adc0";
  const char* earlier = "esp32s3-v1.19.0-lou-23rc1-asarrc-1a2b3c4d";
  EXPECT_EQ(OTA_NEWER, otaUpdateVerdict(own, earlier, -1, -1, false));
  EXPECT_FALSE(otaMirrorNewer(own, earlier));
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
