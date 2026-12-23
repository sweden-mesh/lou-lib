# The lou firmware's documentation

These pages describe the lou firmware: MeshCore repeaters with auto-reply, signed remote
control, auto-scope, upkeep and, on the Observer boards, signed updates over Wi-Fi. They are the
one copy for all three bases. A page that is about one base only stays in that base (the
companion's pages are in MeshCore-lou-core's `docs/`).

To flash a node, use the [firmware page](https://sweden-mesh.github.io/firmware/). It picks the
right file for your board.

## The lineages

| repository | built on (upstream) | boards | images | updates |
|---|---|---|---|---|
| [MeshCore-lou-core](https://github.com/sweden-mesh/MeshCore-lou-core) | [MeshCore](https://github.com/meshcore-dev/MeshCore), its `repeater-v*` release tags (1.19.0 today) | 98 repeater boards (ESP32, nRF52, RP2040, STM32; the images have no Wi-Fi) and 90 companion boards | `asarrc` on 91 repeater boards, every combination that fits on the 3 ESP32-C3 and the 4 STM32WLE5 boards ([fork.md](fork.md)), `co` companions | no pull OTA: by cable, or Bluetooth DFU on nRF52 |
| [MeshCore-lou-observer](https://github.com/sweden-mesh/MeshCore-lou-observer) | [agessaman's MeshCore Observer](https://github.com/agessaman/MeshCore), branch `observer-firmware` | 34 ESP32 Observer repeater boards | `asarrc` | signed pull OTA over Wi-Fi from this repository's releases |
| [MeshCore-lou-gdpr](https://github.com/sweden-mesh/MeshCore-lou-gdpr) | [MeshCore-observer-gdpr](https://github.com/sweden-mesh/MeshCore-observer-gdpr), its `gdpr-v*` release tags | 36 ESP32 Observer repeater boards | `asarrc` | signed pull OTA over Wi-Fi from this repository's releases |
| [lou-lib](https://github.com/sweden-mesh/lou-lib) | none | none: built inside each base | none | none |

Board counts are the build plans' (`test/data/build-matrix-*.txt` in each base) at lou-24rc5.

**Where the releases are today.** Up to lou-23 every release was published in the old
repository, [MeshCore-lou](https://github.com/sweden-mesh/MeshCore-lou/releases), and every
Observer node in the field polls that repository for updates. It stays the field's channel
until the first release from the new repositories, which waits for the operator's go. From then
on each new release is published in its own repository, and MeshCore-lou gets pointer releases
that move the Observer nodes to MeshCore-lou-observer on their next update ([ota.md](ota.md),
"The channel"). The old branches there (`fork/core`, `fork/observer`) are frozen; old links to
them keep working.

## Pages

For a repeater owner:

- [quick-check-guide.md](quick-check-guide.md): setting up a repeater on a visit with a laptop and a USB cable, step by step.
- [fork-overview.md](fork-overview.md): what each feature does and the commands, in one place.
- [autoreply.md](autoreply.md): auto-reply, the regional test channel and private tests.
- [auto-scope-guide.md](auto-scope-guide.md): auto-scope, the region a repeater declares to companions.
- [mqtt-control.md](mqtt-control.md): signed remote control over MQTT and over the mesh, the relay and the alive message.
- [ota.md](ota.md): signed updates over Wi-Fi and the channel.
- [upkeep.md](upkeep.md): the battery cut-off, the radio watchdog and the advert limits.
- [filter.md](filter.md): the forwarding filter.

For someone who builds or changes the firmware:

- [fork.md](fork.md): the features, how they combine, how each image is built, and where they attach.
- [fork-contributing.md](fork-contributing.md): read before changing anything.
- [release.md](release.md): cutting a release in the three repositories, and the pointer releases in the old one.
- [auto_scope.md](auto_scope.md): auto-scope on the wire.
- [get-config.md](get-config.md): `get config`, the whole config in one answer (format 1), and its shared vectors.
- [lou-lib's README](../README.md): how to change shared code and move a base's pin.
