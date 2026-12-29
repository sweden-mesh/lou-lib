// When a node runs its GPS for the clock alone (src/helpers/GpsClockLogic.h).
#include <gtest/gtest.h>
#include "helpers/GpsClockLogic.h"

static const uint32_t LOST = 1772323200UL;   // 1 March 2026: what a node without the time starts at
static const uint32_t REAL = 1798100000UL;   // 24 December 2026

static GpsClockRun started(uint32_t at) {
  GpsClockRun run = {};
  EXPECT_EQ(GPS_CLOCK_START, gpsClockStep(&run, at, LOST));
  return run;
}

TEST(GpsClock, WaitsBeforeItLooksSoAnotherSourceCanBeFirst) {
  GpsClockRun run = {};
  EXPECT_EQ(GPS_CLOCK_NONE, gpsClockStep(&run, 0, LOST));
  EXPECT_EQ(GPS_CLOCK_NONE, gpsClockStep(&run, GPS_CLOCK_WAIT_MS - 1, LOST));
  EXPECT_FALSE(run.looked);
  EXPECT_EQ(GPS_CLOCK_START, gpsClockStep(&run, GPS_CLOCK_WAIT_MS, LOST));
  EXPECT_TRUE(run.running);
}

TEST(GpsClock, ANodeWithTheTimeNeverStartsItsGps) {
  for (uint32_t clock : { (uint32_t)MESH_CLOCK_FLOOR, REAL }) {
    GpsClockRun run = {};
    EXPECT_EQ(GPS_CLOCK_NONE, gpsClockStep(&run, GPS_CLOCK_WAIT_MS, clock));
    EXPECT_EQ(GPS_CLOCK_NONE, gpsClockStep(&run, GPS_CLOCK_WAIT_MS + 1000, LOST)) << "one look per start";
    EXPECT_FALSE(run.running);
  }
}

TEST(GpsClock, OneSecondBeforeTheFloorIsWithoutTheTime) {
  GpsClockRun run = {};
  EXPECT_EQ(GPS_CLOCK_START, gpsClockStep(&run, GPS_CLOCK_WAIT_MS, MESH_CLOCK_FLOOR - 1));
}

TEST(GpsClock, WaitsForTheBatteryAndThenLooks) {
  GpsClockRun run = {};
  for (uint32_t t = 0; t < 7200000UL; t += 1000) ASSERT_EQ(GPS_CLOCK_NONE, gpsClockStep(&run, t, LOST, true));
  EXPECT_FALSE(run.looked) << "the look waits, it is not used up";
  EXPECT_EQ(GPS_CLOCK_START, gpsClockStep(&run, 7200000UL, LOST, false));
}

TEST(GpsClock, TheTimeThatCameWhileTheBatteryWasLowIsEnough) {
  GpsClockRun run = {};
  EXPECT_EQ(GPS_CLOCK_NONE, gpsClockStep(&run, GPS_CLOCK_WAIT_MS, LOST, true));
  EXPECT_EQ(GPS_CLOCK_NONE, gpsClockStep(&run, 90000, REAL, false));
  EXPECT_FALSE(run.running);
}

TEST(GpsClock, ABatteryThatSagsUnderTheGpsDoesNotStretchTheRun) {
  GpsClockRun run = started(GPS_CLOCK_WAIT_MS);
  EXPECT_EQ(GPS_CLOCK_NONE, gpsClockStep(&run, 40000, LOST, true));
  EXPECT_EQ(GPS_CLOCK_STOP, gpsClockStep(&run, GPS_CLOCK_WAIT_MS + GPS_CLOCK_LIMIT_MS, LOST, true));
}

TEST(GpsClock, StopsAsSoonAsTheClockIsSetByWhomever) {
  GpsClockRun run = started(GPS_CLOCK_WAIT_MS);
  EXPECT_EQ(GPS_CLOCK_NONE, gpsClockStep(&run, 40000, LOST + 10));
  EXPECT_EQ(GPS_CLOCK_STOP, gpsClockStep(&run, 41000, REAL));
  EXPECT_FALSE(run.running);
  EXPECT_EQ(GPS_CLOCK_NONE, gpsClockStep(&run, 42000, REAL));
}

TEST(GpsClock, StopsAfterTenMinutesWithoutATimeAndDoesNotTryAgain) {
  GpsClockRun run = started(GPS_CLOCK_WAIT_MS);
  const uint32_t end = GPS_CLOCK_WAIT_MS + 10UL * 60UL * 1000UL;
  EXPECT_EQ(GPS_CLOCK_NONE, gpsClockStep(&run, end - 1, LOST));
  EXPECT_EQ(GPS_CLOCK_STOP, gpsClockStep(&run, end, LOST));
  for (uint32_t t = end + 1000; t < end + 200000000UL; t += 3600000UL) {
    ASSERT_EQ(GPS_CLOCK_NONE, gpsClockStep(&run, t, LOST));
  }
}

TEST(GpsClock, TheTenMinutesHoldWhenMillisWraps) {
  GpsClockRun run = started(0xFFFFFFFFUL - 1000);
  EXPECT_EQ(GPS_CLOCK_NONE, gpsClockStep(&run, 5000, LOST));
  EXPECT_EQ(GPS_CLOCK_STOP, gpsClockStep(&run, GPS_CLOCK_LIMIT_MS, LOST));
}

TEST(GpsClock, OnlyATimeThatCanBeThePresentIsUsable) {
  const uint32_t build = 1798070400UL;   // 24 December 2026
  const uint32_t last = build + RTC_PLAUSIBLE_AFTER_BUILD_SECS;
  EXPECT_FALSE(gpsClockUsable(0, build));
  EXPECT_FALSE(gpsClockUsable(MESH_CLOCK_FLOOR - 1, build));
  EXPECT_TRUE(gpsClockUsable(MESH_CLOCK_FLOOR, build));
  EXPECT_TRUE(gpsClockUsable(last, build));
  EXPECT_FALSE(gpsClockUsable(last + 1, build)) << "1024 weeks ahead is further still";
  EXPECT_TRUE(gpsClockUsable(last + 1, 0)) << "no build day known: up to 2050";
}

TEST(GpsClock, AGpsThatDidNotStartIsLeftAlone) {
  GpsClockRun run = started(GPS_CLOCK_WAIT_MS);
  gpsClockNotStarted(&run);
  EXPECT_EQ(GPS_CLOCK_NONE, gpsClockStep(&run, 50000, REAL));
  EXPECT_EQ(GPS_CLOCK_NONE, gpsClockStep(&run, 50000 + GPS_CLOCK_LIMIT_MS, LOST));
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
