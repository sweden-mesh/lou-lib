// Host tests for OtaUpdateMode.h: when the manifest is read only in update mode, the trigger
// that starts it, its deadline and the result it leaves for the owner. main() is
// test_ota_auto.cpp's.
#include <gtest/gtest.h>
#include <fstream>
#include <sstream>
#include <string>
#include "helpers/OtaUpdateMode.h"

TEST(OtaUpdateMode, NoManifestFetchBesideTwoSessionsWithoutPsram) {
  EXPECT_TRUE(otaDryRunNeedsUpdateMode(false, 2));
  EXPECT_TRUE(otaDryRunNeedsUpdateMode(false, 3));
  EXPECT_FALSE(otaDryRunNeedsUpdateMode(false, 1));    // one session leaves room
  EXPECT_FALSE(otaDryRunNeedsUpdateMode(false, 0));
  EXPECT_FALSE(otaDryRunNeedsUpdateMode(true, 2));     // PSRAM takes the sessions' buffers
  EXPECT_FALSE(otaDryRunNeedsUpdateMode(true, 5));
}

TEST(OtaUpdateMode, TheHeapGoesIntoTheReplyWhenItFitsWhole) {
  char reply[160] = "ERR: manifest HTTP -1";
  otaHeapAppend(reply, sizeof(reply), 41200, 16372);
  EXPECT_STREQ("ERR: manifest HTTP -1, largest block 16372 B of 41200 B free", reply);

  char small[32] = "ERR: manifest HTTP -1";          // no room: the reply stays as it was
  otaHeapAppend(small, sizeof(small), 41200, 16372);
  EXPECT_STREQ("ERR: manifest HTTP -1", small);

  char exact[61] = "ERR: manifest HTTP -1";          // 60 characters and the NUL: it fits
  otaHeapAppend(exact, sizeof(exact), 41200, 16372);
  EXPECT_EQ(60u, strlen(exact));
  char tight[60] = "ERR: manifest HTTP -1";          // one short: unchanged, never cut
  otaHeapAppend(tight, sizeof(tight), 41200, 16372);
  EXPECT_STREQ("ERR: manifest HTTP -1", tight);

  otaHeapAppend(NULL, 160, 1, 1);
  otaHeapAppend(reply, 0, 1, 1);
}

TEST(OtaUpdateMode, RefusedFromAnImageStillPending) {
  EXPECT_NE(nullptr, otaUpdateModeRefusal(true));      // the reboot would roll it back
  EXPECT_EQ(0, strncmp("ERR: ", otaUpdateModeRefusal(true), 5));
  EXPECT_EQ(nullptr, otaUpdateModeRefusal(false));     // valid, or flashed by cable
}

static OtaUmTrigger garbage(uint8_t fill) {
  OtaUmTrigger t;
  memset(&t, fill, sizeof(t));
  return t;
}

TEST(OtaUpdateMode, TheTriggerIsTakenOnceAfterASoftwareRestart) {
  OtaUmTrigger t = otaUmTriggerArm(garbage(0xA7), 2);
  EXPECT_EQ(1, t.counter);                              // after a power-on the count starts at 1
  uint8_t channel = 0xFF, counter = 0;
  EXPECT_TRUE(otaUmTriggerTake(&t, true, &channel, &counter));
  EXPECT_EQ(2, channel);
  EXPECT_EQ(1, counter);
  EXPECT_FALSE(otaUmTriggerTake(&t, true, &channel, &counter));   // spent: the next boot is normal
  EXPECT_EQ(OTA_UM_TRIGGER_SPENT, t.magic);
}

TEST(OtaUpdateMode, OnlyASoftwareRestartEntersAndTheTriggerIsSpentAnyway) {
  OtaUmTrigger t = otaUmTriggerArm(garbage(0), 1);
  EXPECT_FALSE(otaUmTriggerTake(&t, false, NULL, NULL));          // panic or watchdog: normal boot
  EXPECT_FALSE(otaUmTriggerTake(&t, true, NULL, NULL));           // and it does not wait for later
}

TEST(OtaUpdateMode, APowerCutLeavesGarbageThatBootsNormally) {
  for (int fill = 0; fill < 256; fill++) {
    OtaUmTrigger t = garbage((uint8_t)fill);
    EXPECT_FALSE(otaUmTriggerTake(&t, true, NULL, NULL)) << fill;
    EXPECT_EQ(0u, t.magic);                                       // and is wiped
  }
  OtaUmTrigger t = otaUmTriggerArm(garbage(0), 1);
  t.channel ^= 1;                                                 // one bit off
  EXPECT_FALSE(otaUmTriggerTake(&t, true, NULL, NULL));
  t = otaUmTriggerArm(garbage(0), 1);
  t.counter = 0;
  t.check = otaUmTriggerCheck(t.magic, t.channel, t.counter);
  EXPECT_FALSE(otaUmTriggerTake(&t, true, NULL, NULL));
  EXPECT_FALSE(otaUmTriggerTake(NULL, true, NULL, NULL));
}

TEST(OtaUpdateMode, RequestsAreNumberedWhilePowerHolds) {
  OtaUmTrigger t = otaUmTriggerArm(garbage(0x5C), 0);
  ASSERT_TRUE(otaUmTriggerTake(&t, true, NULL, NULL));
  t = otaUmTriggerArm(t, 0);                            // the spent record still counts
  uint8_t counter = 0;
  ASSERT_TRUE(otaUmTriggerTake(&t, true, NULL, &counter));
  EXPECT_EQ(2, counter);
  t.counter = 0xFF;
  t.check = otaUmTriggerCheck(t.magic, t.channel, t.counter);
  EXPECT_EQ(1, otaUmTriggerArm(t, 0).counter);          // wraps past zero
  EXPECT_EQ(0, otaUmTriggerArm(t, OTA_UM_CHANNEL_MAX + 1).channel);   // an unknown channel: the native one
}

TEST(OtaUpdateMode, TheDeadlineEndsItAcrossTheMillisWrap) {
  EXPECT_FALSE(otaUmDeadlinePassed(1000, 1000));
  EXPECT_FALSE(otaUmDeadlinePassed(1000, 1000 + OTA_UM_DEADLINE_MS - 1));
  EXPECT_TRUE(otaUmDeadlinePassed(1000, 1000 + OTA_UM_DEADLINE_MS));
  EXPECT_FALSE(otaUmDeadlinePassed(0xFFFFFF00u, 0x100u));                       // 512 ms, wrapped
  EXPECT_TRUE(otaUmDeadlinePassed(0xFFFFFF00u, (uint32_t)(0xFFFFFF00u + OTA_UM_DEADLINE_MS)));
  EXPECT_LE(OTA_UM_DEADLINE_MS, 10UL * 60 * 1000);      // a stuck update mode is minutes, not hours
}

TEST(OtaUpdateMode, NothingToTakeIsNotAFailure) {
  EXPECT_EQ(OTA_UM_WRITTEN, otaUmOutcomeOf(true, "OK: v1 written and verified, rebooting"));
  EXPECT_EQ(OTA_UM_CURRENT, otaUmOutcomeOf(false, "OK: already up to date: v1 (abc1234)"));
  EXPECT_EQ(OTA_UM_CURRENT, otaUmOutcomeOf(false, "OK: the channel offers an older build (v0); not taken"));
  EXPECT_EQ(OTA_UM_FAILED, otaUmOutcomeOf(false, "ERR: manifest HTTP -1, largest block 16372 B of 41200 B free"));
  EXPECT_EQ(OTA_UM_FAILED, otaUmOutcomeOf(false, ""));
  EXPECT_EQ(OTA_UM_FAILED, otaUmOutcomeOf(false, NULL));
  EXPECT_STREQ("the download", otaUmStepName(OTA_UM_STEP_DOWNLOAD));
  EXPECT_STREQ("?", otaUmStepName(OTA_UM_STEP_COUNT));
}

static OtaUmResult sample(uint8_t outcome) {
  OtaUmResult r = {};
  r.outcome = outcome;
  r.step = OTA_UM_STEP_MANIFEST;
  r.counter = 3;
  r.largest_block = 16372;
  r.free_heap = 41200;
  r.elapsed_ms = 12345;
  strcpy(r.tried, "esp32s3-v1.19.0-lou-23rc2-asarrc-1a2b3c4d");
  strcpy(r.detail, "ERR: manifest HTTP -1, largest block 16372 B of 41200 B free");
  return r;
}

TEST(OtaUpdateMode, TheResultSurvivesItsRecord) {
  uint8_t buf[OTA_UM_RESULT_LEN];
  const OtaUmResult in = sample(OTA_UM_FAILED);
  otaUmResultEncode(in, buf);
  OtaUmResult out;
  ASSERT_TRUE(otaUmResultDecode(buf, sizeof(buf), &out));
  EXPECT_EQ(in.outcome, out.outcome);
  EXPECT_EQ(in.step, out.step);
  EXPECT_EQ(in.counter, out.counter);
  EXPECT_EQ(in.largest_block, out.largest_block);
  EXPECT_EQ(in.free_heap, out.free_heap);
  EXPECT_EQ(in.elapsed_ms, out.elapsed_ms);
  EXPECT_STREQ(in.tried, out.tried);
  EXPECT_STREQ(in.detail, out.detail);
}

TEST(OtaUpdateMode, ADamagedOrForeignRecordIsNoResult) {
  uint8_t buf[OTA_UM_RESULT_LEN];
  otaUmResultEncode(sample(OTA_UM_FAILED), buf);
  OtaUmResult out;
  for (size_t i = 0; i < sizeof(buf); i++) {            // every byte matters
    buf[i] ^= 0x10;
    EXPECT_FALSE(otaUmResultDecode(buf, sizeof(buf), &out)) << i;
    buf[i] ^= 0x10;
  }
  EXPECT_FALSE(otaUmResultDecode(buf, sizeof(buf) - 1, &out));    // another layout
  EXPECT_FALSE(otaUmResultDecode(NULL, sizeof(buf), &out));
  EXPECT_FALSE(otaUmResultDecode(buf, sizeof(buf), NULL));
  uint8_t zero[OTA_UM_RESULT_LEN] = {};
  EXPECT_FALSE(otaUmResultDecode(zero, sizeof(zero), &out));
  OtaUmResult bad = sample(OTA_UM_DEADLINE + 1);         // an outcome this image does not know
  otaUmResultEncode(bad, buf);
  EXPECT_FALSE(otaUmResultDecode(buf, sizeof(buf), &out));
}

TEST(OtaUpdateMode, LongTextsAreCutNotOverrun) {
  OtaUmResult in = sample(OTA_UM_FAILED);
  memset(in.tried, 'v', sizeof(in.tried));               // no terminator at all
  memset(in.detail, 'e', sizeof(in.detail));
  uint8_t buf[OTA_UM_RESULT_LEN];
  otaUmResultEncode(in, buf);
  OtaUmResult out;
  ASSERT_TRUE(otaUmResultDecode(buf, sizeof(buf), &out));
  EXPECT_EQ(OTA_UM_TRIED_LEN - 1, strlen(out.tried));
  EXPECT_EQ(OTA_UM_DETAIL_LEN - 1, strlen(out.detail));
  memset(buf + 16, 'v', OTA_UM_TRIED_LEN + OTA_UM_DETAIL_LEN);   // a record not this encoder's
  buf[OTA_UM_RESULT_LEN - 1] = otaUmSum(buf, OTA_UM_RESULT_LEN - 1);
  ASSERT_TRUE(otaUmResultDecode(buf, sizeof(buf), &out));
  EXPECT_EQ(OTA_UM_TRIED_LEN - 1, strlen(out.tried));
  EXPECT_EQ(OTA_UM_DETAIL_LEN - 1, strlen(out.detail));
}

TEST(OtaUpdateMode, AFailureHoldsTheAutomaticUpdateUntilRead) {
  EXPECT_TRUE(otaUmResultHoldsAuto(sample(OTA_UM_FAILED)));
  EXPECT_TRUE(otaUmResultHoldsAuto(sample(OTA_UM_DEADLINE)));
  EXPECT_FALSE(otaUmResultHoldsAuto(sample(OTA_UM_WRITTEN)));
  EXPECT_FALSE(otaUmResultHoldsAuto(sample(OTA_UM_CURRENT)));
}

TEST(OtaUpdateMode, TheOwnersLine) {
  const char* running = "esp32s3-v1.19.0-lou-23rc2-asarrc-1a2b3c4d";
  char line[160];
  otaUmResultFormat(sample(OTA_UM_FAILED), running, line, sizeof(line));
  EXPECT_STREQ("update mode #3: failed at the manifest after 12 s: "
               "ERR: manifest HTTP -1, largest block 16372 B of 41200 B free", line);
  otaUmResultFormat(sample(OTA_UM_WRITTEN), running, line, sizeof(line));
  EXPECT_STREQ("update mode #3: esp32s3-v1.19.0-lou-23rc2-asarrc-1a2b3c4d written and verified in 12 s", line);
  otaUmResultFormat(sample(OTA_UM_WRITTEN), "esp32s3-v1.19.0-lou-23rc-asarrc-85bbb2ad", line, sizeof(line));
  EXPECT_NE(nullptr, strstr(line, "then rolled back"));  // written, but the old image runs
  otaUmResultFormat(sample(OTA_UM_DEADLINE), running, line, sizeof(line));
  EXPECT_STREQ("update mode #3: deadline 360 s reached at the manifest, largest block 16372 B", line);
  OtaUmResult current = sample(OTA_UM_CURRENT);
  strcpy(current.detail, "OK: already up to date: v1 (1a2b3c4d)");
  otaUmResultFormat(current, running, line, sizeof(line));
  EXPECT_STREQ("update mode #3: nothing taken, OK: already up to date: v1 (1a2b3c4d) (12 s)", line);
  EXPECT_EQ(0, otaUmResultFormat(current, running, NULL, 10));
}

TEST(OtaSwitch, TheManifestOfTheOtherImage) {
  char v[96];
  EXPECT_TRUE(otaSwitchVariant("Heltec_v3_repeater_observer_mqtt-asarrc", "asarrc", v, sizeof(v)));
  EXPECT_STREQ("Heltec_v3_repeater_observer_mqtt-base", v);
  EXPECT_TRUE(otaSwitchVariant("Heltec_v3_repeater_observer_mqtt-base", "base", v, sizeof(v)));
  EXPECT_STREQ("Heltec_v3_repeater_observer_mqtt-asarrc", v);
  EXPECT_TRUE(otaSwitchVariant("my-board_observer_mqtt-ar", "ar", v, sizeof(v)));   // an older single image
  EXPECT_STREQ("my-board_observer_mqtt-base", v);
}

TEST(OtaSwitch, NoNameIsGuessed) {
  char v[96] = "x";
  EXPECT_FALSE(otaSwitchVariant("B_observer_mqtt-asarrc", "rc", v, sizeof(v)));   // ends in it, is not it
  EXPECT_STREQ("", v);
  EXPECT_FALSE(otaSwitchVariant("B_observer_mqtt-asarrc", "base", v, sizeof(v)));
  EXPECT_FALSE(otaSwitchVariant("-base", "base", v, sizeof(v)));
  EXPECT_FALSE(otaSwitchVariant("base", "base", v, sizeof(v)));
  EXPECT_FALSE(otaSwitchVariant("B-", "", v, sizeof(v)));
  EXPECT_FALSE(otaSwitchVariant(NULL, "base", v, sizeof(v)));
  EXPECT_FALSE(otaSwitchVariant("B-base", NULL, v, sizeof(v)));
  EXPECT_FALSE(otaSwitchVariant("B-base", "base", NULL, 8));
  char exact[9], small[8];                                                        // "B-asarrc" and its NUL
  EXPECT_TRUE(otaSwitchVariant("B-base", "base", exact, sizeof(exact)));
  EXPECT_FALSE(otaSwitchVariant("B-base", "base", small, sizeof(small)));
  EXPECT_STREQ("", small);
}

TEST(OtaSwitch, TheRequestTravelsBesideEveryChannel) {
  for (uint8_t ch = 0; ch < 4; ch++) for (uint8_t sw : {(uint8_t)0, (uint8_t)OTA_UM_SWITCH}) {
    OtaUmTrigger t = {}; t = otaUmTriggerArm(t, ch | sw);
    uint8_t got = 0xFF, n = 0;
    ASSERT_TRUE(otaUmTriggerTake(&t, true, &got, &n));
    EXPECT_EQ(ch, otaUmChannelOf(got));
    EXPECT_EQ(sw, got & OTA_UM_SWITCH);
  }
}

TEST(OtaSwitch, OnlyTheOtherImageIsTaken) {
  char r[160];
  EXPECT_TRUE(otaSwitchAsk("base", "asarrc", false, r, sizeof(r)));
  EXPECT_EQ(nullptr, strstr(r, "Remote control ends"));
  EXPECT_TRUE(otaSwitchAsk("base", "asarrc", true, r, sizeof(r)));
  EXPECT_NE(nullptr, strstr(r, "Remote control ends"));       // the owner is about to lose that road
  EXPECT_LT(strlen(r), sizeof(r) - 1);
  EXPECT_TRUE(otaSwitchAsk("full", "base", false, r, sizeof(r)));
  EXPECT_NE(nullptr, strstr(r, "start off"));
  EXPECT_FALSE(otaSwitchAsk("full", "asarrc", false, r, sizeof(r)));
  EXPECT_STREQ("OK: this node already runs an image with features; nothing changed", r);
  EXPECT_FALSE(otaSwitchAsk("base", "base", false, r, sizeof(r)));
  EXPECT_STREQ("OK: this node already runs base; nothing changed", r);
  for (const char* bad : {"", "asarrc", "basex", "base now", "BASE", "gdpr"}) {
    EXPECT_FALSE(otaSwitchAsk(bad, "asarrc", false, r, sizeof(r)));
    EXPECT_NE(nullptr, strstr(r, "ERR: usage"));
  }
  EXPECT_FALSE(otaSwitchAsk(NULL, "asarrc", false, r, sizeof(r)));
}

TEST(OtaSwitch, ASwitchThatCameBackIsSaidThoughTheHashIsTheSame) {
  EXPECT_FALSE(otaUmSameBuild("esp32s3-v1.19.0-lou-25-asarrc-observer-1a2b3c4d", "esp32s3-v1.19.0-lou-25-base-1a2b3c4d"));
  EXPECT_TRUE(otaUmSameBuild("esp32s3-v1.19.0-lou-25-base-observer-1a2b3c4d", "esp32s3-v1.19.0-lou-25-base-1a2b3c4d"));
  EXPECT_FALSE(otaUmSameBuild("esp32s3-v1.19.0-lou-25rc1-asarrc-observer-1a2b3c4d", "esp32s3-v1.19.0-lou-25rc1-base-1a2b3c4d"));
  EXPECT_TRUE(otaUmSameBuild("esp32s3-v1.19.0-lou-25rc1-base-observer-1a2b3c4d", "esp32s3-v1.19.0-lou-25rc1-base-1a2b3c4d"));
}

TEST(OtaUpdateMode, TheSameBuildByItsHash) {
  EXPECT_TRUE(otaUmSameBuild("esp32s3-v1.19.0-lou-23rc2-asarrc-1a2b3c4d", "v1.19.0-lou-23rc2-asarrc-1a2b3c4"));
  EXPECT_FALSE(otaUmSameBuild("esp32s3-v1.19.0-lou-23rc2-asarrc-1a2b3c4d", "v1.19.0-lou-23rc2-asarrc-85bbb2ad"));
  EXPECT_FALSE(otaUmSameBuild("x-abc", "y-abc"));        // too short to be a hash
  EXPECT_FALSE(otaUmSameBuild(NULL, "x-1a2b3c4d"));
  EXPECT_FALSE(otaUmSameBuild("1a2b3c4d", "1a2b3c4d"));  // no hash token
}

TEST(OtaUpdateMode, AnUpdateModeThatDiesIsReportedOnceAfterTheCrash) {
  OtaUmTrigger t = otaUmTriggerArm(garbage(0x00), 2);
  uint8_t ch = 0, n = 0;
  EXPECT_FALSE(otaUmTriggerCrashed(&t, false, &n));     // the restart into update mode
  ASSERT_TRUE(otaUmTriggerTake(&t, true, &ch, &n));
  EXPECT_EQ(n, 1);
  // update mode panics before it writes a result: the next boot is a crash reset
  uint8_t crashed = 0;
  EXPECT_TRUE(otaUmTriggerCrashed(&t, true, &crashed));
  EXPECT_EQ(crashed, 1);
  EXPECT_FALSE(otaUmTriggerTake(&t, false, &ch, &n));   // and it boots normally
  // a later crash while power holds is not this update mode's
  EXPECT_FALSE(otaUmTriggerCrashed(&t, true, &crashed));
  EXPECT_FALSE(otaUmTriggerTake(&t, false, &ch, &n));
}

TEST(OtaUpdateMode, AnUpdateModeThatEndedIsNeverACrashLater) {
  OtaUmTrigger t = otaUmTriggerArm(garbage(0x00), 1);
  uint8_t ch = 0, n = 0, crashed = 0;
  ASSERT_TRUE(otaUmTriggerTake(&t, true, &ch, &n));
  otaUmTriggerEnd(&t);                                   // the result was written
  EXPECT_FALSE(otaUmTriggerTake(&t, true, &ch, &n));     // the restart into the new image
  EXPECT_FALSE(otaUmTriggerCrashed(&t, true, &crashed)); // a panic days later
  EXPECT_FALSE(otaUmTriggerTake(&t, false, &ch, &n));
  EXPECT_EQ(otaUmTriggerArm(t, 1).counter, 2);           // numbering goes on
}

TEST(OtaUpdateMode, OnlyACrashResetCountsAsAnUpdateModeCrash) {
  OtaUmTrigger t = otaUmTriggerArm(garbage(0x00), 1);
  uint8_t ch = 0, n = 0, crashed = 0;
  ASSERT_TRUE(otaUmTriggerTake(&t, true, &ch, &n));
  EXPECT_FALSE(otaUmTriggerCrashed(&t, false, &crashed));   // a software restart
  OtaUmTrigger g = garbage(0x5A);
  EXPECT_FALSE(otaUmTriggerCrashed(&g, true, &crashed));    // after a power cut
}

// While the last packets go out before the restart, the mesh is still answered. If the timer were
// cleared first, an `ota update` arriving then would look like the only one, and undo the switch.
// Read from the source, since the loop does not compile on the host. The core base has no such block.
TEST(OtaSwitch, TheRestartIsPendingUntilTheLastPacketIsSent) {
  std::ifstream in("examples/simple_repeater/MyMesh.cpp");
  std::stringstream all;
  all << in.rdbuf();
  const std::string code = all.str();
  const size_t start = code.find("if (_ota_update_at && millisHasNowPassed(_ota_update_at))");
  if (start == std::string::npos) GTEST_SKIP() << "no update mode in this base";
  const size_t drain = code.find("drainOutbound(", start), cleared = code.find("_ota_update_at = 0;", start),
               restart = code.find("otaRebootIntoUpdateMode(", start);
  ASSERT_NE(std::string::npos, restart);
  EXPECT_LT(drain, cleared);
  EXPECT_LT(cleared, restart);
}
