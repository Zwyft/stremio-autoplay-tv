#!/usr/bin/env bash
# Build libmain.so (the modified Stremio Origin native core) for one Android TV ABI.
# Windows/MSYS2-adapted version of app/tools/build.sh (atv-arm64 / atv-armv7 targets).
# Everything stays inside D:\stremio-android-tv-autoplay.
#   scripts/build-native.sh armv7|arm64 [--clean]
set -euo pipefail

WS="$(cd "$(dirname "$0")/.." && pwd)"
APP="$WS/app"
TOOL="$WS/toolchain"
NDK="$TOOL/android-ndk"
INC="$TOOL/src/include"
# host tools: Git Bash on Windows (.exe, windows-x86_64) or Linux (GitHub Actions)
case "$(uname -s)" in
  MINGW*|MSYS*|CYGWIN*) SB_HOST=windows-x86_64; SB_EXE=.exe ;;
  *) SB_HOST=linux-x86_64; SB_EXE= ;;
esac
NBIN="$NDK/toolchains/llvm/prebuilt/$SB_HOST/bin"
if [ -n "${PYTHON:-}" ]; then PY="$PYTHON"; elif command -v python >/dev/null 2>&1; then PY=python; else PY=python3; fi

TARGET="${1:-}"
CLEAN=0
for a in "${@:2}"; do [ "$a" = "--clean" ] && CLEAN=1; done
case "$TARGET" in
  armv7) ABI=armeabi-v7a; TRIPLE=armv7a-linux-androideabi21; PLAT=androidtv; PKGPRE='stremio-autoplay-armv7-' ;;
  arm64) ABI=arm64-v8a;   TRIPLE=aarch64-linux-android21;  PLAT=androidtv; PKGPRE='stremio-autoplay-arm64-' ;;
  *) echo "usage: $0 armv7|arm64 [--clean]" >&2; exit 2 ;;
esac

export TMP="$WS/.tmp" TMPDIR="$WS/.tmp"
if [ "$SB_HOST" = windows-x86_64 ]; then export TEMP='D:\stremio-android-tv-autoplay\.tmp'; else export TEMP="$WS/.tmp"; fi
mkdir -p "$WS/.tmp"
cd "$APP"

B="build/atv-$ABI"
mkdir -p "$B/tp" "$B/obj" "$B/deps/lib"
if [ "$CLEAN" = 1 ]; then rm -rf "$B/tp" "$B/obj"; mkdir -p "$B/tp" "$B/obj"; fi

# The prebuilt SDL2/curl libraries come from the upstream v1.2.1 APK (same ABI).
for f in libSDL2.so libcurl.so; do
  [ -f "$B/deps/lib/$f" ] || cp "$TOOL/prebuilt-libs/lib/$ABI/$f" "$B/deps/lib/$f"
done

CC="$NBIN/clang$SB_EXE --target=$TRIPLE -fPIC"
CXX="$NBIN/clang++$SB_EXE --target=$TRIPLE -fPIC"
AR="$NBIN/llvm-ar$SB_EXE"
STRIP="$NBIN/llvm-strip$SB_EXE"
NM="$NBIN/llvm-nm$SB_EXE"
OPT="-O2 -fno-strict-aliasing -ffunction-sections -fdata-sections -gline-tables-only"
APPID="app.stremioorigin.tv"
TP=third_party
# this fork's updates come from its own GitHub releases: the asset name is <PKGPRE><x.y.z>.apk (armv7 or arm64)
TFLAGS="-DSB_ANDROIDTV=1 -DSTBI_NEON -D_FILE_OFFSET_BITS=64 -I$INC -include src/platform/androidtv/compat.h -DSB_REPO=\"androidtv\" -DSB_UPD_REPO=\"Zwyft/stremio-autoplay-tv\" -DSB_PKG_PREFIX=\"$PKGPRE\" -DSB_PKG_SUFFIX=\".apk\""
LIBS="-L$B/deps/lib -lSDL2 -lGLESv2 -lEGL -llog -landroid -lz -lm -ldl -static-libstdc++"
CFLAGS="$OPT -std=c11 -D_GNU_SOURCE -DSB_APP_ID=\"$APPID\" -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers $TFLAGS -Isrc -I$TP/freetype/include -I$TP/harfbuzz/src -I$TP/fribidi/lib -I$TP/config/fribidi -I$TP/cjson -I$TP/stb -I$TP/qrcodegen -I$TP/webp -I$TP/crypto -I$TP/libass"

# ---- keys headers -------------------------------------------------------------------------
"$PY" "$WS/scripts/gen-keys.py" "$B/sbkeys.h"
CFLAGS="$CFLAGS -I$B"

# ---- third-party --------------------------------------------------------------------------
if [ ! -f "$B/tp/libtp.a" ]; then
  echo "== third-party ($ABI)"
  TPQ="-w $OPT"
  FT="-DFT2_BUILD_LIBRARY -DFT_CONFIG_MODULES_H=<ftmodule-sb.h> -I$TP/config -I$TP/freetype/include"
  for f in base/ftbase base/ftinit base/ftsystem base/ftdebug base/ftbitmap base/ftglyph base/ftmm base/ftbbox base/ftsynth base/ftstroke \
           gzip/ftgzip truetype/truetype sfnt/sfnt smooth/smooth autofit/autofit psnames/psnames pshinter/pshinter cff/cff psaux/psaux; do
    $CC $TPQ $FT -c "$TP/freetype/src/$f.c" -o "$B/tp/ft_$(basename "$f").o"
  done
  echo "  harfbuzz..."
  $CXX -w $OPT -std=c++11 -fno-exceptions -fno-rtti -DHAVE_FREETYPE=1 -DHAVE_PTHREAD=1 -I$TP/freetype/include -I$TP/harfbuzz/src \
    -c "$TP/harfbuzz/src/harfbuzz.cc" -o "$B/tp/harfbuzz.o"
  for f in "$TP"/fribidi/lib/fribidi*.c; do
    $CC $TPQ -DHAVE_CONFIG_H -I$TP/config/fribidi -I$TP/fribidi/lib -c "$f" -o "$B/tp/fb_$(basename "${f%.c}").o"
  done
  $CC $TPQ -c "$TP/cjson/cJSON.c" -o "$B/tp/cJSON.o"
  $CC $TPQ -c "$TP/qrcodegen/qrcodegen.c" -o "$B/tp/qrcodegen.o"
  for f in "$TP"/webp/src/dec/*.c "$TP"/webp/src/dsp/*.c "$TP"/webp/src/utils/*.c; do
    case "$(basename "$f")" in *enc*|*writer*|*quant_levels_utils*|*_sse*|*_msa*|*_mips*) continue;; esac
    $CC $TPQ -DWEBP_REDUCE_CSP -I$TP/webp -c "$f" -o "$B/tp/webp_$(basename "${f%.c}").o"
  done
  $AR rcs "$B/tp/libtp.a" "$B"/tp/*.o
fi

if [ ! -f "$B/tp/libass.a" ]; then
  echo "== libass ($ABI)"; mkdir -p "$B/tp/ass"
  for f in "$TP"/libass/libass/*.c "$TP"/libass/libass/c/*.c; do
    $CC -w $OPT -std=gnu11 -DHAVE_CONFIG_H -I$TP/config/libass -I$TP/libass/libass -I$TP/freetype/include -I$TP/harfbuzz/src -I$TP/fribidi/lib -I$TP/config/fribidi \
      -c "$f" -o "$B/tp/ass/$(basename "${f%.c}").o"
  done
  $CC -w $OPT -DFT2_BUILD_LIBRARY -DFT_CONFIG_MODULES_H="<ftmodule-sb.h>" -I$TP/config -I$TP/freetype/include -c "$TP/freetype/src/base/fttype1.c" -o "$B/tp/ass/ft_fttype1.o"
  $AR rcs "$B/tp/libass.a" "$B"/tp/ass/*.o
fi

# ---- the app ------------------------------------------------------------------------------
echo "== app ($ABI)"
OBJS=()
for f in "$TP"/crypto/*.c; do
  o="$B/tp/crypto_$(basename "${f%.c}").o"; if [ ! -f "$o" ] || [ "$f" -nt "$o" ]; then $CC -w $OPT -I$TP/crypto -c "$f" -o "$o"; fi; OBJS+=("$o")
done
NEWEST_H=""
for h in $(find src -name '*.h'); do
  if [ -f "build/atv-arm64-v8a/obj/.appid" ] || [ -f "build/atv-armeabi-v7a/obj/.appid" ]; then :; fi
done
for f in "$APP"/src/core/*.c "$APP"/src/ui/*.c "$APP"/src/screens/*.c "$APP"/src/platform/$PLAT/*.c "$APP"/src/main.c; do
  [ -f "$f" ] || continue
  rel="${f#$APP/}"
  o="$B/obj/$(echo "$rel" | tr / _).o"
  need=0
  if [ ! -f "$o" ] || [ "$f" -nt "$o" ] || [ -n "$(find src -name '*.h' -newer "$o" | head -1)" ] || [ "$B/sbkeys.h" -nt "$o" ] || [ "$B/sbxk.h" -nt "$o" ]; then need=1; fi
  if [ "$need" = 1 ]; then $CC $CFLAGS -c "$f" -o "$o"; fi
  OBJS+=("$o")
done

$CXX --target=$TRIPLE $OPT -shared -Wl,--gc-sections -Wl,-z,max-page-size=16384 -Wl,-soname,libmain.so -o "$B/libmain.dbg.so" "${OBJS[@]}" "$B/tp/libass.a" "$B/tp/libtp.a" $LIBS
"$NM" -D -u --format=just-symbols "$B/libmain.dbg.so" | grep -q "^plat_\|^video_" && { echo "missing platform calls:"; "$NM" -D -u --format=just-symbols "$B/libmain.dbg.so" | grep "^plat_\|^video_"; exit 1; } || true
# build id (matches tools/build.sh: SBBUILDID:<32 hex> placeholder filled from the file hash)
"$PY" -c 'import hashlib,sys; p=sys.argv[1]; d=bytearray(open(p,"rb").read()); i=d.find(b"SBBUILDID:"+b"."*32)
if i>=0: d[i+10:i+42]=hashlib.sha256(bytes(d)).hexdigest()[:32].encode(); open(p,"wb").write(d)' "$B/libmain.dbg.so"
"$STRIP" --strip-all -o "$B/libmain.so" "$B/libmain.dbg.so"
ls -l "$B/libmain.so" | awk '{printf "%s  %.1f MB\n", $NF, $5/1048576}'
