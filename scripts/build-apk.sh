#!/bin/bash
# build-apk.sh <armeabi-v7a|arm64-v8a> [extra gradle args] : signed release APK, everything on D:
set -euo pipefail
ABI="$1"; shift
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
ROOTW="D:/stremio-android-tv-autoplay"
if [ "$(basename "$ROOT" 2>/dev/null)" != "stremio-android-tv-autoplay" ]; then ROOTW="$(cygpath -m "$ROOT" 2>/dev/null || echo "$ROOT")"; fi
mkdir -p "$ROOT/.tmp" "$ROOT/toolchain/gradle-home" "$ROOT/toolchain/android-user"
# the APK's native libraries: the upstream prebuilt ones for this ABI, then the rebuilt core (libmain.so)
if [ ! -f "$ROOT/app/build/atv-$ABI/libmain.so" ]; then echo "missing app/build/atv-$ABI/libmain.so: run scripts/build-native.sh $([ "$ABI" = armeabi-v7a ] && echo armv7 || echo arm64) first" >&2; exit 2; fi
JNI="$ROOT/app/androidtv/app/src/main/jniLibs/$ABI"; mkdir -p "$JNI"
cp "$ROOT/toolchain/prebuilt-libs/lib/$ABI/"*.so "$JNI/"
cp "$ROOT/app/build/atv-$ABI/libmain.so" "$JNI/libmain.so"
export TMP="$ROOT/.tmp" TMPDIR="$ROOT/.tmp" TEMP="$ROOTW/.tmp"
# the project's own JDK/SDK when present (D: on Windows), else the machine's (GitHub Actions sets JAVA_HOME and ANDROID_HOME)
if [ -z "${JAVA_HOME:-}" ] && [ -d /d/jdk/jdk-17.0.21.1+2 ]; then export JAVA_HOME=/d/jdk/jdk-17.0.21.1+2; fi
if [ -d "$ROOT/toolchain/android-sdk" ]; then export ANDROID_HOME="$ROOTW/toolchain/android-sdk"; export ANDROID_SDK_ROOT="$ANDROID_HOME"; fi
export GRADLE_USER_HOME="$ROOTW/toolchain/gradle-home"
export ANDROID_USER_HOME="$ROOTW/toolchain/android-user"
export JAVA_TOOL_OPTIONS="-Djava.io.tmpdir=$ROOTW/.tmp"
export SB_ABI="$ABI"
export SB_KEY_PROPS="$ROOTW/toolchain/keys/keystore.properties"
GRADLE="${SB_GRADLE:-$ROOT/toolchain/gradle/gradle-8.11.1/bin/gradle}"
if [ ! -x "$GRADLE" ]; then GRADLE="$(command -v gradle 2>/dev/null || true)"; fi
if [ -z "$GRADLE" ]; then echo "gradle not found: expected $ROOT/toolchain/gradle/gradle-8.11.1/bin/gradle or gradle on PATH" >&2; exit 2; fi
cd "$ROOT/app/androidtv"
"$GRADLE" --no-daemon --console=plain "$@" :app:assembleRelease
