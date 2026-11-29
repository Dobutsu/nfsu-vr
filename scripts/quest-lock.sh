#!/usr/bin/env bash
# The Quest is shared with the other VR port sessions (REPO, PEAK, Lethal Company, Wheel): one test at a time,
# under the lock they all use.
#   scripts/quest-lock.sh acquire "<what>" [<wait seconds, default 1800>]  -> waits until free, then takes it
#   scripts/quest-lock.sh release                                         -> after the game is closed and quest-off ran
#   scripts/quest-lock.sh status
# The lock is the directory below (mkdir is atomic); its owner file names the session. An owner file older than
# 30 minutes counts as stale.
set -euo pipefail

lock="$HOME/.quest-headset.lock"
me="nfsu-vr"

case "${1:-status}" in
    acquire)
        what="${2:-test}"; wait="${3:-1800}"; waited=0
        until mkdir "$lock" 2>/dev/null; do
            if [ -n "$(find "$lock/owner" -mmin +30 2>/dev/null)" ]; then
                echo "stale lock removed: $(cat "$lock/owner" 2>/dev/null)"
                rm -rf "$lock"
                continue
            fi
            [ "$waited" -ge "$wait" ] && { echo "headset busy: $(cat "$lock/owner" 2>/dev/null)" >&2; exit 1; }
            [ "$waited" = 0 ] && echo "headset busy, waiting: $(cat "$lock/owner" 2>/dev/null)"
            sleep 30; waited=$((waited + 30))
        done
        echo "$me $(date -u +%Y-%m-%dT%H:%M:%SZ) $what" > "$lock/owner"
        echo "headset taken"
        ;;
    release)
        if [ -d "$lock" ] && grep -q "^$me " "$lock/owner" 2>/dev/null; then rm -rf "$lock"; echo "headset released"; fi
        ;;
    status)
        [ -d "$lock" ] && cat "$lock/owner" 2>/dev/null || echo "free"
        ;;
esac
