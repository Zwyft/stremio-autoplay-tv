#!/usr/bin/env bash
# release.sh [notes-file] : build both APKs for the version in app/pkg/appinfo.json and publish them on GitHub.
#   - 32-bit: stremio-autoplay-armv7-<ver>.apk  (+ stremio-autoplay-armv7.apk for the "latest" link)
#   - 64-bit: stremio-autoplay-arm64-<ver>.apk  (+ stremio-autoplay-arm64.apk for the "latest" link)
# The versioned files are the ones the app's own updater finds (SB_PKG_PREFIX in scripts/build-native.sh).
# Uses $GITHUB_TOKEN, or the stored git credential for github.com. Everything stays inside the project folder.
set -euo pipefail
WS="$(cd "$(dirname "$0")/.." && pwd)"
cd "$WS"
VER="$(python -c "import json,sys; print(json.load(open(sys.argv[1], encoding='utf-8'))['version'])" app/pkg/appinfo.json)"
echo "== Stremio Autoplay $VER"

bash scripts/build-native.sh armv7
bash scripts/build-native.sh arm64
OUT="app/androidtv/app/build/outputs/apk/release/app-release.apk"
mkdir -p dist
bash scripts/build-apk.sh armeabi-v7a
cp "$OUT" "dist/stremio-autoplay-armv7-$VER.apk"; cp "$OUT" dist/stremio-autoplay-armv7.apk
bash scripts/build-apk.sh arm64-v8a
cp "$OUT" "dist/stremio-autoplay-arm64-$VER.apk"; cp "$OUT" dist/stremio-autoplay-arm64.apk

if [ "${1:-}" != "" ]; then export SB_RELEASE_NOTES="$(cat "$1")"; fi
python scripts/github_release.py release "$VER" \
  "dist/stremio-autoplay-armv7-$VER.apk" "dist/stremio-autoplay-arm64-$VER.apk" \
  dist/stremio-autoplay-armv7.apk dist/stremio-autoplay-arm64.apk
