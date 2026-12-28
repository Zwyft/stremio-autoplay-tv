# Stremio Autoplay for Android TV

A fork of [stremio-origin/androidtv](https://github.com/stremio-origin/androidtv) v1.2.1 (GPL-3.0) that picks and
starts the best stream for the TV by itself. Built from the official Stremio core/addon sources that are open
(`Stremio/stremio-core`, `Stremio/stremio-addon-sdk`, plus the origin Android TV client; the official Stremio TV app
is closed source and has no open GitHub repo).

## Download (GitHub Releases)

All versions: **<https://github.com/Zwyft/stremio-autoplay-tv/releases>**

| APK | For | Direct link (always the newest version) |
| --- | --- | --- |
| `stremio-autoplay-armv7.apk` (~19.5 MB) | 32-bit TVs (TCL G10, Android 14, 1.8 GB RAM) | <https://github.com/Zwyft/stremio-autoplay-tv/releases/latest/download/stremio-autoplay-armv7.apk> |
| `stremio-autoplay-arm64.apk` (~20.2 MB) | 64-bit TVs (4K / HDR / Dolby Vision) | <https://github.com/Zwyft/stremio-autoplay-tv/releases/latest/download/stremio-autoplay-arm64.apk> |

- **Both APKs have the same overhaul.** They are built from the same source tree (same C core, same Java code, same
  defaults and fixes). The only differences: the native libraries inside are `armeabi-v7a` (32-bit) or `arm64-v8a`
  (64-bit), and at run time the TV probe allows 4K only on a 64-bit box with a 4K panel and a 4K decoder. The 32-bit
  APK is capped at 1080p (`lowRam`); everything else (auto-pick, ranking, subtitles off, live TV art, updates) is
  the same.
- Package: `app.stremioorigin.tv` (installs beside official Stremio `com.stremio.one`), label **Stremio Autoplay**.
  Current version: `1.2.3-autoplay` (versionCode 10204); `1.2.2-autoplay` was the first release with the GitHub
  updater.
- Each release has the versioned files the app's updater looks for
  (`stremio-autoplay-armv7-<version>.apk`, `stremio-autoplay-arm64-<version>.apk`) and the two fixed-name copies
  used by the "latest" links above.
- Signed with the key in `toolchain/keys/autoplay.jks` (kept out of git). Keep that key: every update must be
  signed with the same key.

## Updates (in the app)

- On start (about 8 s in) and every 6 hours while open, the app asks GitHub for the newest release of this
  repository (`api.github.com/repos/Zwyft/stremio-autoplay-tv/releases`).
- Only assets named `stremio-autoplay-armv7-<x.y.z>.apk` (32-bit build) or `stremio-autoplay-arm64-<x.y.z>.apk`
  (64-bit build) are considered, so each TV gets its own ABI. The SHA-256 from the GitHub release asset is checked.
- New version found: an "Update available <version>" pill appears beside the Settings icon in the top bar, a dot
  shows on Settings, and Settings > About gets an **Install version <version>** row. **Check for updates** is in
  Settings > About too.
- Press Install: the APK is downloaded from GitHub, its SHA-256 checked, then the system package installer asks to
  confirm the update. If the TV has not allowed installs for this app yet, the app opens the "Install unknown apps"
  list once; switch Stremio Autoplay on, go back, and the download starts by itself. The app is signed with the
  same key as the installed version, so the update installs over it and keeps all data (account, addons, settings).
- To publish a new version: edit `version` in `app/pkg/appinfo.json` (for example `1.2.4`), commit, then run
  `bash scripts/release.sh notes.txt`. It builds both APKs and uploads them to a new GitHub Release `v1.2.4`.

## What it does now

- **Starts on Home with no account.** First run installs two default addons from `assets/default_addons.json`:
  Cinemeta (catalogs, titles) and Torrentio (streams). No login, welcome tour or sign-in screen on start;
  Settings > Sign in (or Log out) is the optional Stremio account sync.
- **Pick and play the best stream (on by default).** Press Play on a movie/episode: streams are fetched, scored
  for this TV, and the best one starts. Hold OK on Play to see the full list (origin behaviour).
- **TV probe** (`MainActivity.caps()` → `SB_TVCAPS` → `TvCaps`): current screen output and tallest panel mode,
  HDR10 / HLG / HDR10+ / Dolby Vision (display + decoder), hardware decoders for H.264, HEVC 8/10-bit, VP9, AV1,
  audio (AAC, AC-3, E-AC-3, Atmos, DTS/TrueHD via the app's FFmpeg decoder), RAM, cores.
  `maxRes` is 2160 only when the panel offers 2160 lines, a hardware decoder does 3840x2160, and the box is 64-bit
  with at least 2 GB RAM. A 32-bit or under-2-GB box is capped at 1080p (`lowRam`).
- **Ranking rules** (`src/core/best.c`):
  - skipped: camera copies (CAM, HDCAM, TS, HDTS, TeleSync, TeleCine, SCR, DVDSCR, pre-DVD, spaced variants) and
    junk/fakes (1xbet, telegram links, passwords, archives, fake, sample, ...);
  - skipped: copies with subtitles burned in (Hardcoded, HC, HCsub, ESub(s), KorSub, burned/burnt in, dub/double sub);
    soft subtitles in the file are fine;
  - skipped: formats this TV cannot decode (AV1/VP9/HEVC/10-bit HEVC/H.264 by hardware caps), 10-bit H.264 (Hi10P),
    Dolby Vision without an HDR base on a non-DV TV, resolutions above the TV;
  - skipped: files whose average bitrate is too heavy for the box (32-bit / low RAM: 12 Mbps at 1080p, 6 at 720p,
    4K out; 2 GB+: 80 Mbps at 4K, 35 at 1080p, 12 at 720p);
  - picture first: resolution tier (TV's own resolution first), source (Remux > BluRay > WEB > HDTV), HDR/DV
    matching (SDR TV: HDR copies scored -60, DV-only skipped; DV TV: DV +30, HDR +20), H.264 bonus on low-RAM boxes;
  - then English audio first (English-only releases over multi-audio, other languages only last), special audio
    (DTS/TrueHD/Atmos) by what the TV takes; healthy sources (seeds, >= 8, more seeds higher); a torrent must fit
    the measured line speed with 60% headroom, direct/debrid files 15%.
  - Speed test: 3 workers × 3.5 MB pieces, 4.5 s total, run once on first start (140 Mbps measured on the TCL G10).
- **English only**: i18n forced to `en`, no dictionaries loaded (all `assets/i18n` JSON removed, ~6 MB saved);
  the Language page is gone. English text is built into the code.
- **Subtitles off by default**: default `subsLang` is empty, `want_sub()` returns empty; the player's subtitle
  menu still turns any soft/embedded track on and off. No subtitle auto-pick unless the user sets a default language.
- **Updates from GitHub Releases** (see above): `SB_UPD_REPO` = `Zwyft/stremio-autoplay-tv`; assets by ABI;
  SHA-256 check; system installer; no upstream Origin update server, no crash relay.
- **Live TV channel art**: live channels show their own picture (the catalog item's `poster`: match cards, team
  crests, TV channel logo cards) in the Home Live TV row, the All channels page, the hero/preview box and the player's
  loading art, instead of the addon's shared logo. Nuvio Live Sports sets `logo` to its own Luffy badge on every
  item; a logo shared by 4 or more different channels is treated as the addon's badge and ignored for live art
  (`live_logo_shared()` in `src/core/live.c`, poster-first art in `livehub.c`, `board.c`, `widgets.c`, `livewall.c`,
  `player.c`, `sb_logo_of()` in `stremio.c`). The Home Live TV row also refreshes itself when the live catalogs
  finish loading after Home was built.
- Catalogs, Library, Continue Watching and the player controls are the origin app's own.

## Verified

- Pure C scoring test `app/tests/best/autoplay_test.c` (built with NDK clang for armeabi-v7a, run on the TCL G10):
  34 checks, 0 failed. Covers camera/junk/hardcoded skips, codec skips, bitrate cap, DV-only skip, SDR-vs-HDR,
  4K HDR/DV pick, English-only preference, seeds, heavy-file skip.
- Real Torrentio answer (500 streams) through `app/tests/best/realpick_test.c` with the TV's own caps:
  42 of 500 streams usable; pick = 1080p BluRay x265 SDR, 9.3 GB, 29 seeds (fits 140 Mbps with headroom).
- Native `libmain.so` rebuilt from the modified C core for both ABIs (`scripts/build-native.sh`), linked with the
  upstream prebuilt libs (SDL2 2.30.12, curl 8.11.1, sbengine, sbdts, sbprev, ffmpegJNI). `scripts/build-apk.sh`
  copies `toolchain/prebuilt-libs/lib/<abi>/*.so` and the rebuilt `libmain.so` into
  `app/androidtv/app/src/main/jniLibs/<abi>/` before Gradle runs.
- APKs: `aapt2 dump badging` (label, package, single ABI), `apksigner verify` (v1+v2, signer CN=Stremio Autoplay).
- On the TCL G10 (192.168.4.33:5555): `adb install -r` succeeded, `primaryCpuAbi=armeabi-v7a`;
  launched: Home built, `[caps] maxRes=1080 ... lowRam=1 ... ramMb=1864 ... panelRes=2160`, speed 140 Mbps.
  Settings showed "Play the best stream automatically" ON, "Set for 140 Mbps", no Language page. The user's
  account addons synced (9), and the user played a title: a 1080p HEVC direct (Premiumize) stream, picture
  running after 2.7 s.
- Live TV art (TCL G10): Home's Live TV row, All channels (8720 channels, 47 catalogs) and the hero/preview box
  show per-channel match cards and channel logo cards (e.g. ABC 7 Chicago, A&E, FOX, CBS, NBA match cards) instead
  of the Luffy badge; the player's loading art showed the A&E channel card while tuning. The Nuvio sport replay
  catalog covers ("Football Replays" etc.) still use the addon's own sport posters (Luffy with the sport's name)
  because that is the poster the addon supplies for those entries.
- In-app update from GitHub Releases (TCL G10): see the latest note below.

## Not verified / needs you

- No movie or show was played by me on either TV (per request). Real playback (stream start, buffering, subtitles
  toggle, controls) is tested by the user, not here.
- The 64-bit APK (`stremio-autoplay-arm64.apk`) has not been installed anywhere yet (the other TV is not reachable
  from here). Sideload it on the 64-bit 4K TV; it updates itself from the same GitHub releases from then on.
- The TV that still runs `1.2.1-autoplay` must get `1.2.2-autoplay` (or newer) once by sideload/Downloader; only
  builds from 1.2.2 on have the GitHub updater.
- Accounts/keys: none needed. Optional: Stremio sign-in (Settings > Sign in) to sync library/addons; Real-Debrid
  (or another debrid) inside Torrentio for direct links (Torrentio setting on the addon's own page/config URL);
  Trakt under Settings > Trakt. Torrentio torrents need peers and an ISP that allows BitTorrent.
- The upstream G10 firmware reports HDR types and a Dolby Vision decoder, so the probe marks it HDR/DV-capable
  (at 1080p). On a true SDR 1080p TV the same code scores SDR copies first and skips DV-only ones.

## Rebuild (all on D:)

```bash
export TMP=/d/stremio-android-tv-autoplay/.tmp TMPDIR=$TMP TEMP='D:\stremio-android-tv-autoplay\.tmp'
bash scripts/build-native.sh armv7        # -> app/build/atv-armeabi-v7a/libmain.so
bash scripts/build-native.sh arm64        # -> app/build/atv-arm64-v8a/libmain.so
bash scripts/build-apk.sh armeabi-v7a     # copies libs into jniLibs, -> app/androidtv/app/build/outputs/apk/release/app-release.apk
bash scripts/build-apk.sh arm64-v8a
bash scripts/release.sh notes.txt         # both ABIs + GitHub Release (needs the key in toolchain/keys and a GitHub token)
```

Repository layout: `app/` is the Stremio Origin Android TV source with this fork's changes (C core in `app/src`,
Java in `app/androidtv/app/src/main/java`, `app/pkg/appinfo.json` holds the version), `app/tests/best/` holds the
scoring tests, `scripts/` the build and release scripts, `toolchain/src` and `toolchain/prebuilt-libs` the headers
and prebuilt upstream libraries needed for the native build. Not in git: the Android SDK/NDK and Gradle
(`toolchain/android-*`, `toolchain/gradle*`), the signing key (`toolchain/keys/autoplay.jks`), build output, and
the APKs (they live on GitHub Releases).
