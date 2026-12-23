# lou-lib

The shared code of the lou firmware: the helpers that
[MeshCore-lou-core](https://github.com/sweden-mesh/MeshCore-lou-core) and
[MeshCore-lou-observer](https://github.com/sweden-mesh/MeshCore-lou-observer) both use, kept here
once instead of copied between the two. It is a PlatformIO library named `lou`.

To flash a node, use the [firmware page](https://sweden-mesh.github.io/firmware/), not this
repository.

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

`src/helpers/` holds all 29 helpers of the fork's `src/helpers` list (`scripts/fork-files.txt`).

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
(`build-matrix.sh`, `check-build-matrix.sh`, `ci-plan.sh`, `ci-pr-plan.sh`), the image checks
(`verify_ota_channel.py`, `check-quiet-image.sh`), the upstream merge (`upstream-check.sh`), the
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
python3 tools/test_check_stack_frames.py
python3 tools/test_check_stack_chain.py
python3 tools/mcc3-vectors.py --check
python3 tools/malive-vectors.py --check
```

## License

MIT, as MeshCore. See `LICENSE`.
