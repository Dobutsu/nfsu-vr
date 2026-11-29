# NFSU VR (Dobutsu fork): notes for Claude

This is Dobutsu's fork of DR-89/nfsu-vr. The root `CLAUDE.md` belongs to the upstream authors: its build
knowledge is useful, but its local paths and its commit rules do not apply here. The rules below win where they differ.

## Goals

1. Logitech G923 (PS/PC version) wired to Quest 3: steering, pedals, buttons, force feedback. Status and plan in
   `FORK.md`. The driver and library live in the Wheel VR project (`~/orca/projects/Wheel VR`, library
   `external/lg4ff-hid` = github.com/Dobutsu/lg4ff-hid); fix driver bugs there first, then copy here.
2. Further Quest 3 work on the port as the user asks.

## Git

- Remotes: `origin` = Dobutsu/nfsu-vr (our fork, push here), `upstream` = DR-89/nfsu-vr.
- Commits as `Dobutsu <39274204+Dobutsu@users.noreply.github.com>` (set in the local git config).
- Commit and push after each verified feature. Anything meant for upstream goes on a branch cut from
  `upstream/main` (no fork-only files such as `.claude/`, `FORK.md`, `scripts/quest-*.sh`, `tools/nfsu-wheel/`,
  `patches/`). Show a PR to the user before opening it. Open PR: DR-89/nfsu-vr#2 from `usb-racing-wheel`.
- Public text (PRs, issues) claims only what was actually tested.
- Never commit game data (`game/`, `default.xbe`, ISO), generated C (`gen/`), or APKs.

## Headset

- The Quest is shared: `scripts/quest-lock.sh acquire "<what>"` before any install or run, `release` after.
- When the headset is not needed (also during builds): `scripts/quest-off.sh`.
- Never install a build on the headset without an explicit request.
- Package id `org.nfsu1.quest`. adb: `~/Library/Android/sdk/platform-tools/adb` (not on PATH).
  USB serial 2G0YC1ZF8P03FC, Wi-Fi 192.168.1.16:5555 (after a reboot run `adb tcpip 5555` over USB). The single
  USB-C port is taken by the wheel, so with the wheel attached use Wi-Fi adb.

## Builds

- Heavy builds (NDK, Gradle, regen of the game C) only through
  `~/orca/projects/mac-build-lock.sh run "nfsu-vr: <what>" -- <command>`.
- Wheel APK: `tools/nfsu-wheel/build.sh` (official v0.6.0 + our libSDL2 + importer patch).
- On this Mac: JDK 17 at `/opt/homebrew/opt/openjdk@17`, Android SDK at `~/Library/Android/sdk`, NDK 29.0.14206865.
