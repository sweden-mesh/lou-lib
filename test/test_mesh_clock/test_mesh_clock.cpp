// The owner's mesh clock (src/helpers/MeshClockLogic.h): the tag in an advert's Feat1, and
// which advert time a node takes.
#include <gtest/gtest.h>
#include "helpers/UpkeepLogic.h"
#include <string.h>

#include <MeshCore.h>
#include "helpers/MeshClockLogic.h"

static const uint32_t REAL = 1795000000UL;   // 2026-11-18
static const uint32_t NRF_START = 1715731200UL;

static void keyOf(uint8_t* key, uint8_t n) {
  for (int i = 0; i < 32; i++) key[i] = (uint8_t)(n + i);
}

TEST(MeshClockTag, TheInputIsLabelCommandKeyNodeKeyAndTimestamp) {
  uint8_t cmd[32], node[32], msg[MESH_CLOCK_TAG_INPUT];
  keyOf(cmd, 1);
  keyOf(node, 3);
  ASSERT_EQ((size_t)MESH_CLOCK_TAG_INPUT, meshClockTagInput(cmd, node, 0x11223344, msg));
  EXPECT_EQ(0, memcmp(msg, "mcc3/clock|", 11));
  EXPECT_EQ(0, memcmp(&msg[11], cmd, 32));
  EXPECT_EQ(0, memcmp(&msg[43], node, 32));
  const uint8_t ts[] = { 0x44, 0x33, 0x22, 0x11 };
  EXPECT_EQ(0, memcmp(&msg[75], ts, 4));
}

TEST(MeshClockTag, TheTimeServerTagHasItsOwnLabel) {
  uint8_t cmd[32], node[32], msg[MESH_CLOCK_TAG_MAX];
  keyOf(cmd, 1);
  keyOf(node, 3);
  ASSERT_EQ((size_t)MESH_CLOCK_TAG_MAX, meshClockTagInput(cmd, node, 0x11223344, msg, true));
  EXPECT_EQ(0, memcmp(msg, "mcc3/clock-ntp|", 15));
  EXPECT_EQ(0, memcmp(&msg[15], cmd, 32));
  EXPECT_EQ(0, memcmp(&msg[47], node, 32));
  const uint8_t ts[] = { 0x44, 0x33, 0x22, 0x11 };
  EXPECT_EQ(0, memcmp(&msg[79], ts, 4));
  EXPECT_EQ((size_t)MESH_CLOCK_TAG_INPUT, meshClockTagInput(cmd, node, 0x11223344, msg, false));
}

TEST(MeshClockTake, AClockNeverSetTakesTheOwnersTime) {
  EXPECT_EQ(REAL, meshClockTake(NRF_START + 600, REAL));
  EXPECT_EQ(0u, meshClockTake(NRF_START + 600, NRF_START + 900));   // a sender that was never set either
}

TEST(MeshClockTake, ASetClockOnlyForwardAndOnlyBeyondTwoMinutes) {
  EXPECT_EQ(0u, meshClockTake(REAL, REAL + MESH_CLOCK_STEP_SECS));
  EXPECT_EQ(REAL + MESH_CLOCK_STEP_SECS + 1, meshClockTake(REAL, REAL + MESH_CLOCK_STEP_SECS + 1));
  EXPECT_EQ(0u, meshClockTake(REAL, REAL - 3600));                  // never back: an old advert replayed
}

TEST(MeshClockTake, ATimeThatCannotBeThePresentIsNotTaken) {
  const uint32_t build = REAL - 30 * 86400UL;
  EXPECT_EQ(0u, meshClockTake(REAL, 3226452848UL, build)) << "an owner node in 2072";
  EXPECT_EQ(0u, meshClockTake(NRF_START + 600, 3226452848UL, build)) << "not even by a clock never set";
  EXPECT_EQ(0u, meshClockTake(REAL, build + 11 * 365 * 86400UL, build)) << "more than ten years after the build";
  EXPECT_EQ(0u, meshClockTake(REAL, RTC_BACKUP_TIME_MAX)) << "2050 is the limit with no build day";
  EXPECT_EQ(REAL + 3600, meshClockTake(REAL, REAL + 3600, build)) << "an hour ahead is still taken";
}

TEST(MeshClockTake, BackOnlyWhenDueAndAheadByMoreThanTenMinutes) {
  EXPECT_EQ(0u, meshClockTake(REAL + 3600, REAL)) << "not without a step back due";
  EXPECT_EQ(0u, meshClockTake(REAL + 3600, REAL, 0, false));
  EXPECT_EQ(REAL, meshClockTake(REAL + 3600, REAL, 0, true));
  EXPECT_EQ(0u, meshClockTake(REAL + MESH_CLOCK_BACK_SECS, REAL, 0, true));
  EXPECT_EQ(REAL, meshClockTake(REAL + MESH_CLOCK_BACK_SECS + 1, REAL, 0, true));
  EXPECT_EQ(REAL + 3600, meshClockTake(REAL, REAL + 3600, 0, true)) << "forward as before";
  EXPECT_EQ(REAL, meshClockTake(NRF_START, REAL, 0, true)) << "a clock never set as before";
  const uint32_t build = REAL - 30 * 86400UL;
  EXPECT_EQ(REAL, meshClockTake(3226452848UL, REAL, build, true)) << "a clock in 2072 comes back";
  EXPECT_EQ(0u, meshClockTake(REAL + 3600, MESH_CLOCK_FLOOR - 1, build, true)) << "never to a time never set";
}

TEST(MeshClockTagAccepted, BackOnlyFromTheTimeServerTag) {
  const uint16_t plain = 0x1111, ntp = 0x2222;
  EXPECT_TRUE(meshClockTagAccepted(plain, plain, ntp, false));
  EXPECT_TRUE(meshClockTagAccepted(ntp, plain, ntp, false)) << "forward from either";
  EXPECT_TRUE(meshClockTagAccepted(ntp, plain, ntp, true));
  EXPECT_FALSE(meshClockTagAccepted(plain, plain, ntp, true)) << "an advert without a time server";
  EXPECT_FALSE(meshClockTagAccepted(0x3333, plain, ntp, true)) << "another owner's, or no tag";
  EXPECT_FALSE(meshClockTagAccepted(0x3333, plain, ntp, false));
}

TEST(MeshClockNeedsServer, ForwardBeyondTenMinutesOnlyFromTheTimeServerTag) {
  const uint16_t plain = 0x1111, ntp = 0x2222;
  const uint32_t nine = REAL + 9 * 60, eleven = REAL + 11 * 60;
  EXPECT_EQ(nine, meshClockTake(REAL, nine));
  EXPECT_TRUE(meshClockTagAccepted(plain, plain, ntp, meshClockNeedsServer(REAL, nine))) << "9 min, plain tag";
  EXPECT_EQ(eleven, meshClockTake(REAL, eleven));
  EXPECT_FALSE(meshClockTagAccepted(plain, plain, ntp, meshClockNeedsServer(REAL, eleven))) << "11 min, plain tag";
  EXPECT_TRUE(meshClockTagAccepted(ntp, plain, ntp, meshClockNeedsServer(REAL, eleven))) << "11 min, time-server tag";
  EXPECT_FALSE(meshClockNeedsServer(REAL, REAL + MESH_CLOCK_FORWARD_SECS)) << "exactly ten minutes from either";
  EXPECT_TRUE(meshClockNeedsServer(REAL, REAL + MESH_CLOCK_FORWARD_SECS + 1));
}

TEST(MeshClockNeedsServer, BackAsBeforeAndAClockNeverSetFromEither) {
  EXPECT_TRUE(meshClockNeedsServer(REAL + 3600, REAL)) << "a step back";
  EXPECT_TRUE(meshClockNeedsServer(REAL + MESH_CLOCK_BACK_SECS + 1, REAL));
  EXPECT_FALSE(meshClockNeedsServer(NRF_START, REAL)) << "a clock never set";
  EXPECT_FALSE(meshClockNeedsServer(MESH_CLOCK_FLOOR - 1, REAL + 3600));
  EXPECT_TRUE(meshClockNeedsServer(MESH_CLOCK_FLOOR, MESH_CLOCK_FLOOR + MESH_CLOCK_FORWARD_SECS + 1))
      << "the floor is a set clock";
}

TEST(MeshClockBack, OnceAnHour) {
  MeshClockBack back = {};
  EXPECT_TRUE(meshClockBackDue(&back, 5000));
  meshClockBackTaken(&back, 5000);
  EXPECT_EQ(1u, back.times);
  EXPECT_FALSE(meshClockBackDue(&back, 5000));
  EXPECT_FALSE(meshClockBackDue(&back, 5000 + MESH_CLOCK_BACK_WINDOW_MS - 1));
  EXPECT_TRUE(meshClockBackDue(&back, 5000 + MESH_CLOCK_BACK_WINDOW_MS));
  meshClockBackTaken(&back, 0xFFFFF000UL);
  EXPECT_FALSE(meshClockBackDue(&back, 0x00001000UL)) << "across the millis wrap";
  EXPECT_TRUE(meshClockBackDue(&back, 0xFFFFF000UL + MESH_CLOCK_BACK_WINDOW_MS));
}

TEST(MeshClockLive, TheFirstAfterAStartCounts) {
  MeshClockLive live = {};
  EXPECT_TRUE(meshClockIsLive(&live, REAL, 70));
  EXPECT_EQ(REAL, live.time);
  EXPECT_EQ(70u, live.at_s);
}

TEST(MeshClockLive, AnOldAdvertSentAgainDoesNotAndALiveOneDoes) {
  const uint32_t day = 86400;
  const auto live = [](uint32_t time, uint32_t passed) {
    MeshClockLive last = {REAL, 70};
    return meshClockIsLive(&last, time, 70 + passed);
  };
  EXPECT_FALSE(live(REAL, day)) << "the newest itself, a day later";
  EXPECT_FALSE(live(REAL - day, 0)) << "an older one";
  EXPECT_FALSE(live(REAL + day / 2, day)) << "one it missed, half a day old";
  EXPECT_TRUE(live(REAL + day, day));
  EXPECT_TRUE(live(REAL + 2 * day, day)) << "later than expected is no old one";
  EXPECT_TRUE(live(REAL, 1)) << "a copy a second later";
}

TEST(MeshClockLive, TheSameOneAgainAndAgainDoesNotBecomeTheNewest) {
  MeshClockLive last = {};
  meshClockIsLive(&last, REAL, 0);
  int taken = 0;
  for (uint32_t s = 540; s < 2 * 86400; s += 540) taken += meshClockIsLive(&last, REAL, s);
  EXPECT_EQ(1, taken) << "after nine minutes, and then never";
  EXPECT_EQ(0u, last.at_s);
}

TEST(MeshClockLive, TenMinutesAndASixtyFourth) {
  const uint32_t passed = 576000, slack = MESH_CLOCK_LIVE_SECS + passed / 64;
  MeshClockLive last = {REAL, 5};
  EXPECT_TRUE(meshClockIsLive(&last, REAL + passed - slack, 5 + passed));
  EXPECT_EQ(REAL, last.time);
  EXPECT_FALSE(meshClockIsLive(&last, REAL + passed - slack - 1, 5 + passed));
  EXPECT_TRUE(meshClockIsLive(&last, REAL + passed, 5 + passed));
  EXPECT_EQ(REAL + passed, last.time);
}

TEST(MeshClockLive, AServerThatWasWrongIsForgottenAfterSevenDays) {
  MeshClockLive last = {};
  meshClockIsLive(&last, REAL + 365 * 86400UL, 0);
  EXPECT_FALSE(meshClockIsLive(&last, REAL + MESH_CLOCK_LIVE_KEPT_SECS, MESH_CLOCK_LIVE_KEPT_SECS));
  EXPECT_TRUE(meshClockIsLive(&last, REAL + MESH_CLOCK_LIVE_KEPT_SECS + 1, MESH_CLOCK_LIVE_KEPT_SECS + 1));
  EXPECT_EQ(REAL + MESH_CLOCK_LIVE_KEPT_SECS + 1, last.time);
}

TEST(MeshClockNtpAdvert, AServerTimeNotHeldAndOdd) {
  EXPECT_TRUE(meshClockNtpAdvert(true, REAL + 1, REAL + 1));
  EXPECT_FALSE(meshClockNtpAdvert(true, REAL, REAL)) << "the even half keeps the plain tag";
  EXPECT_FALSE(meshClockNtpAdvert(false, REAL + 1, REAL + 1)) << "no time server";
  EXPECT_FALSE(meshClockNtpAdvert(true, REAL + 1, REAL - 99)) << "a stamp held above the clock";
}

TEST(MeshClockOffers, OnlyASetClock) {
  EXPECT_TRUE(meshClockOffers(REAL, REAL));
  EXPECT_FALSE(meshClockOffers(NRF_START, NRF_START));
  EXPECT_FALSE(meshClockOffers(MESH_CLOCK_FLOOR - 1, MESH_CLOCK_FLOOR - 1));
}

TEST(MeshClockOffers, NotAStampThatIsNotTheTime) {
  EXPECT_FALSE(meshClockOffers(NRF_START, REAL + UPKEEP_STAMP_SAVE_SECS + 1)) << "after a power cut, past the saved stamp";
  EXPECT_FALSE(meshClockOffers(REAL, REAL + UPKEEP_STAMP_SAVE_SECS)) << "the clock set since, the stamp still held";
  EXPECT_TRUE(meshClockOffers(REAL, REAL + 1)) << "two adverts in a second";
  EXPECT_TRUE(meshClockOffers(REAL, REAL + MESH_CLOCK_STEP_SECS)) << "too little for any node to take";
  EXPECT_FALSE(meshClockOffers(REAL, REAL + MESH_CLOCK_STEP_SECS + 1));
}

// The layout AdvertDataBuilder writes and every parser reads: flags (type | 0x10 position |
// 0x20 Feat1 | 0x40 Feat2 | 0x80 name), the position (8), Feat1 (2), Feat2 (2), the name.
TEST(MeshClockAddTag, TheTagGoesWhereFeat1IsRead) {
  const uint8_t plain[] = { 0x82, 'S', 'E', '-', 'X' };
  uint8_t out[MAX_ADVERT_DATA_SIZE];
  ASSERT_EQ(sizeof(plain) + 2, meshClockAddTag(plain, sizeof(plain), 0xBEEF, out, sizeof(out)));
  const uint8_t want[] = { 0xA2, 0xEF, 0xBE, 'S', 'E', '-', 'X' };
  EXPECT_EQ(0, memcmp(want, out, sizeof(want)));

  const uint8_t located[] = { 0x92, 1, 2, 3, 4, 5, 6, 7, 8, 'L' };
  ASSERT_EQ(sizeof(located) + 2, meshClockAddTag(located, sizeof(located), 0x1234, out, sizeof(out)));
  const uint8_t want2[] = { 0xB2, 1, 2, 3, 4, 5, 6, 7, 8, 0x34, 0x12, 'L' };
  EXPECT_EQ(0, memcmp(want2, out, sizeof(want2)));
}

TEST(MeshClockAddTag, NoRoomOrAFeat1AlreadyLeavesTheAdvert) {
  uint8_t full[MAX_ADVERT_DATA_SIZE - 1], out[MAX_ADVERT_DATA_SIZE];
  memset(full, 'a', sizeof(full));
  full[0] = 0x82;
  EXPECT_EQ(0u, meshClockAddTag(full, sizeof(full), 1, out, sizeof(out)));
  const uint8_t feat[] = { 0xA2, 7, 0, 'X' };
  EXPECT_EQ(0u, meshClockAddTag(feat, sizeof(feat), 1, out, sizeof(out)));
  const uint8_t short_loc[] = { 0x92, 1, 2 };
  EXPECT_EQ(0u, meshClockAddTag(short_loc, sizeof(short_loc), 1, out, sizeof(out)));
  EXPECT_EQ(0u, meshClockAddTag(NULL, 3, 1, out, sizeof(out)));
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
