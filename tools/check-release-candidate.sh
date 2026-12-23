#!/bin/bash
# Checks tools/release-candidate.sh on a small made-up candidate, with a throwaway key and no
# upload (L22-X37): a core image and a companion image (lou-22's `<env>-<version>-<hash>`, no MCU
# or features), and a companion image of another revision; and an Observer image baked for one
# repository's OTA channel, released to it and to another (L24-33).
#
#   tools/check-release-candidate.sh
#
# - the companion images are files of the release, and not rows of firmware-index.json;
# - the index lists exactly the repeater images;
# - a companion image of another revision is refused, as any image is;
# - an ESP32 image larger than the app slot of its own partition table is refused (L24-79);
# - a board of tools/board-images.txt without one of its images is refused, and the signed list of
#   combinations is among the release's files (L24-81);
# - a relative -k key path is resolved against the caller's working directory (L24-68);
# - an Observer image is released to the repository whose channel it carries, and refused for
#   another one (Observer and gdpr images have the same names).
# Works in .pio/check-release-candidate of the base ($LOU_BASE, else this lou-lib checkout;
# git ignores .pio in both); needs python with pycryptodome
# (PYTHON=..., as release-candidate.sh).
set -euo pipefail
TOOLS="$(cd "$(dirname "$0")" && pwd)"
PY="${PYTHON:-python3}"
W="${LOU_BASE:-$TOOLS/..}/.pio/check-release-candidate"
rm -rf "$W"
mkdir -p "$W/cand"
"$PY" "$TOOLS/manifest.py" --keygen "$W/test.key" >/dev/null
CORE=Xiao_nrf52_repeater-nrf52840-v1.19.0-lou-99rc-asarrc-0123456.zip
COMP=Heltec_v3_companion_radio_ble-v1.19.0-lou-99rc-0123456.bin
COMPM=Heltec_v3_companion_radio_ble-v1.19.0-lou-99rc-0123456-merged.bin
make_candidate() {
  rm -rf "$W/cand" "$W/out"; mkdir -p "$W/cand"
  (cd "$W/cand" && for f in "$@"; do printf '%s' "$f" > "$f"; done && sha256sum -- * > SHA256SUMS)
}
# A merged ESP32 image: a partition table with one app slot of 1 310 720 bytes, and an app of $2 bytes.
make_merged() {
  "$PY" -c 'import struct, sys
table = b"\xaa\x50" + struct.pack("<BBII", 0, 16, 0x10000, 0x140000) + bytes(20)
open(sys.argv[1], "wb").write((b"\xff" * 0x8000 + table).ljust(0x10000, b"\xff") + b"\xe9" * int(sys.argv[2]))' "$W/cand/$1" "$2"
  (cd "$W/cand" && rm SHA256SUMS && sha256sum -- * > SHA256SUMS)
}
run() {   # [repository], default the Observer one
  PYTHON="$PY" bash "$TOOLS/release-candidate.sh" -c "$W/cand" -t v1.19.0-lou-99rc -k "$W/test.key" -o "$W/out" \
    -r "${1:-sweden-mesh/MeshCore-lou-observer}" 2>&1
}
fails=0
bad() { echo "FAIL: $*"; fails=$((fails + 1)); }

make_candidate "$CORE" "$COMP" "$COMPM"
make_merged "$COMPM" 1310720
out=$(run) || bad "a candidate with a companion image was refused: $out"
for f in "$CORE" "$COMP" "$COMPM"; do
  [ -f "$W/out/$f" ] || bad "$f is not among the release's files"
done
rows=$("$PY" -c 'import json,sys; print(" ".join(sorted(r["file"] for r in json.load(open(sys.argv[1]))["images"])))' "$W/out/firmware-index.json" 2>/dev/null || true)
[ "$rows" = "$CORE" ] || bad "firmware-index.json lists '$rows', not only the repeater image"

make_merged "$COMPM" 1310721
rm -rf "$W/out"
if out=$(run); then bad "an image one byte over its app slot was accepted"; fi
echo "$out" | grep -q "does not fit its app slot" || bad "the refusal of a too large image does not say why: $out"

# A board asarrc does not fit has all its images, or there is no release.
split=()
for c in $("$PY" "$TOOLS/board_images.py" flags | awk '$1 == "wio-e5_repeater" {print $2}'); do
  split+=("wio-e5_repeater-stm32wle5jc-v1.19.0-lou-99rc-$c-0123456.bin")
done
make_candidate "$CORE" "${split[@]}"
out=$(run) || bad "a split board with all its images was refused: $out"
rows=$("$PY" -c 'import json,sys; print(len(json.load(open(sys.argv[1]))["images"]))' "$W/out/firmware-combinations.json" 2>/dev/null || true)
[ "$rows" = $((${#split[@]} + 1)) ] || bad "firmware-combinations.json has '$rows' rows for ${#split[@]} images and one more"
grep -q firmware-combinations.json "$W/out/SHA256SUMS" || bad "firmware-combinations.json is not in SHA256SUMS"
make_candidate "$CORE" "${split[@]:1}"
rm -rf "$W/out"
if out=$(run); then bad "a split board without one of its images was accepted"; fi
echo "$out" | grep -q "does not have the images it should" || bad "the refusal of a missing image does not say why: $out"

# A relative -k is the caller's: the script works inside the candidate, so it must not move.
make_candidate "$CORE"
out=$(cd "$W" && PYTHON="$PY" bash "$TOOLS/release-candidate.sh" -c cand -t v1.19.0-lou-99rc -k test.key -o "$W/out" \
  -r sweden-mesh/MeshCore-lou-observer 2>&1) || bad "a relative -k key path was refused: $out"
[ -f "$W/out/firmware-index.json" ] || bad "a relative -k key path left no signed index"

make_candidate "$CORE" "Heltec_v3_companion_radio_ble-v1.19.0-lou-98rc-0123456.bin"
if out=$(run); then bad "a companion image of another revision was accepted"; fi

OBS=Heltec_v3_repeater_observer_mqtt-esp32s3-v1.19.0-lou-99rc-ar-0123456.bin
make_candidate "$CORE"
prod=https://github.com/sweden-mesh/MeshCore-lou-observer/releases/latest/download
printf '%s\nota-base-native:%s\0ota-base-stable:%s\0ota-base-dev:%s\0' "$("$PY" "$TOOLS/manifest.py" --pubkey "$W/test.key")" \
  "$prod" "$prod" https://github.com/sweden-mesh/MeshCore-lou-observer/releases/download/beta > "$W/cand/$OBS"
: > "$W/no.partsig"
"$PY" "$TOOLS/manifest.py" unsigned "$W/cand/$OBS" Heltec_v3_repeater_observer_mqtt-ar ar "$(basename "${OBS#Heltec_v3_repeater_observer_mqtt-}" .bin)" \
  v1.19.0 0 "$W/no.partsig" "$W/cand/Heltec_v3_repeater_observer_mqtt-ar.unsigned.json" >/dev/null
(cd "$W/cand" && rm SHA256SUMS && sha256sum -- * > SHA256SUMS)
out=$(run) || bad "an Observer image was refused by the repository whose channel it carries: $out"
grep -q "lou-observer/releases/download/v1.19.0-lou-99rc/$OBS" "$W/out/Heltec_v3_repeater_observer_mqtt-ar.json" 2>/dev/null \
  || bad "the manifest does not name the image in the Observer repository"
rm -rf "$W/out"
if out=$(run sweden-mesh/MeshCore-lou-gdpr); then bad "an Observer image was released to the gdpr repository"; fi
echo "$out" | grep -q "baked for another OTA channel than sweden-mesh/MeshCore-lou-gdpr's" \
  || bad "the refusal does not say why: $out"
[ ! -e "$W/out" ] || bad "a refused release left $W/out"

[ "$fails" = 0 ] || exit 1
echo "release-candidate.sh: companion images are release files, not index rows; another revision's is refused;"
echo "  a split board without one of its images is refused;"
echo "  an Observer image goes to the repository whose channel it carries and is refused by another"
