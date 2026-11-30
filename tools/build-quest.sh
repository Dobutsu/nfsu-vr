#!/usr/bin/env bash
# macOS/Linux counterpart of tools/build-quest.ps1: Quest APK from gen/ (tools/regen.py game) and game/default.xbe.
#   tools/build-quest.sh [--jobs N] [--keystore <file>] [--sdl <libSDL2.so>]
# Needs: Android SDK (platform 35, build-tools 35.0.0), NDK 29.0.14206865, JDK 17, cmake, ninja, git, python3 venv
# in .venv with tools/requirements-recomp.txt. Gradle 8.11.1 is fetched into build/tools (AGP 8.7 rejects Gradle 9).
# --keystore re-signs the APK (store and key password "android"), so it can replace an install signed with that key.
# --sdl packs that libSDL2.so instead of the stock build, e.g. the G923 one from tools/nfsu-wheel/build.sh
# (build/wheel/SDL2/build-android/libSDL2.so, same SDL revision as quest/dependencies.json).
# Output: quest/app/build/outputs/apk/debug/app-debug.apk
set -euo pipefail

repo="$(cd "$(dirname "$0")/.." && pwd)"
jobs="$(sysctl -n hw.ncpu 2>/dev/null || nproc)"
keystore=""
sdl=""
while [ $# -gt 0 ]; do
    case "$1" in
        --jobs) jobs="$2"; shift 2 ;;
        --keystore) keystore="$2"; shift 2 ;;
        --sdl) sdl="$2"; shift 2 ;;
        *) echo "unknown option $1" >&2; exit 2 ;;
    esac
done

sdk="${ANDROID_HOME:-$HOME/Library/Android/sdk}"
ndk="${ANDROID_NDK_HOME:-$sdk/ndk/29.0.14206865}"
export JAVA_HOME="${JAVA_HOME:-/opt/homebrew/opt/openjdk@17}"
export ANDROID_HOME="$sdk"
host="$(ls "$ndk/toolchains/llvm/prebuilt" | head -1)"
ndkbin="$ndk/toolchains/llvm/prebuilt/$host/bin"
py="$repo/.venv/bin/python"

[ -f "$sdk/platforms/android-35/android.jar" ] || { echo "Android platform 35 missing in $sdk" >&2; exit 1; }
[ -x "$ndkbin/clang" ] || { echo "NDK not found at $ndk" >&2; exit 1; }
[ -x "$JAVA_HOME/bin/java" ] || { echo "JDK 17 not found at $JAVA_HOME" >&2; exit 1; }
[ -f "$repo/gen/recomp_funcs.h" ] || { echo "Run tools/regen.py game first." >&2; exit 1; }

echo "== VR timing hooks"
"$py" "$repo/tools/patch-vr-timing.py" "$repo/gen" "$repo/game/default.xbe" --fixtures "$repo/build/timing-audit"

echo "== dependencies"
"$py" - "$repo" <<'EOF'
import json, subprocess, sys
from pathlib import Path
repo = Path(sys.argv[1])
for name, dep in json.loads((repo / "quest/dependencies.json").read_text()).items():
    dest = repo / "build/deps" / name
    if not dest.exists():
        subprocess.run(["git", "clone", "--quiet", "--config", "core.autocrlf=false", "--depth", "1",
                        "--branch", dep["tag"], dep["url"], str(dest)], check=True)
    head = subprocess.run(["git", "-C", str(dest), "rev-parse", "HEAD"], capture_output=True, text=True, check=True)
    if head.stdout.strip() != dep["revision"]:
        sys.exit(f"Dependency revision mismatch: {dest}")
    if subprocess.run(["git", "-C", str(dest), "status", "--porcelain"], capture_output=True, text=True).stdout:
        sys.exit(f"Dependency checkout has changes: {dest}")
EOF

echo "== FFmpeg (quest)"
media="$repo/build/ffmpeg-quest"
mkdir -p "$media"
options=(--disable-everything
    --enable-decoder=eamad,h264,aac,mp3float,flac,pcm_s16le,pcm_s24le,pcm_s32le,pcm_u8,pcm_f32le
    --enable-demuxer=mp3,wav,flac,mov --enable-parser=mpegaudio,flac,h264,aac --enable-protocol=file
    --disable-avdevice --disable-avfilter --enable-swscale --disable-programs --disable-doc
    --disable-network --disable-pthreads --disable-debug --disable-autodetect --enable-static
    --disable-shared --enable-pic
    --enable-cross-compile --target-os=android --arch=aarch64
    "--cc=$ndkbin/clang --target=aarch64-linux-android30" "--cxx=$ndkbin/clang++ --target=aarch64-linux-android30"
    --host-cc=/usr/bin/cc "--ar=$ndkbin/llvm-ar" "--ranlib=$ndkbin/llvm-ranlib" "--nm=$ndkbin/llvm-nm"
    "--strip=$ndkbin/llvm-strip")
revision="$("$py" -c "import json,sys;print(json.load(open(sys.argv[1]))['FFmpeg']['revision'])" "$repo/quest/dependencies.json")"
recipe="posix 1 | $revision | $(tr -d '\n' < "$ndk/source.properties") | ${options[*]}"
if [ "$(cat "$media/media-build.txt" 2>/dev/null)" != "$recipe" ] || [ ! -f "$media/libswscale/libswscale.a" ]; then
    rm -f "$media/media-build.txt"
    # FFmpeg's out-of-tree build wants a relative source path; build/ffmpeg-quest/src -> build/deps/FFmpeg.
    ln -sfn ../deps/FFmpeg "$media/src"
    (cd "$media" && src/configure "${options[@]}" > configure.log 2>&1) ||
        { tail -12 "$media/configure.log"; echo "FFmpeg configure failed, see $media/ffbuild/config.log" >&2; exit 1; }
    (cd "$media" && make clean > clean.log 2>&1 && make -j"$jobs" > make.log 2>&1) ||
        { tail -15 "$media/make.log"; echo "FFmpeg build failed" >&2; exit 1; }
    echo "$recipe" > "$media/media-build.txt"
fi

echo "== native runtime"
build="$repo/build/quest-runtime"
cmake -S "$repo/quest/runtime" -B "$build" -G Ninja \
    "-DCMAKE_TOOLCHAIN_FILE=$ndk/build/cmake/android.toolchain.cmake" \
    -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-30 -DANDROID_STL=c++_shared \
    -DCMAKE_BUILD_TYPE=RelWithDebInfo -DNFSU2_ANDROID_GAME=ON > "$repo/build/quest-cmake.log"
cmake --build "$build" --target nfsu1_quest --parallel "$jobs"

jni="$repo/build/quest-jni/arm64-v8a"
mkdir -p "$jni"
cp "$build/libnfsu1_quest.so" "$jni/"
# Keep an unstripped copy for simpleperf/addr2line symbols.
cp "$build/libnfsu1_quest.so" "$repo/build/libnfsu1_quest.unstripped.so"
if [ -n "$sdl" ]; then
    [ -f "$sdl" ] || { echo "--sdl: $sdl not found" >&2; exit 1; }
    cp "$sdl" "$jni/libSDL2.so"
    echo "libSDL2.so from $sdl"
else
    cp "$build/SDL/libSDL2.so" "$jni/"
fi
cp "$build/openxr/src/loader/libopenxr_loader.so" "$jni/"
cp "$ndk/toolchains/llvm/prebuilt/$host/sysroot/usr/lib/aarch64-linux-android/libc++_shared.so" "$jni/"
"$ndkbin/llvm-strip" --strip-unneeded "$jni/libnfsu1_quest.so"
"$py" "$repo/tools/collect-runtime-notices.py" --ndk "$ndk"

echo "== APK"
gradle_version=8.11.1
gradle_home="$repo/build/tools/gradle-$gradle_version"
if [ ! -x "$gradle_home/bin/gradle" ]; then
    mkdir -p "$repo/build/tools"
    curl -sSfL "https://services.gradle.org/distributions/gradle-$gradle_version-bin.zip" -o "$repo/build/tools/gradle.zip"
    echo "f397b287023acdba1e9f6fc5ea72d22dd63669d59ed4a289a29b1a76eee151c6  $repo/build/tools/gradle.zip" | shasum -a 256 -c -
    (cd "$repo/build/tools" && unzip -q gradle.zip && rm gradle.zip)
fi
"$gradle_home/bin/gradle" -p "$repo/quest" assembleDebug --console=plain -q
apk="$repo/quest/app/build/outputs/apk/debug/app-debug.apk"
if [ -n "$keystore" ]; then
    "$sdk/build-tools/35.0.0/apksigner" sign --ks "$keystore" --ks-pass pass:android --key-pass pass:android "$apk"
    rm -f "$apk.idsig"
    "$sdk/build-tools/35.0.0/apksigner" verify "$apk"
fi
echo "APK: $apk"
