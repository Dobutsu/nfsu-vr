#!/bin/bash
# Unattended Quick Race measurement on Quest 3 (debuggable build, nobody wearing the headset).
#   tools/quest-perf/race.sh <run|prof|trace|cap> <tag> ['EXTRA_ENV=1\nOTHER=2']
#   run   : log windows, cockpit 40 s then next camera 40 s (<tag>-cockpit.txt, <tag>-chase.txt, screenshots)
#   prof  : simpleperf of the whole app + top -H per camera (<tag>-<cam>.data)
#   trace : ovrgpuprofiler -t render-stage trace per camera
#   cap   : per-pass GPU CSV (NFSU2_VR_GPU_PROFILE=2 + files/gpu-passes.start) per camera
# Env: PKG (org.nfsu1.quest), OUT (build/perf-runs), GAS=1 (hold throttle), ADB,
#      MENU = file with the pad sequence from boot to the race start (default: NFSU1 Quick Race below),
#      SETTINGS = vr-settings.ini to restore before the run (camera choice is saved there).
# Then: python3 tools/quest-perf/sum.py OUT/<tag>-cockpit.txt OUT/<tag>-chase.txt
# Lock the headset first (scripts/quest-lock.sh acquire), run scripts/quest-off.sh after.
set -u
A=${ADB:-$HOME/Library/Android/sdk/platform-tools/adb}; P=${PKG:-org.nfsu1.quest}
MODE=$1; T=$2; EXTRA="${3:-}"; GAS=${GAS:-1}; S=${OUT:-build/perf-runs}; mkdir -p "$S"
pad(){ $A shell "run-as $P sh -c 'echo $1 > files/padcmd'"; }
w(){ perl -e "select(undef,undef,undef,$1)"; }
lines(){ $A shell run-as $P cat files/nfsu2.log | wc -l | tr -d ' '; }
tail_log(){ $A shell run-as $P cat files/nfsu2.log | sed -n "$1,\$p"; }
menu_nfsu1(){ # boot -> Quick Race Circuit, default car, Auto: start x3, a x6, start, a, load, a, a
  w 25; pad start:300; w 8; pad start:300; w 8; pad start:300; w 6
  for i in 1 2 3 4 5 6; do pad a:200; w 4; done
  pad start:300; w 5; pad a:200; w 35; pad a:200; w 4; pad a:200; w 6; }
$A shell am force-stop $P
if [ -n "${SETTINGS:-}" ]; then $A push "$SETTINGS" /data/local/tmp/vr-settings.ini >/dev/null &&
  $A shell run-as $P cp /data/local/tmp/vr-settings.ini files/vr-settings.ini; fi
prof=1; [ "$MODE" = cap ] && prof=2
printf "RECOMP_PAD_CMD=padcmd\nNFSU2_VR_GPU_PROFILE=$prof\n$EXTRA\n" > "$S/env-$T.txt"
$A push "$S/env-$T.txt" /data/local/tmp/quest-env.txt >/dev/null && $A shell run-as $P cp /data/local/tmp/quest-env.txt files/quest-env.txt
$A shell input keyevent KEYCODE_WAKEUP
$A shell am broadcast -a com.oculus.vrpowermanager.prox_close >/dev/null
$A shell setprop debug.oculus.guardian_pause 1
[ "$MODE" = trace ] && $A shell ovrgpuprofiler -e $P >/dev/null 2>&1   # must be before the app starts
$A shell am start -n $P/.QuestActivity >/dev/null
if [ -n "${MENU:-}" ]; then . "$MENU"; else menu_nfsu1; fi
$A exec-out screencap -p > "$S/$T-race0.png"
[ "$GAS" = 1 ] && pad rt:150000; w 20
measure(){ # $1 camera name
  case $MODE in
  run)   n=$(lines); w 40; tail_log $n > "$S/$T-$1.txt" ;;
  prof)  w 15; pid=$($A shell pidof $P | tr -d '\r'); $A shell top -H -b -n 3 -d 2 -p $pid > "$S/$T-$1-top.txt"; n=$(lines)
         $A shell simpleperf record --app $P -e cpu-clock -f 2000 --duration 8 --call-graph fp -o /data/local/tmp/$T-$1.data > "$S/$T-$1-rec.txt" 2>&1
         $A pull /data/local/tmp/$T-$1.data "$S/" >/dev/null 2>&1; tail_log $n > "$S/$T-$1.txt" ;;
  trace) w 20; n=$(lines); $A shell ovrgpuprofiler -t 0.3 > "$S/$T-$1-trace.txt" 2>&1; w 10; tail_log $n > "$S/$T-$1.txt" ;;
  cap)   w 40; $A shell "run-as $P sh -c 'rm -f files/gpu-passes.csv; echo > files/gpu-passes.start'"; w 12
         $A shell run-as $P cat files/gpu-passes.csv > "$S/$T-$1.csv" ;;
  esac
  $A exec-out screencap -p > "$S/$T-$1.png"; }
measure cockpit
pad white:200; w 3; [ "$GAS" = 1 ] && pad rt:150000; w 5
measure chase
[ "$MODE" = trace ] && $A shell ovrgpuprofiler -d >/dev/null 2>&1
$A shell run-as $P cat files/nfsu2.log > "$S/$T-full.txt"
$A shell am force-stop $P
$A shell "run-as $P rm -f files/quest-env.txt files/padcmd"
[ "$MODE" = run ] && python3 "$(dirname "$0")/sum.py" "$S/$T-cockpit.txt" "$S/$T-chase.txt"
