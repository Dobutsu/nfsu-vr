#!/bin/bash
# Builds the official NFSU-VR Quest APK (v0.6.0-preview.1) with our SDL2: lg4ff HIDAPI driver for the
# Logitech G29 / G923 (PS/PC) and WingMan Formula Force GP, and the generic hidwheel driver for other HID
# wheels (patches/sdl2-g923-lg4ff.diff on SDL release-2.32.10, the official build's SDL), plus two smali
# changes: the importer also accepts one known default.xbe variant (patch_importer.py, classes4.dex) and SDL's
# HIDDeviceUSB opens HID devices without an interrupt OUT endpoint and can read report descriptors
# (patch_hid_usb.py, classes3.dex).
# Only lib/arm64-v8a/libSDL2.so, classes3.dex and classes4.dex change; every other APK entry stays
# byte-identical.
# Output: build/wheel/NFSU-VR-wheel.apk, signed with ~/.android/wheelvr-debug.keystore (not the official
# certificate: an installed official APK has to be uninstalled first, which removes its imported data).
# Run it through ~/orca/projects/mac-build-lock.sh.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
W="$ROOT/build/wheel"
TAG=v0.6.0-preview.1
APK_NAME="NFSU-VR-Quest3-$TAG.apk"
APK_SHA=34d8c0017c4415aeffc04a218771f0bcecc544d08655313c927dff9a026acd6c
SRC_APK="$ROOT/build/release/$APK_NAME"
SDL2="$W/SDL2"
SDL_REV=5d249570393f7a37e037abf22cd6012a4cc56a71
SDK="$HOME/Library/Android/sdk"
NDK="$SDK/ndk/29.0.14206865"
BT="$SDK/build-tools/35.0.0"
LLVM="$NDK/toolchains/llvm/prebuilt/darwin-x86_64/bin"
export JAVA_HOME=/opt/homebrew/opt/openjdk@17
export PATH="$JAVA_HOME/bin:$PATH"
KS="$HOME/.android/wheelvr-debug.keystore"
mkdir -p "$W" "$(dirname "$SRC_APK")"

echo "== official APK"
if [ ! -f "$SRC_APK" ]; then
  gh release download "$TAG" -R DR-89/nfsu-vr -p "$APK_NAME" -D "$(dirname "$SRC_APK")"
fi
echo "$APK_SHA  $SRC_APK" | shasum -a 256 -c - >/dev/null

echo "== SDL2 $SDL_REV + patches/sdl2-g923-lg4ff.diff"
if [ ! -d "$SDL2/.git" ]; then
  git clone -q --depth 1 --branch release-2.32.10 https://github.com/libsdl-org/SDL.git "$SDL2"
fi
[ "$(git -C "$SDL2" rev-parse HEAD)" = "$SDL_REV" ] || { echo "SDL2 revision mismatch" >&2; exit 1; }
# Reset to the release, then apply the current patch, so the build always matches the file in the repo
git -C "$SDL2" checkout -q -- . && git -C "$SDL2" clean -qfd -e build-android
git -C "$SDL2" apply "$ROOT/patches/sdl2-g923-lg4ff.diff"
# Configure every time: SDL's CMake lists source files when configuring, and the patch adds some
cmake -S "$SDL2" -B "$SDL2/build-android" -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$NDK/build/cmake/android.toolchain.cmake" \
  -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-30 -DANDROID_STL=c++_shared \
  -DCMAKE_BUILD_TYPE=RelWithDebInfo -DSDL_SHARED=ON -DSDL_STATIC=OFF -DSDL_TEST=OFF >/dev/null
cmake --build "$SDL2/build-android" > "$W/sdl-build.log" || { tail -40 "$W/sdl-build.log" >&2; exit 1; }
grep -E "warning: .*hidapi_(wheel|lg4ff)" "$W/sdl-build.log" >&2 || true
"$ROOT/tools/nfsu-wheel/test/run.sh"

echo "== decode APK and patch importer"
rm -rf "$W/apk"
apktool d -f -o "$W/apk" "$SRC_APK" >/dev/null
python3 "$ROOT/tools/nfsu-wheel/patch_importer.py" "$W/apk/smali_classes4/org/nfsu1/quest/GameDataImporter.smali"
python3 "$ROOT/tools/nfsu-wheel/patch_hid_usb.py" "$W/apk/smali_classes3/org/libsdl/app/HIDDeviceUSB.smali"

echo "== swap libSDL2.so, classes3.dex and classes4.dex"
# apktool rebuilds only to get the patched dex files; the original APK keeps everything else
apktool b -o "$W/apktool.apk" "$W/apk" >/dev/null
rm -rf "$W/stage" && mkdir -p "$W/stage/lib/arm64-v8a"
unzip -q -o "$W/apktool.apk" classes3.dex classes4.dex -d "$W/stage"
"$LLVM/llvm-strip" --strip-unneeded -o "$W/stage/lib/arm64-v8a/libSDL2.so" "$SDL2/build-android/libSDL2.so"
cp "$SRC_APK" "$W/unsigned.apk"
zip -q -d "$W/unsigned.apk" 'META-INF/*' classes3.dex classes4.dex lib/arm64-v8a/libSDL2.so
(cd "$W/stage" && zip -q -X "$W/unsigned.apk" classes3.dex classes4.dex && zip -q -X -0 "$W/unsigned.apk" lib/arm64-v8a/libSDL2.so)

echo "== align and sign"
rm -f "$W/aligned.apk"
"$BT/zipalign" -P 16 -f 4 "$W/unsigned.apk" "$W/aligned.apk"
"$BT/apksigner" sign --ks "$KS" --ks-pass pass:android --key-pass pass:android \
  --out "$W/NFSU-VR-wheel.apk" "$W/aligned.apk"
rm -f "$W/NFSU-VR-wheel.apk.idsig" "$W/unsigned.apk" "$W/aligned.apk" "$W/apktool.apk"
"$BT/apksigner" verify "$W/NFSU-VR-wheel.apk"
echo "OK -> $W/NFSU-VR-wheel.apk"
