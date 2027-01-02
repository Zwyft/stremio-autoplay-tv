<div align="center">

<img src="app/androidtv/app/src/main/res/mipmap-xxxhdpi/ic_launcher.png" width="104" alt="Stremio Autoplay icon">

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

## Screenshots

<p align="center">
  <img src="docs/screens/home.jpg" width="860" alt="Home screen of Stremio Autoplay: hero, Continue Watching and the Live TV row with channel art">
  <br>
  <sub><b>Home</b> — hero, Continue Watching and the Live TV row</sub>
</p>

<p align="center">
  <img src="docs/screens/streams.jpg" width="860" alt="Stream list for Jumanji: Open World, with the Best fit for this TV row on top">
  <br>
  <sub><b>Best fit for this TV</b> — hold OK on Play in a movie or show to open the stream list</sub>
</p>

<p align="center">
  <img src="docs/screens/live.jpg" width="860" alt="All channels page: each live channel shows its own match card, team crest or channel logo">
  <br>
  <sub><b>Live TV art</b> — each channel shows its own match card, crest or logo</sub>
</p>

## Download

| APK | For | Size |
| --- | --- | :---: |
| [`stremio-autoplay-armv7.apk`](https://github.com/Zwyft/stremio-autoplay-tv/releases/latest/download/stremio-autoplay-armv7.apk) | 32-bit TVs (`armeabi-v7a`) | ~19.5 MB |
| [`stremio-autoplay-arm64.apk`](https://github.com/Zwyft/stremio-autoplay-tv/releases/latest/download/stremio-autoplay-arm64.apk) | 64-bit TVs (`arm64-v8a`) | ~20.2 MB |

**Same app, two builds.** Both APKs come from the same source and have the same features. The 64-bit build can play 4K when the TV panel and decoder support it; the 32-bit build is capped at 1080p. If one APK does not install, try the other. Links always point to the newest [release](https://github.com/Zwyft/stremio-autoplay-tv/releases).

**Install:** download the APK on your TV (Downloader app, or `adb install -r`) → allow installs from unknown apps → open **Stremio Autoplay**. It installs beside official Stremio.

> **Package** `app.stremioorigin.tv` · **Needs** Android TV 5.0+ · **No account needed.** First start installs Cinemeta (catalogs) and Torrentio (streams). Stremio sign-in is optional: **Settings › Account** (sign in, or log out there).

## Features

| | |
| --- | --- |
| **One-press play** — Press Play; the app ranks streams and starts the best. Hold **OK** on Play to see the stream list, with the best fit on top. | **Built for your TV** — Reads resolution, HDR (HDR10, HLG, HDR10+, Dolby Vision), codecs (H.264, HEVC, VP9, AV1), audio and RAM. |
| **Smart ranking** — Skips fake, camera, hardcoded-subtitle and too-heavy copies. Prefers your TV's resolution, English audio and healthy seeds. | **Knows your line speed** — Runs a speed test once on first start and only picks streams that fit. |
| **Opens on Home** — No login, tour or sign-in screen. Stremio account sync is optional. | **Subtitles off by default** — Turn on any soft or embedded track from the player menu. |
| **Live TV art** — Live channels show their own match cards, crests and logos, not the addon's shared badge. | **Self-updates** — Checks the SHA-256 and installs the GitHub release over itself. Your data stays. |
| **Small, English-only** — No translation packs, about 6 MB saved. | **Origin stays** — Catalogs, Library, Continue Watching and the player controls are Stremio Origin's own. |
| **Free IPTV (iptv-org)** — Live TV shows the free channels of iptv-org, served from your GMKtec box at home, or from GitHub on any other network, as one cached copy: US first, English, dead streams dropped, refreshed daily. **Settings › Live TV** has the source switch and the countries (US on by default), applied at once. | **TV guide** — While a channel plays, press Left or Right for the controls and choose **TV Guide**. In the Live TV hub the **blue** key opens it. It shows the US guides cached with the playlist: the iptv-org guide, plus the channels it lacks from iptv-epg.org (one guide per channel, never two). What is on now and next under the channel's name, and three hours of programs across. |
| **Sports section** — The **Sports** row and hub list the live catalogs of every sports add-on you have: the **Sports Streams** events and channels first, then Nuvio Live Sports, so the streams play in **Sports › All channels** as they do on Discover. **Settings › Sports** turns the section off and on. | **Stays on your TV** — The source switch and countries are kept on this TV only; the old playlist/Xtream settings and phone page are gone. |
| **Angel TV (Angel Studios)** — A built-in add-on puts Angel Studios first on Home and in Discover: **Angel TV · Movies** and **Angel TV · Series** (Angel Studios' free films and each series' free episodes, with covers, synopses and episode lists) and **New on Angel · Movies** (the films new to Angel: Carry Me Home, HERSHEY, DRUMMER BOY and more). Free titles play their own HLS stream from Angel Studios; a new Guild film plays free with ads when Fawesome has it (Carry Me Home), the others show its trailer. | **Nothing to install** — The Angel Studios add-on lives in the app itself (**Settings › Addons** switches it off); its lists come from angel.com's Free page, its new releases and Angel Studios' public API, no account and no debrid needed. |

## How it picks a stream

<img src="docs/stream-pick.svg" alt="Press Play, read your TV, drop camera, fake, hardcoded-subtitle and too-heavy streams, rank what is left, play the best stream">

<details>
<summary><strong>Full ranking rules</strong></summary>

- Skipped: camera copies (CAM, HDCAM, TS, HDTS, TeleSync, TeleCine, SCR, DVDSCR, pre-DVD, spaced variants) and junk/fakes (1xbet, telegram links, passwords, archives, fake, sample, ...).
- Skipped: copies with subtitles burned in (Hardcoded, HC, HCsub, ESub(s), KorSub, burned/burnt in, dub/double sub). Soft subtitles in the file are fine.
- Skipped: formats the TV cannot decode (AV1, VP9, HEVC, 10-bit HEVC, H.264, by hardware caps), 10-bit H.264 (Hi10P), Dolby Vision without an HDR base on a non-DV TV, and resolutions above the TV.
- Skipped: files whose average bitrate is too heavy for the box. 32-bit / low RAM: 12 Mbps at 1080p, 6 at 720p, no 4K. 2 GB+ RAM: 80 Mbps at 4K, 35 at 1080p, 12 at 720p.
- Picture first: resolution tier (the TV's own resolution first), source (Remux › BluRay › WEB › HDTV), HDR/DV matching (SDR TV: HDR copies scored -60, DV-only skipped; DV TV: DV +30, HDR +20), H.264 bonus on low-RAM boxes.
- Then English audio first (English-only releases over multi-audio, other languages only last), special audio (DTS/TrueHD/Atmos) by what the TV takes, healthy sources (seeds ≥ 8, more seeds higher), and the line speed check with 60% headroom for torrents and 15% for direct/debrid files.
- Speed test: 3 workers × 3.5 MB pieces, 4.5 s total, run once on first start (140 Mbps measured on a TCL G10).

</details>

TV probe, code paths and test results: [DEVELOPMENT.md](DEVELOPMENT.md).

## Updates

<img src="docs/update-flow.svg" alt="Check about 8 seconds after start and every 6 hours, update pill beside Settings, press Install, right APK with SHA-256 checked, system installer, same key, data kept">

- **Check:** about 8 s after start, then every 6 h while open, at `api.github.com/repos/Zwyft/stremio-autoplay-tv/releases`.
- **Download:** only the asset for your TV's processor (`stremio-autoplay-armv7-<version>.apk` or `stremio-autoplay-arm64-<version>.apk`), with the SHA-256 from the release checked.
- **Notice:** an **Update available** pill beside Settings, a dot on Settings, and an **Install version** row under **Settings › About** (plus **Check for updates**). If the TV has not allowed installs yet, the app opens **Install unknown apps** once; turn it on, go back, and the download starts.
- **Install:** the system installer asks you to confirm. The same key signs the update, so it installs over the old app. Android keeps all app data: account, addons you added, library, Continue Watching, profiles, Home Studio rows and settings. The update only replaces the app's code.
- **Guard:** before the installer opens, the app checks that the APK has the same package name and the same signing key as the installed app. An APK that fails is deleted and not installed. Only releases of `Zwyft/stremio-autoplay-tv` are read.
- **Fork features stay:** auto-pick, the live TV art fix and every other change in this repository are in every release. The fork guard (`scripts/fork-guard.sh`) checks them when a Stremio Origin update is merged, and stops the merge if one is missing. Your own change stays when it is committed to this repository and published with `scripts/release.sh`.
- **New Origin versions flow in:** this repository tracks [stremio-origin/androidtv](https://github.com/stremio-origin/androidtv). The **Upstream sync** GitHub Action checks it every day. When it has new commits, the action merges them into `app/` (a 3-way merge, so the fork features stay), runs the fork guard, bumps the version, builds both APKs with the same key and publishes the release here. The TV then finds it with the normal update check above. If upstream changed lines that this fork also changed, the action stops and changes nothing until the conflict is fixed by hand.
- **Needs** `1.2.2-autoplay` or newer. Older builds (for example `1.2.1-autoplay`) need one manual sideload of a newer APK first.

## Good to know

- **No support popup or codes:** No support or donation card appears on Home, and the app shows no Ko-fi or GitHub QR codes anywhere: not in **Settings › About**, not in **What's new**. The support card, support QR and Discord code are removed from the app. **Settings › About › What's new** keeps the app's What's new design and lists what this fork changed from Stremio Origin 1.2 to 1.2.21.
- **Sign out:** Open **Settings › Account**. It shows who is signed in. Press **Log out** under it. Signing in is optional: it syncs your library and addons. Real-Debrid or another debrid inside Torrentio gives direct links. Trakt is under Settings › Trakt.
- **Torrents need peers** and an ISP that allows BitTorrent.
- **Live TV is iptv-org:** the channel list comes from the cache on the GMKtec box (`http://192.168.4.40:8098/playlist.m3u`) at home and from the public copy on GitHub (`https://github.com/Zwyft/stremio-autoplay-tv/releases/download/iptv-cache/playlist.m3u`) on any other network; sources in `box/iptv-org/`. The app tries the box first (fast at home) and takes the GitHub copy when the box does not answer, so Live TV also works in another house. The cache keeps the English channels of the US, UK, Canada, Australia, Ireland, New Zealand, South Africa and Singapore, drops dead streams, and swaps in a new copy only after it loaded fine; the box refreshes daily at 04:30 and the **IPTV cache** GitHub Action rebuilds the public copy daily. The TV keeps its own switch and countries (**Settings › Live TV**, US on by default). The old playlist/Xtream link, its phone page and its settings are removed.
- **Sports is separate:** the live catalogs of the sports addons (Sports Streams' sport catalogs, the Nuvio Live Sports addon's tv catalogs) are the **Sports** row and hub, never mixed into Live TV; the Sports Streams catalogs come first in Sports › All channels. **Settings › Sports** turns the section off and on.
- **TV guide needs guide data:** the guide comes from the playlist header's `x-tvg-url`, which lists two US guides (both on the box at home and in the `iptv-cache` release on GitHub elsewhere): the cached iptv-org guide (`epg.kanya.io/us/guide.xml.gz`) and a second one made from [iptv-epg.org](https://iptv-epg.org)'s US guide for the playlist's US channels. The app reads the first link first: a channel listed there keeps that guide; the second link only adds the channels the first one does not list (for example Comet, ION Plus, MeTV, BYUtv), and it stands in when the first guide cannot be loaded. No channel shows programmes from both guides. Channels match the guide by `tvg-id`; when the exact id does not match, the `@SD` / `@HD` feed mark is left off on both sides. A `.gz` guide is unpacked on the TV. A channel without a match, or a channel of another country, shows "No TV guide data". To open the guide while a channel plays, press Left or Right for the controls and choose **TV Guide** (works with the arrow keys and OK, no colour key needed); in the Live TV hub the **blue** key opens it.
- **Angel TV is built in:** the `Angel Studios` add-on (rows **Angel TV · Movies** / **Angel TV · Series** / **New on Angel · Movies**) lists the playable titles of angel.com's Free page (free films play whole, a series lists its free episodes only) and the films that came to Angel in the last 180 days (mostly Guild titles: `Carry Me Home` plays free with ads from Fawesome, the other Guild titles show their Angel trailer; a paid film or episode needs an Angel Studios Guild account on angel.com and is not streamed from Angel). Its streams are public HLS links (adaptive: the player picks the picture the line carries). The add-on stays first in the addon list across account syncs; **Settings › Addons** turns it off for a profile.
- **Current source version:** `1.2.22-autoplay` (versionCode 10223).

## Build from source

Path assumes the repo is at `D:\stremio-android-tv-autoplay`.

```bash
export TMP=/d/stremio-android-tv-autoplay/.tmp TMPDIR=$TMP TEMP='D:\stremio-android-tv-autoplay\.tmp'
bash scripts/build-native.sh armv7        # -> app/build/atv-armeabi-v7a/libmain.so
bash scripts/build-native.sh arm64        # -> app/build/atv-arm64-v8a/libmain.so
bash scripts/build-apk.sh armeabi-v7a     # copies libs into jniLibs, -> app/androidtv/app/build/outputs/apk/release/app-release.apk
bash scripts/build-apk.sh arm64-v8a
bash scripts/release.sh notes.txt         # both ABIs + GitHub Release
```

Release needs the signing key in `toolchain/keys` and a GitHub token. Repository layout and release steps: [DEVELOPMENT.md](DEVELOPMENT.md).

## Credits and license

A fork of [stremio-origin/androidtv](https://github.com/stremio-origin/androidtv) v1.2.1, built from the open Stremio sources (`Stremio/stremio-core`, `Stremio/stremio-addon-sdk`) and the origin Android TV client. The official Stremio TV app is closed source and has no public GitHub repo.

Stremio is a trademark of its owner. This project is independent and is not affiliated with, endorsed by or sponsored by Stremio. Licensed under **[GPL-3.0](app/LICENSE)**.
