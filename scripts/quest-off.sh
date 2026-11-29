#!/usr/bin/env bash
# After testing (and during long builds): close the game and put the headset to sleep. Asleep it stays on adb;
# a switched-off headset needs the power button and a slow boot. Set ANDROID_SERIAL when an emulator also runs.
#   scripts/quest-off.sh
set -euo pipefail

adb="${ADB:-$HOME/Library/Android/sdk/platform-tools/adb}"
"$adb" get-state >/dev/null 2>&1 || { echo "no headset connected"; exit 0; }
"$adb" shell am force-stop org.nfsu1.quest || true
"$adb" shell input keyevent KEYCODE_SLEEP
echo "game closed, headset asleep"
