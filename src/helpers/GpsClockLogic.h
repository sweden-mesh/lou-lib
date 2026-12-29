#pragma once

#include <stdint.h>

#include <helpers/MeshClockLogic.h>

// A node that starts without the time takes it from its GPS, also when the GPS is switched off
// (lou-25, L24-90; operator 2026-12-24: "only at a start without the time, and off as soon as the
// time is set", 10 minutes at most, "the position is not saved or sent").
//
// The GPS runs in the location provider's time-only mode (LocationProvider::startForTime): it
// reads as off everywhere, and the provider keeps no fix. This is only when to start and stop it.
//
// The look at the clock is GPS_CLOCK_WAIT_MS after the start, so a node that gets the time over
// Wi-Fi or from a node of the same owner in that time never powers its GPS. One look per start.
// "Without the time" is a clock before MESH_CLOCK_FLOOR. Whoever sets the clock ends the run.
//
// A node that comes back from a flat battery has no time either, and ten minutes of GPS without
// sleep could empty it again: while the battery is low (upkeepBatteryLow) the look waits.
#define GPS_CLOCK_WAIT_MS   30000UL
#define GPS_CLOCK_LIMIT_MS  (10UL * 60UL * 1000UL)

enum GpsClockStep : uint8_t { GPS_CLOCK_NONE, GPS_CLOCK_START, GPS_CLOCK_STOP };

struct GpsClockRun {
  bool looked;
  bool running;
  uint32_t started_ms;
};

// From the loop, all the time. START: start the GPS for the time; gpsClockNotStarted() when it
// did not start (no GPS, or it is on already and sets the clock itself), and when its owner
// switched it on or off meanwhile, so that the node may sleep. STOP: switch it off.
static inline GpsClockStep gpsClockStep(GpsClockRun* run, uint32_t now_ms, uint32_t clock,
                                        bool battery_low = false) {
  if (!run->looked) {
    if (now_ms < GPS_CLOCK_WAIT_MS || battery_low) return GPS_CLOCK_NONE;
    run->looked = true;
    if (clock >= MESH_CLOCK_FLOOR) return GPS_CLOCK_NONE;
    run->running = true;
    run->started_ms = now_ms;
    return GPS_CLOCK_START;
  }
  if (!run->running) return GPS_CLOCK_NONE;
  if (clock < MESH_CLOCK_FLOOR && now_ms - run->started_ms < GPS_CLOCK_LIMIT_MS) return GPS_CLOCK_NONE;
  run->running = false;
  return GPS_CLOCK_STOP;
}

static inline void gpsClockNotStarted(GpsClockRun* run) { run->running = false; }

// Whether a time from the GPS may set the clock in this mode. A receiver can be 1024 weeks off, or
// say an old date until its almanac is in: such a time would end the run, and one ahead of the real
// time could not be set back over the air. `build`: this image's build day, as for the mesh clock.
static inline bool gpsClockUsable(uint32_t time, uint32_t build) {
  return time >= MESH_CLOCK_FLOOR && rtcTimePlausible(time, build);
}
