#!/bin/bash
# What a pull request compiles (TODO 22 analysis ticket 24): the combinations this branch's
# base releases on one ESP32 board and one nRF52 board, as GitHub Actions matrix rows. An
# Observer board has one image from lou-21, the full one (arrc).
# The Observer has no nRF52 Observer env, so there the nRF52 builds are upstream's plain
# repeater, with auto-reply and with both features, remote command then mesh only.
# Core adds the boards with the least flash to spare, in the images a release gives them, so a
# change that no longer fits is caught here and not in the release build (L24-79).
#
#   tools/ci-pr-plan.sh      -> [{"env":"Heltec_v3_repeater_observer_mqtt","combo":"arrc"}, ...]
# Runs on the base LOU_BASE names, else the current directory.
set -euo pipefail
cd "${LOU_BASE:-.}"
if [ -f src/helpers/bridges/MQTTBridge.h ]; then
  rows="Heltec_v3_repeater_observer_mqtt arrc
RAK_4631_repeater ar
RAK_4631_repeater arrc"
else
  rows="Heltec_v3_repeater ar
RAK_4631_repeater ar
RAK_4631_repeater arrc
Station_G2_repeater asarrc
Station_G2_logging_repeater asarrc
Station_G3_ESP32_repeater asarrc
Station_G3_ESP32_logging_repeater asarrc
RAK_3x72_repeater asar
RAK_3x72_repeater asrc
Tiny_Relay_repeater asar
Tiny_Relay_repeater asrc
wio-e5_repeater asar
wio-e5_repeater asrc
wio-e5-mini_repeater asar"
fi
echo "$rows" | python3 -c '
import json, sys
print(json.dumps([dict(zip(("env", "combo"), l.split())) for l in sys.stdin if l.strip()],
                 separators=(",", ":")))'
