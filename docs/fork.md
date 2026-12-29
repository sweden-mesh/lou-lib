# The fork's features and how they combine

This fork adds three features to MeshCore's repeater. Each is chosen when an image is built, and
any combination of them builds from the same tree. From lou-22 every board is released as one
image with all three, `asarrc`, where it fits (operator 2026-12-02); in it each feature is off
until a setting switches it on. From lou-25 every board also has one image without the three,
`base` (operator 2026-12-29): MeshCore or the Observer with this fork's upkeep, storage protection
and corrections, for an owner who wants nothing more.

| code | switch | feature | docs |
|---|---|---|---|
| `as` | `WITH_AUTO_SCOPE` | auto-scope: the repeater declares the region its companions should use, answers their requests and beacons it (lou-22) | [auto-scope-guide.md](auto-scope-guide.md), [auto_scope.md](auto_scope.md) |
| `ar` | `WITH_AUTO_REPLY` | auto-reply: the regional test channel, private tests, `trigger test` | [autoreply.md](autoreply.md) |
| `rc` | `WITH_MQTT_COMMAND` | remote command: signed commands and results over MQTT and the mesh; without the Observer bridge over the mesh only | [mqtt-control.md](mqtt-control.md) |

What each release builds:

| base | boards | lou-20 | lou-21 | lou-22 |
|---|---|---|---|---|
| Observer ([MeshCore-lou-observer](https://github.com/sweden-mesh/MeshCore-lou-observer)) | 33 ESP32 repeater boards | `ar`, `rc`, `arrc` | `arrc` | `asarrc` |
| core MeshCore ([MeshCore-lou-core](https://github.com/sweden-mesh/MeshCore-lou-core)) | 91 boards (the base's `scripts/boards-core.txt` without the seven below) | `ar`, `rc`, `arrc` | `ar`, `rc`, `arrc` | `asarrc` |
| core MeshCore | the 3 ESP32-C3 boards: Xiao C3, Tenstar C3 with sx1262 and with sx1268 | `ar`, `rc`, `arrc` | the same | `asarrc`, which does not fit; from lou-24 as below |
| core MeshCore | the 4 STM32WLE5 boards: RAK3x72, Tiny Relay, Wio-E5, Wio-E5 mini | `ar`, `rc`, `arrc` (not the Wio-E5 mini) | the same | `asar` and `asrc` (the Wio-E5 mini `asar` only); from lou-24 as below |

From lou-25 each board in the table also gets `base`.

From lou-24 a board that `asarrc` does not fit gets every combination that does, but for the Tenstar
C3 sx1262's `arrc` (operator 2026-12-23) and the Wio-E5 mini's `asrc`, which only fit
without the battery cut-off and the radio watchdog. An image that does not fit whole is built without as few parts as possible, first
those an owner misses least. `tools/board-images.txt` is the list, one line per image, and the only
place it is kept:

| board | images | left out |
|---|---|---|
| Xiao C3 | `as`, `ar`, `rc`, `asar`, `asrc` | `rc`: get-config, filter, ladder; `asar`: get-config, retx; `asrc`: get-config, retx, filter, at, ladder |
| Tenstar C3 sx1262 | `as`, `ar`, `rc`, `asar`, `asrc` | `asrc`: get-config, retx |
| Tenstar C3 sx1268 | those and `arrc` | `asrc`: get-config; `arrc`: everything but upkeep |
| RAK3x72, Tiny Relay, Wio-E5 | `as`, `ar`, `rc`, `asar`, `asrc` | `rc`: get-config, filter; `asrc`: those and the ladder |
| Wio-E5 mini | `as`, `ar`, `rc`, `asar` | `ar`: get-config; `rc`: get-config, retx, filter, at, ladder; `asar`: get-config, filter |

That is lou-25. In lou-24 the STM32WLE5 boards lacked more. The first three: `get-config` in `ar`; `mesh-clock`,
`at`, `retx` and the ladder in `rc`; `upkeep`, `retx` and `filter` in `asar` and `asrc`, and `at` and `mesh-clock` in `asrc`. The Wio-E5
mini: no `rc`; `trigger` in `ar` and `asar`, `filter` in `ar`, and `upkeep` in `asar`. The room comes from leaving out the `gps` commands and
RadioLib's LR-FHSS transmitter, which nothing here uses (the core base's `helpers/stm32/NoLrFhss.cpp`), and
from one SHA-512 in place of two (`ED25519_SHARED_SHA512`).

The parts, each with its build flag (`NO_FORK_<PART>`): `get-config` (`get config`), `at`, `trigger`
(`trigger test`, `trigger private`), `retx` (`retx.*`), `filter`, `mesh-clock` (`clock.mesh`),
`ladder` (the reports to an Observer node nearby; without it the node floods every 23 hours) and
`upkeep` (the battery cut-off, the radio watchdog and the advert limits; `retx`, `filter` and
`mesh-clock` are built on it and go with it). A command of a part that is not there is answered as
stock MeshCore answers it (`??: config`, `unknown config: retx.dups 2`, `Unknown command`); over
the command plane `at` is refused as not allowed. An app slot is 1 310 720 bytes on the ESP32-C3
and the STM32WLE5 has 229 376 bytes of flash.

The Station G2 and G3 (with and without logging), whose application partition is 1 310 720 bytes
too, have `asarrc` without `get config`, and the G3 also without `retx`. Every setting that is there
still answers its own `get`.

An Observer node on an older image reaches the full image by its ordinary update, through an alias
manifest: a node on `ar` or `rc` (up to lou-20) or `arrc` (lou-21) asks for its own combination
and is given `asarrc`, and the feature it lacked starts switched off ([ota.md](ota.md), owner's
ruling 2026-11-25). A node without Wi-Fi is updated by cable or Bluetooth and simply takes the new
file.

Every Observer image also carries signed pull OTA; a core image has none. Room-server images are not
built (TODO 22a ruling 14). Companion images (MeshCore-lou-core's [companion.md](https://github.com/sweden-mesh/MeshCore-lou-core/blob/main/docs/companion.md): what a lou companion adds, its defaults and
its cost in flash) are built from lou-22, on the core base: one per board
in the core base's `scripts/boards-companion.txt`, combination `co`, by `tools/lou-tool.sh build-matrix.sh -k companion`. A
companion's version is `<MeshCore version>-<revision>` (`v1.19.0-lou-22`), without the MCU and the
combination a repeater's has: the app is shown 20 characters of it. A companion image serves
Bluetooth and USB from one file (`ENABLE_USB_INTERFACE` on the Bluetooth env, debug text off so the
serial port carries frames only), one app at a time: the connection that last connected or last
sent a frame is the one answered (`src/helpers/SerialTakeover.h`). Wi-Fi is in the image on the
boards where MeshCore 1.19 puts it in the Bluetooth env itself (13 of the 93, the Heltec V3 and V4
among them): it stays off until an SSID is set (`set wifi.ssid`, `set wifi.pwd`, then a restart;
`set wifi.enabled 0` switches it off again), and the fork adds it to no other board.

A core image also carries RX power saving, from IoTThinks' PowerSaving 18: the radio sleeps
between short listening windows, off until `set radio.rxps` switches it on (MeshCore-lou-core's
[rx-power-saving.md](https://github.com/sweden-mesh/MeshCore-lou-core/blob/main/docs/rx-power-saving.md)). An Observer image does not: its Wi-Fi draws far more than the radio.

Every image of this fork carries upkeep from lou-21 ([upkeep.md](upkeep.md)), except seven STM32 images
in lou-24: a battery cut-off for forwarding, on by default; a radio watchdog in the images
without Wi-Fi; a random spread on the node's own flood advert; and a per-sender advert limit, off
by default.

An image says which combination it is in its version, which `ver` reports and every status
publish carries: `<mcu>-v1.18.0-lou-<nn>-<features>-<hash>`, for example
`esp32s3-v1.18.0-lou-15-arrc-1a2b3c4d` -- the image file's name; inside an Observer image
`build.sh` adds the base's own tag before the hash, `-observer` in MeshCore-lou-observer and
`-gdpr` in MeshCore-lou-gdpr (`forkFeaturesOfVersion` reads either). The revision
`lou-<nn>` continues the `ar-<nn>` counter of the releases before the split.

A combination is named by its codes run together in that fixed order: `as`, `ar`, `rc`, `asar`,
`asrc`, `arrc`, `asarrc`; `base` has none of the three (from lou-25). `rc` without the Observer's MQTT bridge is mesh
only: signed commands over the mesh road and nothing else (`FORK_UPLINK`,
[mqtt-control.md](mqtt-control.md), "Mesh only").

Signed pull OTA ([ota.md](ota.md)) is not a feature: every Observer image of this fork
carries it, because an image that pulled from another channel would replace itself with one
that has none of its features.

## Building one combination

The switches are passed by the build script, never written into a variant's
`platformio.ini`, so every board builds every combination unchanged.
`tools/build-matrix.sh`, run in a base through its `tools/lou-tool.sh`, builds what that base
releases (`asarrc` and `base` for every Observer board in MeshCore-lou-observer and MeshCore-lou-gdpr,
both × `scripts/boards-core.txt` in MeshCore-lou-core, with the combinations of `tools/board-images.txt`
for the boards in it),
or the combinations and boards named with `-c` and `-b`:

```sh
tools/lou-tool.sh build-matrix.sh -c asarrc -b Heltec_v3_repeater_observer_mqtt   # one image
tools/lou-tool.sh build-matrix.sh -n                                              # the plan, nothing built
```

Each image is `<env>-<mcu>-v1.18.0-lou-<nn>-<features>-<hash>.bin` and asks its channel for the
manifest `<env>-<features>.json` (`OTA_VARIANT`). The manifest must name the node's own variant
and features. An Observer `arrc` image also gets two alias manifests, `<env>-ar.json` and
`<env>-rc.json`, which offer it to the board's nodes on `ar` and `rc` ([ota.md](ota.md)).
`tools/check-build-matrix.sh` compares the plan with the base's `test/data/build-matrix-<base>.txt`.
The whole matrix runs in GitHub Actions, each base's `.github/workflows/fork-matrix.yml`, started by hand
with the base's ref and the revision: the host suites per combination, then one job per Observer
image and one per core board building its combinations in turn (126 jobs, 311 images at
lou-21: 33 Observer and 278 core; GitHub allows 256 jobs in a matrix, and each base has its own run, `tools/ci-plan.sh`),
then one artifact, `candidate-<revision>`, with every image, every Observer image's unsigned
manifest and its two aliases, and `SHA256SUMS`. It signs nothing and publishes nothing; the
release step on the release host does both. Every pull request into a base's `main` and every
push to it runs `.github/workflows/fork-pr.yml`: a compile of each combination on one ESP32 and
one nRF52 board, on core also every image of the boards in `tools/board-images.txt`, as a release builds them
(`tools/ci-pr-plan.sh`), and in the Observer bases the XIAO S3 WIO image built
as a release builds it, checked free of debug lines by `tools/check-quiet-image.sh`.
Every ESP32 image built is checked against the app slot of its own partition table
(`tools/check_app_slot.py`), and again by `release-candidate.sh`: PlatformIO's own
check does not count every section. Without any switch the image is the Observer repeater plus the fork's OTA channel.

## Tests per combination

`pio test -e native` runs every suite as an image with no feature switched on; `native_ar`,
`native_rc` and `native_arrc` run the features' suites and `test_fork_seams` with that
combination's switches on, so the
seams -- the feature token, which commands the plane admits -- are checked in the shape each
image has. `native_v2` runs `test_mqtt_v3` alone; `native_kiss_modem` is as before. The glue in
`examples/simple_repeater/` is not host-tested; a target compile of each combination is its
gate.

## Settings across combinations

Each feature keeps its settings in its own file, and a build without the feature neither
reads nor writes it:

| file | owner |
|---|---|
| `/autoreply` | auto-reply |
| `/mqttcontrol` | remote command |
| `/ota` | pull OTA, in every Observer image; read from `/mqttcontrol` until it is first written |

A node flashed from one combination to another therefore keeps every setting of a feature
it loses, and finds them again when it gets the feature back. There is one exception: an
Observer node that takes the full image over Wi-Fi from `ar`, `rc` or `base` finds auto-reply and
remote command, where it lacked them, switched off at the first start, once. Auto-scope, and every
feature after a flash over a cable, comes back as it was last saved. Only "on" is changed; the rest of the file
stays, the command key included ([ota.md](ota.md), `src/helpers/ForkArrival.h`).

### A power cut during a save

From lou-23 every settings file a feature owns (`/mqttcontrol`, `/autoreply`, `/ota`, `/filter`,
`/upkeep`, `/autoscope`, `/mccobs`) is saved in stages (`src/helpers/StagedFile.h`). Before, a save
rewrote the file in place, and on nRF52 the old file was removed before the new one was opened:
a power cut between the two left no file, and `/mqttcontrol` without its command key is a node
its owner can no longer reach.

A save now goes like this:

1. Write the new copy to `<file>.tmp`, followed by 8 bytes: a CRC-32, the length and a marker.
2. Read the copy back and check it.
3. Rename the old file to `<file>.bak`.
4. Rename `.tmp` to the file.
5. Remove `.bak`.

At boot, the node takes the first whole copy of the file, `.tmp` or `.bak`, in that order, and
puts it back under the file's name. A copy that fails its check is never used, so the node gets
the old settings or the new ones, never a mix of the two.

- **Settings from `.bak`:** these are one save older than the last. The command counter then
  moves forward by 50, so a command that the lost save had accepted cannot be accepted again.
  mccontrol's counters are seconds, so the owner notices nothing. `get cmd` ends with
  `settings from the backup (counter +50)`.
- **No whole copy at all:** `get cmd` ends with `settings lost (no whole copy)`, so the owner knows
  why remote control is off.
- **A file written by lou-22 or older** has no length and no CRC. The node reads it as it is,
  once, and writes it in the new form at the next save.
- **After a downgrade or a rollback to lou-22:** the settings still start at byte 0, and the 8
  bytes at the end come after every field lou-22 knows, so it reads the file as before. The one
  exception is `/autoscope`: lou-22 checks that file's exact length, refuses it, and the repeater
  then declares no region until it is set again.

Three files stay as they were: `/advstamp`, where losing it costs one early advert;
`/txbudget` and the OTA arrival marker, which are written just before a planned restart and read
once.

### A power cut under the file system (nRF52)

Staged files do not help when the file system itself does not open. On nRF52 the core erases flash
4 KB at a time and writes the page back for every small change, and both copies of the file system's
root lie in the first page. A power cut in between left a storage that did not open, and the core then
erases all of it: name, settings and the radio's key.

From lou-25 the nRF52840 images write each page of that storage to a spare place first and note it in a
log (`src/helpers/FlashJournal.h`). A page that was not finished is put back at the next start, before
the storage is opened. The spare place is the 20 KB below 0xD4000, at the end of the program's own area.
An image that reaches into it does without. The base's `platformio.ini` turns it on with
`LOU_FLASH_JOURNAL` and four `--wrap` lines in `[nrf52_base]`.

- The spare place is masked with the chip's own random numbers, page by page. It lies in the part of the
  flash that the bootloader shows as `CURRENT.UF2`, and would otherwise give the private key to whoever
  gets that file. The file still shows the rest of that area. On boards without a separate flash chip the
  contacts, the channels and the channels' keys are among it, as in stock MeshCore: do not share it.
- From lou-25 a companion looks for its own private key in the contacts' storage at each start and writes zeros over it
  (`src/helpers/OldKeyCopy.h`). An early firmware kept the key there, and a removed file's bytes stay in the flash.
- From lou-25 a copy of the key and the settings lies outside the storage, in the 8 KB below 0xCF000 (`src/helpers/SecondCopy.h`, turned on with
  `LOU_SECOND_COPY` and one more `--wrap` line). When the storage does not open, or holds files but no sound key, both are put back.
  Settings changed since the last start are not in it. `erase`, a factory reset and an empty storage take the copy with them: before a radio is given
  away, erase it with lou-25 or later, since older firmware's `erase` does not know the copy. It is masked for the chip like the spare place.
- A save takes about twice as long, because each page is written twice.
- The second file system, with contacts, channels and the channels' keys, is covered from lou-25 where it lies in the chip's own flash
  (from 0xD4000), with 20 KB of spare places of its own below 0xCD000. A list also keeps its old version until the new one is whole
  (`src/helpers/KeepOldFile.h`), on a separate chip too. Contacts lie in files of 50, saved one at a time, so a full list of 350 is
  covered too. After a power cut some of those files can be the new ones and some the old: a contact is then old or new, never lost.
- If the flash refuses to store the spare copy or its note (worn out, after the core's 20 tries), that one save
  goes through without protection.
- After a power cut, let this firmware start once before you flash an older one. The older one does not
  read the log, and if you later go back it would put an old page back. For contacts
  and channels, "this firmware" is lou-25 or later: older ones do not read their log.
- Both file systems share one page buffer in the core. A lock now keeps two tasks from changing it at
  the same time, a fault the core has by itself.
- Worn flash is not covered: a storage that does not open for another reason is still erased.

## Where the features attach

All feature code lives in files of its own; the repeater's `MyMesh` holds one `Fork` object
(`examples/simple_repeater/Fork.{h,cpp}`) and calls it from a few lines:

| hook | where in `MyMesh` | what the features do there |
|---|---|---|
| H1, H2 | `MyMesh.h`: `#include "Fork.h"`, `friend class Fork; Fork fork { *this };` | the object, with access to the mesh's own state |
| H3 | `MyMesh.h`: `searchChannelsByHash` and `onGroupDataRecv` forward to `fork` | auto-reply's channels and its answer to a test; without it, Mesh's defaults (no channel) |
| H4 | `begin()`, after the ACL is loaded: `fork.begin(_fs)` | each feature reads its settings file |
| H4a | `begin()`, right after the prefs load (Observer only): `fork.otaUpdateModeBoot()` | OTA update mode: on the boot an `ota update` asked for, the network link and the download only, then a restart ([ota.md](ota.md)) |
| H5 | `loop()`, after the radio: `fork.loop()` | the command queue, the ping, the automatic OTA check, the proof that marks a new image good |
| H6 | `handleCommand()`, after upstream's verbs: `else if (!fork.handleCommand(...))` | the features' CLI, before the common CLI |
| H7 | `begin()`, before `bridge->begin()`: `fork.attachBridge(bridge)` | with remote command: the control topics and the per-slot client ids |
| H8 | `onAnonDataRecv()`, first line of the anonymous-request branch: `if (fork.onAnonRequest(...)) return;` | the private test request (sub-type `0xF0`), answered on auto-reply's own path and slot |
| H9a (reserved) | `onControlDataRecv()`, first line: `if (fork.onControlData(packet)) return;` | auto-scope's request and reply (`as`); not written until auto-scope has code |
| H9b (reserved) | `createSelfAdvert()`, beside the advert data: `fork.decorateAdvert(...)` | auto-scope's fingerprint in `ADV_FEAT2`; not written until auto-scope has code |

H9 is reserved, not added: a hook line that calls nothing would be dead code in every image.
When auto-scope's repeater half is written (its plan, `meshcore-auto-scope/AUTO-SCOPE.md`,
A-03), the two lines go in in every base with `Fork::onControlData` and
`Fork::decorateAdvert` -- inline no-ops without `WITH_AUTO_SCOPE`, as the channel hooks are
without auto-reply -- and its code in `AutoScopeHooks.cpp`; its declaration in its own
`/autoscope` file, read in `Fork::begin`, and `region client-default` through
`Fork::handleCommand`, ahead of the common CLI's `region` parser (TODO 22a rulings 1, 19).

## Three bases, one copy of the shared code

The lou firmware is built on three bases, each its own repository with its own upstream
([README.md](README.md) has the table):

- [MeshCore-lou-core](https://github.com/sweden-mesh/MeshCore-lou-core): upstream MeshCore's
  `repeater-v*` release tags plus the lou hooks. The images without Wi-Fi and the companions.
- [MeshCore-lou-observer](https://github.com/sweden-mesh/MeshCore-lou-observer): agessaman's
  Observer (`observer-firmware`) plus the lou hooks. The Observer images.
- [MeshCore-lou-gdpr](https://github.com/sweden-mesh/MeshCore-lou-gdpr): the GDPR Observer's
  `gdpr-v*` release tags plus the same hooks as the Observer base.

The code they share (the helpers in `src/helpers/`, the host suites, the tools and these docs)
is in [lou-lib](https://github.com/sweden-mesh/lou-lib), once. A base pins a lou-lib tag in its
`platformio.ini`; only the hook lines in each base's own files, `build.sh`, the workflows and
the board lists differ. On core OTA compiles to nothing and the command plane builds mesh only;
their suites are ignored there and run in the Observer bases. A change to the shared code is
made in lou-lib, tagged, and reaches a base when that base moves its pin (lou-lib's README).

Up to lou-23 the core and Observer images were built from two branches of one repository,
MeshCore-lou (`fork/core` and `fork/observer`), kept in step by a copy script. Those branches
are frozen there, and the new core and Observer bases start from them, with their history.

### Auto-reply on core

A core image has no MQTT and so no `mqtt.iata`: no legacy `#test-<iata>` channel, and the node
answers on `#test-<region home>` (or `autoreply.region`) and stays silent until one is set; `get autoreply` shows `legacy on, inert: no MQTT`. From lou-22 an Observer image's reply on the legacy channel also names the region's channel, once in 24 hours per sender (`set autoreply.hint on|off`, default on; [autoreply.md](autoreply.md)).
Its replies are measured by the Observer nodes that hear them. Cost, measured on the core base
(static RAM / flash, `ar` against the same board with no feature):

| board | RAM | flash |
|---|---|---|
| RAK_4631_repeater (nRF52840) | 33 784 → 34 576 (+792 B) | 469 620 → 484 612 (+14 992 B of 815 104) |
| Heltec_t114_repeater (nRF52840) | 31 904 → 32 696 (+792 B) | 427 604 → 442 596 (+14 992 B) |

## The index a web page reads

Every release carries `firmware-index.json` (TODO 22a ruling 25): one row per image file --
board, base, features, MCU, version, file, URL, SHA-256, the form (`bin`, `merged`, `uf2`,
`zip`) and how to flash it, and for Observer images the manifest it asks for -- and `sig`, the
release key's Ed25519 signature over the rest as canonical JSON (keys sorted, no spaces,
ASCII). A page reads that one file and never parses an image name;
`tools/manifest.py verify-index` checks it. `release-candidate.sh` writes it, and beside it
`firmware-combinations.json`: the combinations each board has and what each leaves out
([release.md](release.md), "The list of combinations").
