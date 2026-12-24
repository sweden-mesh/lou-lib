# `get config`: the whole config in one answer (format 1)

`get config` returns, in one line, every setting the config check (Konfigkollen) reads. Over the mesh
it replaces 28 single `get` commands with one, or a few for a long config. The formatter is
`src/helpers/GetConfig.h`. It is pure: the node fills a `LouConfig` from its settings for each request,
and keeps nothing between requests.

The formatter is in lou-lib from lou-24rc6, and the three bases answer `get config` from the release that pins it
(L24-72). A build without it answers `??: config`, as stock MeshCore does.
Eight core images leave it out for want of flash ([fork.md](fork.md)).

## The request

| command | answer |
|---|---|
| `get config` | page 0 |
| `get config <n>` | page n, one base-36 digit (`0`-`9`, `a`-`z`) |

The CLI matches `config` exactly: `get configx` still answers `??: configx`. `louConfigCommand` reads the
command and `louConfigAnswer` writes the answer, so every base answers the same. An answer that is not a page
is one line starting `Err - `:

| case | answer |
|---|---|
| a page past the last | `Err - no page 4, pages 0-3` |
| anything else after `get config ` | `Err - use: get config [page 0-9, a-z]` |
| more than 36 pages | `Err - config too long` |

The command plane refuses `get config` on both roads (below).

## The answer

Short answer (all of it fits in one page, at most 152 bytes): the line itself.

```
c1,Xiao S3 WIO,SE-JKP-LOUTEST,57.70432,14.1797,* eu se! se-jkp@ europe,869618,62.5,8,8,22,1,16,47,0,10,121001,JKG,analyzer-us analyzer-eu,0:
```

Long answer (more than 152 bytes): pages. Each page is `c1`, the page number, the page count, the CRC-8
as two lower-case hex digits, `,`, then the next part of the text, at most 145 bytes:

```
c1028d,Xiao S3 WIO,SE-JKP-LOUTEST,…,39:Louie,
c1128d,070-000 00 00, louie@example.org.
```

- The page number and page count are one base-36 digit each (`0`-`9`, then `a`-`z`), so there can be
  up to 36 pages. A config that needs more pages is refused, and every page comes back empty. With the
  largest RegionMap (32 regions of 30 bytes) a config needs about 10 pages.
- To get the line back, join the parts after the 7-byte page heads and put `c1,` in front.
- The CRC-8 (polynomial 0x07, initial value 0, no reflection, no final XOR, also called
  CRC-8/SMBUS; `123456789` gives `f4`) is computed over the joined parts. Every page carries the same
  CRC. If the config changes between two requests, the CRC changes, and the reader asks for all the
  pages again.
- A page never splits a UTF-8 character. A part can be shorter than 145 bytes.
- 152 bytes is the most that fits after the 3-byte reply tag under every limit on the way: the repeater's
  160-byte reply buffer, the packet's 162 bytes of text, and the frame of a companion from v1.5. The
  encrypted reply is then 10 cipher blocks long.

How a reader tells the two answers apart: `c1,` is a short answer. `c1` followed by two base-36 digits,
two hex digits and `,` is a page. Anything else, including `??: config`, is not format 1.

## The fields

The fields are separated by `,` and always come in this order. There are no keys: the format number
sets the order. A new field only ever goes at the end, after owner.info. The format number goes up only
for a change that an old reader cannot skip.

| # | field | written as |
|---|---|---|
| 1 | board | the manufacturer name; a `,` is written as a space |
| 2 | name | `name`; a `,` is written as a space |
| 3 | lat | degrees, 5 decimals, trailing zeros dropped; `0` when unset, never `-0` |
| 4 | lon | the same as lat |
| 5 | regions | see below |
| 6 | freq | kHz, rounded (`869618`) |
| 7 | bw | kHz, 3 decimals with trailing zeros dropped, as `get radio` writes it (`62.5`, `31.25`, `125`) |
| 8 | sf | integer |
| 9 | cr | integer |
| 10 | tx | dBm, signed integer |
| 11 | af | the fewest decimals that read back as the same float (`1`, `0.3`, `0.33333334`) |
| 12 | flood.max.unscoped | integer |
| 13 | flood.advert.interval | hours, integer |
| 14 | advert.interval | minutes, as `get advert.interval` shows them |
| 15 | region beacon | minutes |
| 16 | flags | six characters, see below |
| 17 | mqtt.iata | text |
| 18 | MQTT slots | the six presets, separated by spaces; `none` is written as an empty name, and empty names at the end are dropped |
| 19 | owner.info | its length in bytes, `:`, then the text; a newline is written as `|`, as `get owner.info` writes it; commas are kept |

**Regions:** each region that lets floods through, plus the home region and the default region whatever
their flags, in map order, separated by spaces. The wildcard is `*`. After the name comes `@` for the home
region, `!` for the default region, and `.` for a region that refuses floods. None of these characters can
be in a region name. The tree's depth is not in the line.

**Flags:** one character each, in this order:

| position | setting | values |
|---|---|---|
| 1 | radio.rxgain | 0 off, 1 on |
| 2 | path.hash.mode | 0-2 |
| 3 | loop.detect | 0 off, 1 minimal, 2 moderate, 3 strict |
| 4 | command plane (`cmd`) | 0 off, 1 on |
| 5 | command key | 0 not set, 1 set; never the key itself |
| 6 | relay | 0 off, 1 own, 2 any |

A `-` stands for a flag that the build lacks, or a value outside 0-9.

**Text:** what a companion from v1.19 refuses would make it drop the whole message. So a broken UTF-8
sequence and a control byte (below 0x20, and 0x7F) are each written as `?`. The one exception is the
newline in owner.info, which is written as `|`. Every replacement is one byte for one byte, so the length
in field 19 is the stored text's length.

**What the build lacks is empty, never guessed.** A field the build does not have is empty: on a build
without the Observer's MQTT, the IATA and the slots are empty and the relay flag is `-`. Defaults are
written out, because they differ by board and build. An empty field can also mean that the build has the
setting but it is empty (no IATA set, all six slots `none`). The `ver` answer that the reader asks for
first tells which build it is. An empty owner.info is written as `0:`. A field that is empty with no
`0:` means the build has no owner.info.

## What is never in it

The admin password, `guest.password` and `ro.password`, `prv.key`, `acl`, the Wi-Fi SSID and password,
MQTT servers, user names, passwords and tokens, and the command key's value. `LouConfig` has no field
for any of them, so a base cannot pass them in by mistake. The line holds position and owner.info, which
the command plane refuses one at a time (`get lat`, `get lon`, `get owner.info`). So the command plane's
deny list refuses `get config` too, every page, on MQTT and on the mesh road (`mqttCtrlCommandDenied`, L24-72).

## Sizes

From the vectors (`test/data/get-config-v1.json`):

| config | bytes | pages |
|---|---|---|
| SE-JKP-LOUTEST, 2026-12-22 | 140 | 1 |
| LOUTEST with a 40-byte owner.info | 181 | 2 |
| a 30-byte name, an 11-region tree, six slots, owner.info 119 bytes | 386 | 3 |
| every field at its longest, the same tree, owner.info 119 bytes | 462 | 4 |

## The vectors

`test/data/get-config-v1.json` is the shared vector file. The website's client tests against it. Each
vector has the line, its pages, and its fields as a reader should parse them (`null` for an empty number or
a `-` flag). `test/test_get_config` writes the file from its vectors and compares it with this copy byte
for byte. After a deliberate change to the vectors, run the suite in a base with
`LOU_GET_CONFIG_WRITE=1` and copy the base's `test/data/get-config-v1.json` back here.
