#pragma once

#include <stddef.h>
#include <stdint.h>

// `get config`, format 1: the settings Konfigkollen reads, in one line, so the page asks once
// instead of 28 times over the mesh (docs/get-config.md). Pure: the caller fills a LouConfig
// from its prefs and the formatter writes one page of the answer. It keeps no state; each
// request builds the whole line again and returns its slice ("hot potato").
//
// Never in it: keys, passwords (admin, guest, ro), prv.key, acl, Wi-Fi, MQTT credentials or the
// command key's value (only whether one is set). LouConfig has no field for any of them.

#define LOU_CONFIG_FORMAT       1
#define LOU_CONFIG_PAGE_BYTES   152   // after the reply's 3-byte tag: under every limit on the path
#define LOU_CONFIG_PAGE_HEAD    7     // "c1" page pages crc8 "," on a paged answer
#define LOU_CONFIG_PAGE_BODY    (LOU_CONFIG_PAGE_BYTES - LOU_CONFIG_PAGE_HEAD)
#define LOU_CONFIG_MAX_PAGES    36    // one base-36 digit
#define LOU_CONFIG_SLOTS        6
#define LOU_CONFIG_NONE         INT32_MIN   // an integer the build lacks

struct LouConfigRegion {
  const char* name;   // "*" for the wildcard
  bool floods;        // flood traffic allowed (no REGION_DENY_FLOOD)
  bool home;
  bool dflt;          // the default region
};

// What the build lacks stays at its louConfigInit() value and is written empty. Floats and
// doubles: NaN; integers: LOU_CONFIG_NONE; flags: -1; pointers: nullptr.
struct LouConfig {
  const char* board;
  const char* name;
  double lat, lon;                    // degrees; 0 when unset
  const LouConfigRegion* regions;     // every region in the map, wildcard included, in map order
  int n_regions;
  float freq_mhz, bw_khz;
  int32_t sf, cr, tx;
  float af;
  int32_t flood_max_unscoped;
  int32_t flood_advert_interval_h;
  int32_t advert_interval_min;        // minutes, as `get advert.interval` shows them
  int32_t beacon_min;                 // region beacon
  int8_t rx_gain;                     // 0/1
  int8_t path_hash_mode;              // 0-2
  int8_t loop_detect;                 // 0 off, 1 minimal, 2 moderate, 3 strict
  int8_t cmd;                         // command plane 0/1
  int8_t cmd_key;                     // command key set 0/1 (never the key)
  int8_t relay;                       // 0 off, 1 own, 2 any
  const char* iata;
  const char* const* slots;           // LOU_CONFIG_SLOTS preset names ("none" or nullptr: empty)
  const char* owner_info;             // as stored: a newline is written as '|'
};

void louConfigInit(LouConfig& c);

// The whole line, "c1,<fields>", as one page would carry it if it fitted. Returns its length;
// writes as much as fits (NUL-terminated) when out_size > 0. For tests and the vector file.
size_t louConfigLine(const LouConfig& c, char* out, size_t out_size);

// Page `page` of the answer into out (out_size > LOU_CONFIG_PAGE_BYTES). Returns the number of
// pages; out is "" when page is not one of them. Returns 0, out "", when out is too small or the
// answer would need more than LOU_CONFIG_MAX_PAGES.
int louConfigPage(const LouConfig& c, int page, char* out, size_t out_size);

// The command, for the bases' CLI (L24-72). `get config` is page 0 and `get config <d>` page d,
// one base-36 digit (0-9, a-z). Anything else after `get config ` is LOU_CONFIG_CMD_BAD; a
// command that is not `get config` exactly or followed by a space is LOU_CONFIG_CMD_NONE, and
// the CLI goes on as before (`get configx` still answers `??: configx`).
#define LOU_CONFIG_CMD_NONE  (-1)
#define LOU_CONFIG_CMD_BAD   (-2)
int louConfigCommand(const char* command);

// The CLI's answer to page `page` (a louConfigCommand result, not NONE) into reply
// (reply_size > LOU_CONFIG_PAGE_BYTES): the page, or one line starting "Err - ".
void louConfigAnswer(const LouConfig& c, int page, char* reply, size_t reply_size);

// CRC-8, polynomial 0x07, initial value 0, no reflection, no final xor (CRC-8/SMBUS).
uint8_t louConfigCrc8(const uint8_t* data, size_t len, uint8_t crc = 0);
