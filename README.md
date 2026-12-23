# lou-lib

The shared code of the lou firmware: the helpers, host suites, tools and docs that
[MeshCore-lou-core](https://github.com/sweden-mesh/MeshCore-lou-core),
[MeshCore-lou-observer](https://github.com/sweden-mesh/MeshCore-lou-observer) and
[MeshCore-lou-gdpr](https://github.com/sweden-mesh/MeshCore-lou-gdpr) all use, kept here
once instead of copied between them. It is a PlatformIO library named `lou`.

To flash a node, use the [firmware page](https://sweden-mesh.github.io/firmware/), not this
repository. This repository makes no releases and no images; the bases do.

## The four repositories

| repository | what it is | built on |
|---|---|---|
| [MeshCore-lou-core](https://github.com/sweden-mesh/MeshCore-lou-core) | repeaters without Wi-Fi and the companions; no pull OTA | MeshCore's `repeater-v*` tags |
| [MeshCore-lou-observer](https://github.com/sweden-mesh/MeshCore-lou-observer) | the Observer repeaters, with signed pull OTA | agessaman's Observer, `observer-firmware` |
| [MeshCore-lou-gdpr](https://github.com/sweden-mesh/MeshCore-lou-gdpr) | the same on the GDPR Observer | MeshCore-observer-gdpr's `gdpr-v*` tags |
| lou-lib (this one) | the shared code, tests, tools and [docs](docs/README.md) | nothing |

The lou documentation is in [docs/](docs/README.md): what each feature does, how to set up a
repeater, remote control, OTA and the channels, and how the images are built. The old
repository, [MeshCore-lou](https://github.com/sweden-mesh/MeshCore-lou), still holds every
release up to lou-23 and is the update channel of the nodes in the field until the first
release from the new repositories ([docs/README.md](docs/README.md)).

## It cannot be built on its own

The helpers include headers of the firmware they are built into (`MeshCore.h`,
`helpers/IdentityStore.h`, `helpers/RtcBackup.h`), and they are compiled with that firmware's
flags. `library.json` puts the base's `src/` on the include path (`-I $PROJECT_SRC_DIR`, which
PlatformIO expands to the building project's source folder, wherever the library sits: a
`symlink://` checkout, `.pio/libdeps/` or a git URL). So the library is only ever built inside a
base, and its tests run there too.

`#include <helpers/...>` finds a helper whether it lives here or in the base, so no caller
names this library.

## How a base uses it

In the base's `platformio.ini`, in `[arduino_base]`, which every board env inherits:

```ini
[lou]
lib = https://github.com/sweden-mesh/lou-lib.git#lou-24

[arduino_base]
lib_deps =
  lou = ${lou.lib}
  ...
```

The tag is the pin: a change here reaches a base only when that base moves its pin. For work on
both at once, point it at a local checkout in the base's git-ignored `platformio.local.ini`:

```ini
[lou]
lib = symlink://../lou-lib
```

`library.json`'s version is the tag's in semver: `lou-<nn>` is `0.<nn>.0`, `lou-<nn>rc<n>` is
`0.<nn>.0-rc<n>`, `lou-<nn>.<k>` is `0.<nn>.<k>`.

Name the library in `lib_deps`. PlatformIO's dependency finder does not follow headers under
`examples/`, so a companion build that reaches a helper only through
`examples/companion_radio/MyMesh.h` stops at the include if it is left out.

Tags are `lou-<nn>` and `lou-<nn>rc<n>`, the same numbers as the firmware releases, and
`lou-<nn>.<k>` for a fix between two.

## What is here, and what stays in each base

`src/helpers/` holds all 31 helpers of the fork's `src/helpers` list (`scripts/fork-files.txt`).

Helpers that differ between the bases stay in each base. Today that list is empty: on
MeshCore-lou-core `4a4f6768` and MeshCore-lou-observer `aade183b`, `scripts/fork-check.sh` finds
every fork file the same on both. (`MQTTObserverValidation.h` and `OtaUpdateMode.h` differed at
lou-23rc2.) A helper that comes to differ moves back into each base, and a quoted include of it
here becomes `<helpers/...>`.

## Tests

`test/` holds the fork's host suites (`test/test_*/`), the stub `test/stubs/Arduino.h` and the
files they read (`test/data/`). Like the helpers, they only run inside a base: each base's
`tools/lou-tests.sh` copies them into its own `test/`, where they are git-ignored, and then the
base's native envs run them with its own suites:

```sh
tools/lou-tests.sh && pio test -e native -e native_ar ...
```

The envs' `test_filter` and `test_ignore` lines name the suites as before. A suite that writes a
file (`test_mqtt_control` writes `test/data/command-verdicts*.txt`) writes the base's copy;
copy it back here to change it.

## Tools

`tools/` holds the fork's scripts, once: the release manifests and their signing
(`manifest.py`, `release-candidate.sh`, `check-release-candidate.sh`), the pointer set for the
old channel (`manifest.py pointer`, against `old-channel-manifests.txt`), the build plan
(`build-matrix.sh`, `check-build-matrix.sh`, `ci-plan.sh`, `ci-pr-plan.sh`), the images of the boards
the full image does not fit (`board-images.txt`, `board_images.py`), the image checks
(`verify_ota_channel.py`, `check_app_slot.py`, `check-quiet-image.sh`), the upstream merge (`upstream-check.sh`), the
stack checkers (`check_stack_frames.py`, `check_stack_chain.py`, `stack-allowlist.txt`), the
vector generators (`mcc3-vectors.py`, `malive-vectors.py`) and the tests of them.

A base runs them through its `tools/lou-tool.sh`, which finds the lou-lib the base pins (as
`lou-tests.sh` does) and runs the tool with `LOU_BASE` set to the base:

```sh
tools/lou-tool.sh build-matrix.sh -n          # in a base: what this base would build
tools/lou-tool.sh release-candidate.sh -c <candidate> -t <tag>
python3 tools/manifest.py pointer <signed Observer release> <out> <release-pubkey-hex> [--online]
```

A tool that works on a base (the build plan, `check_stack_frames.py`'s `--fork-files`) reads it
from `LOU_BASE`, else the current directory; the base's own lists stay there
(`scripts/boards-core.txt`, `scripts/boards-companion.txt`, `test/data/build-matrix-*.txt`). The
rest work on this checkout alone, and their tests run here:

```sh
python3 tools/test_manifest.py            # needs pycryptodome
python3 tools/test_board_images.py        # needs pycryptodome
python3 tools/test_check_stack_frames.py
python3 tools/test_check_stack_chain.py
python3 tools/mcc3-vectors.py --check
python3 tools/malive-vectors.py --check
```

## Changing shared code

1. Check out lou-lib next to the bases, with branch `main` of each base, and point each base at
   it in its git-ignored `platformio.local.ini` (`[lou]` / `lib = symlink://../lou-lib`).
2. Change the helper, suite or tool here. A helper is a header (or a `.cpp`) under
   `src/helpers/`; its suite is under `test/`. Follow
   [docs/fork-contributing.md](docs/fork-contributing.md).
3. In each base: `tools/lou-tests.sh`, then that base's native envs (the list is in its
   `.github/workflows/run-unit-tests.yml`), and a build of one board per combination it touches
   (`tools/lou-tool.sh build-matrix.sh -c <combination> -b <env>`).
4. Push a branch here. CI (`.github/workflows/ci.yml`) runs the tools' tests and, for each base
   at the commit `ci.yml` names, the host suites and one ESP32 and one nRF52 build with this
   branch in place of the pin. When a base's `main` moves, move that commit in `ci.yml` too.
5. When it is on `main`, tag it (`lou-<nn>rc<n>`, `lou-<nn>` or `lou-<nn>.<k>`, annotated) with
   `library.json`'s version moved to match.

## Moving a base's pin

In the base, change the tag in `[lou] lib = https://github.com/sweden-mesh/lou-lib.git#<tag>` in
`platformio.ini`, on a branch. Its CI
(`run-unit-tests.yml`, `fork-pr.yml`) then fetches that tag fresh. Merge when it is green. A
change here reaches no image until a base has moved its pin.

## License

MIT, as MeshCore. See `LICENSE`.
