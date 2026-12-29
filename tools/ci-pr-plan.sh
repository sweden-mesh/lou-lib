#!/bin/bash
# What a pull request compiles (TODO 22 analysis ticket 24): the combinations this branch's
# base releases on one ESP32 board and one nRF52 board, as GitHub Actions matrix rows. An
# Observer board has one image from lou-21, the full one (arrc).
# The Observer has no nRF52 Observer env, so there the nRF52 builds are upstream's plain
# repeater, with auto-reply and with both features, remote command then mesh only.
# Each base also builds one image without the three features.
# Core adds the boards with the least flash to spare, every image tools/board-images.txt gives
# them, so a change that no longer fits is caught here and not in the release build (L24-79). One
# job builds all the images of such a board in turn.
#
#   tools/ci-pr-plan.sh      -> [{"env":"Heltec_v3_repeater_observer_mqtt","combo":"arrc"}, ...,
#                                {"env":"RAK_3x72_repeater","combo":"as ar rc asar asrc arrc"}, ...]
# Runs on the base LOU_BASE names, else the current directory.
set -euo pipefail
TOOLS="$(cd "$(dirname "$0")" && pwd)"
cd "${LOU_BASE:-.}"
if [ -f src/helpers/bridges/MQTTBridge.h ]; then
  rows="Heltec_v3_repeater_observer_mqtt arrc
Heltec_v3_repeater_observer_mqtt base
RAK_4631_repeater ar
RAK_4631_repeater arrc"
else
  rows="Heltec_v3_repeater ar
RAK_4631_repeater base
RAK_4631_repeater ar
RAK_4631_repeater arrc
$(python3 "$TOOLS/board_images.py" flags | awk '!($1 in c) {order[++n] = $1} {c[$1] = c[$1] " " $2}
                                                END {for (i = 1; i <= n; i++) print order[i] c[order[i]]}')"
fi
echo "$rows" | python3 -c '
import json, sys
print(json.dumps([dict(zip(("env", "combo"), l.strip().split(" ", 1))) for l in sys.stdin if l.strip()],
                 separators=(",", ":")))'
