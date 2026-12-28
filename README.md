<div align="center">

<img src="app/androidtv/app/src/main/res/mipmap-xxxhdpi/ic_launcher.png" width="112" alt="Stremio Autoplay icon">

<h1>Stremio Autoplay for Android TV</h1>

<p><strong>Press Play. The best stream starts by itself.</strong></p>

<p>A Stremio client for Android TV that scores every stream for your TV's screen,<br>
chip and internet line, then starts the best one.</p>

<p>
  <a href="https://github.com/Zwyft/stremio-autoplay-tv/releases/latest"><img src="https://img.shields.io/github/v/release/Zwyft/stremio-autoplay-tv?style=for-the-badge&label=release&color=5B4BE0" alt="Latest release"></a>
  <a href="app/LICENSE"><img src="https://img.shields.io/badge/license-GPL--3.0-5B4BE0?style=for-the-badge" alt="License: GPL-3.0"></a>
  <img src="https://img.shields.io/badge/Android%20TV-5.0%2B-5B4BE0?style=for-the-badge" alt="Android TV 5.0+">
</p>

<p>
  <a href="https://github.com/Zwyft/stremio-autoplay-tv/releases/latest/download/stremio-autoplay-armv7.apk"><img src="https://img.shields.io/badge/Download-32--bit%20APK-6C5CE7?style=for-the-badge&logo=android&logoColor=white" alt="Download 32-bit APK"></a>
  <a href="https://github.com/Zwyft/stremio-autoplay-tv/releases/latest/download/stremio-autoplay-arm64.apk"><img src="https://img.shields.io/badge/Download-64--bit%20APK-6C5CE7?style=for-the-badge&logo=android&logoColor=white" alt="Download 64-bit APK"></a>
</p>

</div>

## Download

Both links always point to the newest release. If one APK does not install on your TV, try the other.

| APK | For | Size |
| --- | --- | :---: |
| [`stremio-autoplay-armv7.apk`](https://github.com/Zwyft/stremio-autoplay-tv/releases/latest/download/stremio-autoplay-armv7.apk) | 32-bit TVs (`armeabi-v7a`) | ~19.5 MB |
| [`stremio-autoplay-arm64.apk`](https://github.com/Zwyft/stremio-autoplay-tv/releases/latest/download/stremio-autoplay-arm64.apk) | 64-bit TVs (`arm64-v8a`) | ~20.2 MB |

Both APKs have the same features and come from the same source. Only the native libraries differ (32-bit or 64-bit). The 64-bit build can play 4K when the TV panel and decoder support it. The 32-bit build is capped at 1080p.

All versions: **[Releases](https://github.com/Zwyft/stremio-autoplay-tv/releases)**

### Install

1. Download the APK on your TV. Use the Downloader app, or sideload it with `adb install -r`.
2. Allow installs from unknown apps when Android asks.
3. Open **Stremio Autoplay**. It installs beside the official Stremio app.

> **Package:** `app.stremioorigin.tv` · **Needs:** Android TV 5.0 or newer · **No account needed.** The first start installs Cinemeta (catalogs) and Torrentio (streams). Stremio sign-in is optional: **Settings › Sign in**.

## Features

- **One-press play** — Press Play on a movie or episode. The app fetches streams, ranks them and starts the best one. Hold **OK** to see the full list.
- **Built for your TV** — Reads the screen resolution, HDR support (HDR10, HLG, HDR10+, Dolby Vision), hardware decoders (H.264, HEVC, VP9, AV1), audio formats and RAM before it picks.
- **Smart ranking** — Skips fake, camera and hardcoded-subtitle copies. Skips codecs and bitrates the TV cannot play. Prefers the TV's own resolution, good sources, English audio and healthy seeds.
- **Knows your line speed** — Runs a speed test once on first start and only picks streams that fit.
- **Opens on Home** — No login, welcome tour or sign-in screen. Stremio account sync is optional.
- **Subtitles off by default** — Turn on any soft or embedded track from the player menu.
- **Live TV art** — Live channels show their own match cards, team crests and channel logos instead of the addon's shared badge.
- **Self-updates** — Checks GitHub Releases, verifies the SHA-256 checksum and installs the update over itself. Your data stays.
- **Small and English-only** — No translation packs. That saves about 6 MB.
- **Origin features stay** — Catalogs, Library, Continue Watching and the player controls are the same as Stremio Origin.

## How the stream pick works

When you press Play, the app reads your TV once and stores the result:

| Check | What the app reads |
| --- | --- |
| **Picture** | Panel resolution, HDR formats (HDR10, HLG, HDR10+, Dolby Vision), hardware decoders (H.264, HEVC 8/10-bit, VP9, AV1) |
| **Sound** | AAC, AC-3, E-AC-3, Atmos, DTS and TrueHD (DTS and TrueHD decode in the app's FFmpeg decoder) |
| **Power** | RAM, CPU cores, 64-bit or 32-bit |
| **Network** | Speed test once on first start (140 Mbps measured on a TCL G10) |

Then it picks the best stream:

- **Skips bad copies.** Camera copies (CAM, TS, HDTS, TeleSync, SCR, DVDSCR and others), junk and fakes, and copies with burned-in subtitles. Soft subtitles in the file are fine.
- **Skips what the TV cannot play.** Unsupported codecs (AV1, VP9, 10-bit HEVC, Hi10P), Dolby Vision-only files on non-DV TVs, and resolutions above the TV.
- **Skips files that are too heavy.** Each box has its own bitrate cap.
- **Ranks by picture.** The TV's own resolution comes first, then the source (Remux › BluRay › WEB › HDTV), then HDR/DV matching and an H.264 bonus on low-RAM boxes.
- **Ranks by audio and health.** English audio first, then special audio (DTS, TrueHD, Atmos) by what the TV takes, then seeds and a speed test with 60% headroom for torrents (15% for direct and debrid files).

<details>
<summary><strong>Full ranking rules</strong></summary>

- Skipped: camera copies (CAM, HDCAM, TS, HDTS, TeleSync, TeleCine, SCR, DVDSCR, pre-DVD, spaced variants) and junk/fakes (1xbet, telegram links, passwords, archives, fake, sample, ...).
- Skipped: copies with subtitles burned in (Hardcoded, HC, HCsub, ESub(s), KorSub, burned/burnt in, dub/double sub). Soft subtitles in the file are fine.
- Skipped: formats the TV cannot decode (AV1, VP9, HEVC, 10-bit HEVC, H.264, by hardware caps), 10-bit H.264 (Hi10P), Dolby Vision without an HDR base on a non-DV TV, and resolutions above the TV.
- Skipped: files whose average bitrate is too heavy for the box. 32-bit / low RAM: 12 Mbps at 1080p, 6 at 720p, no 4K. 2 GB+ RAM: 80 Mbps at 4K, 35 at 1080p, 12 at 720p.
- Picture first: resolution tier (the TV's own resolution first), source (Remux › BluRay › WEB › HDTV), HDR/DV matching (SDR TV: HDR copies scored -60, DV-only skipped; DV TV: DV +30, HDR +20), H.264 bonus on low-RAM boxes.
- Then English audio first (English-only releases over multi-audio, other languages only last), special audio (DTS/TrueHD/Atmos) by what the TV takes, healthy sources (seeds ≥ 8, more seeds higher), and the line speed check with 60% headroom for torrents and 15% for direct/debrid files.
- Speed test: 3 workers × 3.5 MB pieces, 4.5 s total, run once on first start.

</details>

## Updates

The app updates itself from GitHub Releases. There is no separate update server.

- It asks GitHub for the newest release about 8 seconds after start, then every 6 hours while open.
- It downloads only the APK for your TV's processor and checks the SHA-256 from the release.
- A new release shows an **Update available** pill beside Settings, a dot on Settings, and an **Install version** row under **Settings › About**. **Check for updates** is there too.
- Press **Install**: the APK downloads and the system installer asks you to confirm. The update installs over the old version and keeps your account, addons and settings.
- If the TV has not allowed installs for this app yet, the app opens the **Install unknown apps** list once. Turn Stremio Autoplay on, go back, and the download starts by itself.
- Builds from `1.2.2-autoplay` and newer have this updater. An older install (for example `1.2.1-autoplay`) needs one manual sideload of a newer APK.

## Good to know

- **Optional accounts.** Sign in to Stremio (Settings › Sign in) to sync your library and addons. Add Real-Debrid or another debrid service inside Torrentio for direct links. Trakt is under Settings › Trakt.
- **Torrents need peers.** Torrentio torrents need peers and an ISP that allows BitTorrent.
- **Current source version:** `1.2.3-autoplay` (versionCode 10204).

## Build from source

Paths assume the repo is at `D:\stremio-android-tv-autoplay`.

```bash
export TMP=/d/stremio-android-tv-autoplay/.tmp TMPDIR=$TMP TEMP='D:\stremio-android-tv-autoplay\.tmp'
bash scripts/build-native.sh armv7        # -> app/build/atv-armeabi-v7a/libmain.so
bash scripts/build-native.sh arm64        # -> app/build/atv-arm64-v8a/libmain.so
bash scripts/build-apk.sh armeabi-v7a     # copies libs into jniLibs, -> app/androidtv/app/build/outputs/apk/release/app-release.apk
bash scripts/build-apk.sh arm64-v8a
bash scripts/release.sh notes.txt         # both ABIs + GitHub Release
```

The release step needs the signing key in `toolchain/keys` and a GitHub token. Repository layout, the list of changes from Origin, test results and the verified devices are in **[DEVELOPMENT.md](DEVELOPMENT.md)**.

## Credits and license

Stremio Autoplay is a fork of [stremio-origin/androidtv](https://github.com/stremio-origin/androidtv) v1.2.1, licensed under GPL-3.0. It is built from the open Stremio sources (`Stremio/stremio-core`, `Stremio/stremio-addon-sdk`) and the origin Android TV client. The official Stremio TV app is closed source and has no public GitHub repo.

Stremio is a trademark of its owner. This project is independent and is not affiliated with, endorsed by or sponsored by Stremio.

Licensed under **[GPL-3.0](app/LICENSE)**.
