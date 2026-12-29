# Development notes

Technical details for Stremio Autoplay: what changed from Stremio Origin, how it was tested, what was verified on real TVs, and how to rebuild and publish a release.

## What changed from Origin (v1.2.1)

- **Starts on Home with no account.** First run installs two default addons from `assets/default_addons.json`: Cinemeta (catalogs, titles) and Torrentio (streams). No login, welcome tour or sign-in screen on start. Settings › Sign in (or Log out) is the optional Stremio account sync.
- **Pick and play the best stream (on by default).** Press Play on a movie or episode: streams are fetched, scored for this TV, and the best one starts. Hold OK on Play to see the full list (origin behaviour).
- **TV probe** (`MainActivity.caps()` → `SB_TVCAPS` → `TvCaps`): current screen output and tallest panel mode, HDR10 / HLG / HDR10+ / Dolby Vision (display + decoder), hardware decoders for H.264, HEVC 8/10-bit, VP9, AV1, audio (AAC, AC-3, E-AC-3, Atmos, DTS/TrueHD via the app's FFmpeg decoder), RAM, cores. `maxRes` is 2160 only when the panel offers 2160 lines, a hardware decoder does 3840×2160, and the box is 64-bit with at least 2 GB RAM. A 32-bit or under-2-GB box is capped at 1080p (`lowRam`).
- **Ranking rules** (`src/core/best.c`):
  - skipped: camera copies (CAM, HDCAM, TS, HDTS, TeleSync, TeleCine, SCR, DVDSCR, pre-DVD, spaced variants) and junk/fakes (1xbet, telegram links, passwords, archives, fake, sample, ...);
  - skipped: copies with subtitles burned in (Hardcoded, HC, HCsub, ESub(s), KorSub, burned/burnt in, dub/double sub); soft subtitles in the file are fine;
  - skipped: formats this TV cannot decode (AV1/VP9/HEVC/10-bit HEVC/H.264 by hardware caps), 10-bit H.264 (Hi10P), Dolby Vision without an HDR base on a non-DV TV, resolutions above the TV;
  - skipped: files whose average bitrate is too heavy for the box (32-bit / low RAM: 12 Mbps at 1080p, 6 at 720p, 4K out; 2 GB+: 80 Mbps at 4K, 35 at 1080p, 12 at 720p);
  - picture first: resolution tier (TV's own resolution first), source (Remux > BluRay > WEB > HDTV), HDR/DV matching (SDR TV: HDR copies scored -60, DV-only skipped; DV TV: DV +30, HDR +20), H.264 bonus on low-RAM boxes;
  - then English audio first (English-only releases over multi-audio, other languages only last), special audio (DTS/TrueHD/Atmos) by what the TV takes; healthy sources (seeds ≥ 8, more seeds higher); a torrent must fit the measured line speed with 60% headroom, direct/debrid files 15%;
  - speed test: 3 workers × 3.5 MB pieces, 4.5 s total, run once on first start (140 Mbps measured on the TCL G10).
- **English only**: i18n forced to `en`, no dictionaries loaded (all `assets/i18n` JSON removed, ~6 MB saved); the Language page is gone. English text is built into the code.
- **Subtitles off by default**: default `subsLang` is empty, `want_sub()` returns empty; the player's subtitle menu still turns any soft/embedded track on and off. No subtitle auto-pick unless the user sets a default language.
- **Updates from GitHub Releases**: `SB_UPD_REPO` = `Zwyft/stremio-autoplay-tv`; assets by ABI; the SHA-256 digest from GitHub is checked; before the installer opens, Java `sameAppKey()` checks the downloaded APK has this app's package name and the same signing certificates as the installed app (else the file is deleted and nothing is installed); system installer; Android keeps all app data on a package update (account, addons added, library, Continue Watching, profiles, Home Studio rows, settings); no upstream Origin update server, no crash relay.
- **Origin features kept (unchanged)**: at the end of an episode the credits card shows **Next episode** (and **Next film** for a film in a collection) with a countdown to start it by itself while **Auto-play next episode** (`bingeWatch`, default on) is on; the **Skip intro** / **Skip recap** pill comes from the file's chapters and online segment lists (TheIntroDB, IntroDB, AniSkip for anime), with the setting `skipIntro` = Auto (default: the pill skips by itself after a countdown) / Show (waits for OK) / Off (no pill); the **Next episode card** size setting is `nextCard` Large / Compact. The last two are under Settings › Player Studio, Auto-play next episode is under Settings › Playback.
- **Live TV channel art**: live channels show their own picture (the catalog item's `poster`: match cards, team crests, TV channel logo cards) in the Home Live TV row, the All channels page, the hero/preview box and the player's loading art, instead of the addon's shared logo. Nuvio Live Sports sets `logo` to its own Luffy badge on every item; a logo shared by 4 or more different channels is treated as the addon's badge and ignored for live art (`live_logo_shared()` in `src/core/live.c`, poster-first art in `livehub.c`, `board.c`, `widgets.c`, `livewall.c`, `player.c`, `sb_logo_of()` in `stremio.c`). The Home Live TV row also refreshes itself when the live catalogs finish loading after Home was built.
- **IPTV playlists (M3U link or Xtream Codes login) in Live TV** (`src/core/iptv.c`, `iptv.h`): Settings › Live TV › **IPTV playlist** shows the same phone code card as the Torrent server and Trakt cards. The phone page (`core/httpd.c`, `/iptv`, saved with `/iptv/set`) takes an M3U/M3U8 link or an Xtream server, username and password; the values stay on the TV (store keys `iptvMode`, `iptvUrl`, `iptvUser`, `iptvPass`). The list is fetched and parsed on its own thread: M3U (`group-title`, `tvg-logo`, `tvg-name`, `#EXTGRP`, the name after the comma, the URL on the next line; up to 40 groups, 1000 channels a group, 4000 in all) or Xtream (`player_api.php`: login check `user_info.auth`, `get_live_categories`, `get_live_streams`; a channel plays from `<server>/live/<user>/<pass>/<id>.ts` with `.m3u8` as its second address). `live.c` adds the IPTV groups as live catalogs after the addons' (`iptv_group()`, `MAXCAT` 160, catalog token 8 bits), so the channels appear in Home's Live TV row, All channels, the group tabs (the hub's tab limit `MAXTAB` is 180 so the addon catalogs and the IPTV groups both fit), Favorites, Recent, the preview and zapping; `ask_streams()` sends IPTV channel ids (`iptv:…`) to `iptv_streams()` instead of the stream addons. Tuning, probing, failover and the live art are the existing live TV paths, unchanged. The Settings row shows the state line under it ("M3U playlist · 268 channels", "Xtream login · 3 channels", or the load error); **Remove IPTV playlist** clears it. `iptv_init()` runs on the first `iptv_tick()` (after `net_init()` has loaded libcurl: starting its fetch thread earlier crashed in `thread_easy_init`'s NULL `f_easy_init`).
- Catalogs, Library, Continue Watching and the player controls are the origin app's own.

## Package and release facts

- Package: `app.stremioorigin.tv` (installs beside official Stremio `com.stremio.one`), label **Stremio Autoplay**.
- Current source version: `1.2.5-autoplay` (versionCode 10206). `1.2.2-autoplay` was the first release with the GitHub updater; `1.2.4-autoplay` adds the same-key/same-package guard before installing an update; `1.2.5-autoplay` adds IPTV playlists (M3U and Xtream Codes) to Live TV.
- Each release has the versioned files the app's updater looks for (`stremio-autoplay-armv7-<version>.apk`, `stremio-autoplay-arm64-<version>.apk`) and the two fixed-name copies (`stremio-autoplay-armv7.apk`, `stremio-autoplay-arm64.apk`) used by the "latest" links.
- Signed with the key in `toolchain/keys/autoplay.jks` (kept out of git). Keep that key: every update must be signed with the same key.

## Verified

- Pure C scoring test `app/tests/best/autoplay_test.c` (built with NDK clang for armeabi-v7a, run on the TCL G10): 34 checks, 0 failed. Covers camera/junk/hardcoded skips, codec skips, bitrate cap, DV-only skip, SDR-vs-HDR, 4K HDR/DV pick, English-only preference, seeds, heavy-file skip.
- Real Torrentio answer (500 streams) through `app/tests/best/realpick_test.c` with the TV's own caps: 42 of 500 streams usable; pick = 1080p BluRay x265 SDR, 9.3 GB, 29 seeds (fits 140 Mbps with headroom).
- Native `libmain.so` rebuilt from the modified C core for both ABIs (`scripts/build-native.sh`), linked with the upstream prebuilt libs (SDL2 2.30.12, curl 8.11.1, sbengine, sbdts, sbprev, ffmpegJNI). `scripts/build-apk.sh` copies `toolchain/prebuilt-libs/lib/<abi>/*.so` and the rebuilt `libmain.so` into `app/androidtv/app/src/main/jniLibs/<abi>/` before Gradle runs.
- APKs: `aapt2 dump badging` (label, package, single ABI), `apksigner verify` (v1+v2, signer CN=Stremio Autoplay).
- On the TCL G10 (192.168.4.33:5555): `adb install -r` succeeded, `primaryCpuAbi=armeabi-v7a`; launched: Home built, `[caps] maxRes=1080 ... lowRam=1 ... ramMb=1864 ... panelRes=2160`, speed 140 Mbps. Settings showed "Play the best stream automatically" ON, "Set for 140 Mbps", no Language page. The user's account addons synced (9), and the user played a title: a 1080p HEVC direct (Premiumize) stream, picture running after 2.7 s.
- Live TV art (TCL G10): Home's Live TV row, All channels (8720 channels, 47 catalogs) and the hero/preview box show per-channel match cards and channel logo cards (e.g. ABC 7 Chicago, A&E, FOX, CBS, NBA match cards) instead of the Luffy badge; the player's loading art showed the A&E channel card while tuning. The Nuvio sport replay catalog covers ("Football Replays" etc.) still use the addon's own sport posters (Luffy with the sport's name) because that is the poster the addon supplies for those entries.
- In-app update from GitHub Releases (TCL G10, 1.2.2-autoplay → 1.2.3-autoplay): the app found release `v1.2.3`
  (`[update] 1.2.3 available (running 1.2.2-autoplay)`), showed the "Update available 1.2.3" pill in the top bar,
  a dot on Settings, the "Version 1.2.3 is available" badge, the release notes ("What's new in 1.2.3") and the
  "Install version 1.2.3" and "Check for updates" rows in Settings › About. Pressing Install on the first run opened
  the TV's "Install unknown apps" list; after allowing it (set during the test with
  `adb shell appops set app.stremioorigin.tv REQUEST_INSTALL_PACKAGES allow`) and going back, the app downloaded
  `stremio-autoplay-armv7-1.2.3.apk` from GitHub by itself, checked its SHA-256, the package installer showed
  "Installing…" then "App installed.", and the app reopened itself via `UpdatedReceiver` (log:
  `[start] the last session ended: an update, in the back`), `ready in 2519 ms`, `[update] up to date`.
  `dumpsys package` after it: `versionName=1.2.3-autoplay`, `versionCode=10204`; account addons still synced (9).
  The armv7 APK embeds the prefix `stremio-autoplay-armv7-`, the arm64 APK `stremio-autoplay-arm64-`
  (checked in `libmain.so`), so each TV only accepts its own ABI's asset. The 64-bit update path is the same code
  and was not run on a 64-bit TV. On this TV the app now has install permission, so later updates skip the list.

- In-app update from GitHub Releases (TCL G10, 1.2.3-autoplay → 1.2.4-autoplay, with the `sameAppKey` guard): the
  app found release `v1.2.4` (one check 40 s after the release was published still answered "up to date": GitHub's
  release list was cached that briefly; the next start found it), showed the "Update available 1.2.4" pill and, in
  Settings › About, the "Version 1.2.4 is available" badge, the release notes and the "Install version 1.2.4" row.
  Install (install permission already granted on this TV, so no unknown-apps list) downloaded
  `stremio-autoplay-armv7-1.2.4.apk`, passed the SHA-256 check and `sameAppKey()` (package name + signing
  certificate of the installed app), the system installer asked "Do you want to update this app?" and installed it.
  The app reopened itself on 1.2.4 (`versionName=1.2.4-autoplay`, `versionCode=10205`): `ready in 928 ms`,
  `[lib] sync: 157 titles on the account ... 157 in the library`, `[addons] sync: 9 on the account, 0 added, 0
  removed, nothing changed`, `[update] up to date`, and the profile picker showed Jak. Data kept across the update.
- Seen on the TCL G10 in 1.2.4: Settings › Playback shows "Auto-play next episode" ON (default); Settings › Player
  Studio shows "Next episode card" (Large / Compact; preview "NEXT EPISODE · Starts in 9 s", buttons "Next
  episode" and "Watch credits") and "Skip intro and recap" (Auto checked / Show / Off; preview pill "Skip intro").
  The skip pill and the end card during real playback were not watched by me (no title was played on purpose);
  those paths are the Origin ones, unchanged.
- IPTV playlists (TCL G10, test build with the dev hooks of `MainActivity`, Android TV 14): Settings › Live TV shows the IPTV playlist row with its state line ("M3U playlist · 268 channels", "Xtream login · 3 channels", or "Add an M3U link or an Xtream login from your phone") and, once one is saved, Remove IPTV playlist. The phone page `/iptv` answered 200 with the M3U and Xtream forms; `/iptv/set` answered 204 and the TV logged `[iptv] loading (m3u)` then `[iptv] loaded 268 channels in 35 groups` from the public iptv-org UK playlist (`https://iptv-org.github.io/iptv/countries/uk.m3u`). All channels opened with 75 tabs (All channels, Favorites, Recent, the addon catalogs, the 35 IPTV group tabs, A–Z) and 9934 channels; the News group tab showed its 8 channels (Aaj Tak, BBC News UK HD, BBC Persian, Dunya News UK, GB News, Iran International, NBC News NOW, Trailers UK) as hub tiles in the existing look. OK on BBC News UK HD tuned it: `[video] ev first picture after 1594 ms`, `[player] picture running after 0.0 s`, `[player] a live broadcast (its playlist has no end)`. Channel Up zapped to BBC Persian (already known off air): toast "This channel isn't broadcasting right now", the playing channel stayed. Xtream login: a local mock `player_api.php` (login, categories, streams) behind `adb reverse` was asked in order (login, `get_live_categories`, `get_live_streams`); `[iptv] loaded 3 channels in 2 groups`; in the hub Test News's channel was tried as `<server>/live/testuser/testpass/1001.ts` (mock 404) then `.m3u8` (mock 302 to a public test HLS) and played: `[live] stream 2 of the channel: sends a picture`, `[video] ev first picture after 1456 ms`. Remove IPTV playlist: `[iptv] playlist removed`, toast "IPTV playlist removed", the row went back to its add state. Restarting the TV app with a saved playlist loaded it again at the first frame (`[iptv] saved playlist found (m3u)`). The phone page was fetched with curl only (HTML and the set calls); it was not opened in a phone browser. The phone build installed for a short earlier check was replaced by the release APK; no IPTV settings were left on the TV.
- Upstream sync tested locally (git 2.56, Windows) on copies of this repository against a fake upstream (a root
  commit with the tree of Stremio Origin `2cd347d`, then test commits):
  - `--check` exits 3 and lists the new commits; a second run exits 0 (`up to date: Stremio Origin ... is already merged`).
  - A code change upstream (version 1.2.5 in `pkg/appinfo.json`, a new file, an edit in `src/core/net.c`, an edit in
    `assets/i18n/ar.json`): merged cleanly, `app/assets/i18n` removed again, version `1.2.4` -> `1.2.6`
    (versionCode 10207 = max(fork, upstream) + 1 patch), the version lines in README and DEVELOPMENT updated,
    the new upstream file and edit present, fork code untouched, `scripts/fork-guard.sh` passed.
  - A README-only upstream commit: merged with no version bump.
  - An upstream edit on a line the fork changed (`src/core/applog.c`): the script stops with `CONFLICT:
    Stremio Origin changed lines that this fork also changed`, nothing changes, the worktree stays clean, and the
    new snapshot waits on branch `upstream`.
  - Removing a fork marker from a file (`live_logo_shared` in `live.h`) makes `scripts/fork-guard.sh` exit 1.

## Not verified / needs you

- `.github/workflows/upstream-sync.yml` has not run on GitHub yet. It needs four repository secrets: **Settings ›
  Secrets and variables › Actions** `SB_KEYSTORE_B64` (`base64 -w0 toolchain/keys/autoplay.jks`),
  `SB_STORE_PASSWORD`, `SB_KEY_ALIAS`, `SB_KEY_PASSWORD` (values in `toolchain/keys/keystore.properties`). Until they
  are added the workflow stops at its signing step and nothing is merged or published. First run: Actions tab ›
  Upstream sync › Run workflow.
- The Linux path of `scripts/build-native.sh` / `build-apk.sh` / `release.sh` (the one the GitHub Action uses: NDK
  `linux-x86_64`, Java/SDK/Gradle from the runner) has not been run here; this machine is Windows. `release.sh
  --build-only` was run on Windows (both ABIs).
- The host scoring test inside `scripts/fork-guard.sh` was skipped here (no working host C compiler on this Windows machine); it runs on the Ubuntu runner of the workflow.
- IPTV: only a public iptv-org M3U list (UK) and a local mock Xtream server were tried; a real Xtream provider and other playlist formats were not. The phone page was not opened in a phone browser (curl only), so its layout on a phone screen is not viewed. New labels and messages are English only (the fork is English only). NuTube, Music, the EPG guide, recordings, multiview, Sports, VPN and Downloads from NuvioPlusIPTV were not added: that app is Kotlin/Compose (about 560k lines) and copying it would replace this app's C/SDL look.

- No movie or show was played by me on either TV (per request). Real playback (stream start, buffering, subtitles toggle, controls) is tested by the user, not here.
- Not tested adversarially: an update APK signed with another key or another package name was not offered to the
  app. Java `sameAppKey()` deletes such a file before the installer opens, and Android itself refuses it too.
- The 64-bit APK (`stremio-autoplay-arm64.apk`) has not been installed anywhere yet (the other TV is not reachable from here). Sideload it on the 64-bit 4K TV; it updates itself from the same GitHub releases from then on.
- The TV that still runs `1.2.1-autoplay` must get `1.2.2-autoplay` (or newer) once by sideload/Downloader; only builds from 1.2.2 on have the GitHub updater.
- Accounts/keys: none needed. Optional: Stremio sign-in (Settings › Sign in) to sync library/addons; Real-Debrid (or another debrid) inside Torrentio for direct links (Torrentio setting on the addon's own page/config URL); Trakt under Settings › Trakt. Torrentio torrents need peers and an ISP that allows BitTorrent.
- The upstream G10 firmware reports HDR types and a Dolby Vision decoder, so the probe marks it HDR/DV-capable (at 1080p). On a true SDR 1080p TV the same code scores SDR copies first and skips DV-only ones.

## Rebuild (all on D:)

```bash
export TMP=/d/stremio-android-tv-autoplay/.tmp TMPDIR=$TMP TEMP='D:\stremio-android-tv-autoplay\.tmp'
bash scripts/build-native.sh armv7        # -> app/build/atv-armeabi-v7a/libmain.so
bash scripts/build-native.sh arm64        # -> app/build/atv-arm64-v8a/libmain.so
bash scripts/build-apk.sh armeabi-v7a     # copies libs into jniLibs, -> app/androidtv/app/build/outputs/apk/release/app-release.apk
bash scripts/build-apk.sh arm64-v8a
bash scripts/release.sh notes.txt         # both ABIs + GitHub Release (needs the key in toolchain/keys and a GitHub token)
```

Repository layout: `app/` is the Stremio Origin Android TV source with this fork's changes (C core in `app/src`, Java in `app/androidtv/app/src/main/java`, `app/pkg/appinfo.json` holds the version), `app/tests/best/` holds the scoring tests, `scripts/` the build and release scripts, `toolchain/src` and `toolchain/prebuilt-libs` the headers and prebuilt upstream libraries needed for the native build. Not in git: the Android SDK/NDK and Gradle (`toolchain/android-*`, `toolchain/gradle*`), the signing key (`toolchain/keys/autoplay.jks`), build output, and the APKs (they live on GitHub Releases).

## Publish a new version

1. Edit `version` in `app/pkg/appinfo.json` (for example `1.2.4`).
2. Commit the change.
3. Run `bash scripts/release.sh notes.txt`. It builds both APKs and uploads them to a new GitHub Release `v1.2.4`.

## Upstream sync (merge new Stremio Origin versions)

The fork gets the changes of its upstream, [stremio-origin/androidtv](https://github.com/stremio-origin/androidtv) (branch `main`), while its own features stay.

- **`upstream` branch:** one snapshot commit per upstream state, holding the upstream source under `app/`. The files in `scripts/upstream-lf.txt` are stored with LF line endings there, as this fork keeps them, so a line-ending change is not seen as a whole-file change. `main` is linked to the first snapshot by a merge commit (`-s ours`), so merging the snapshot branch into `main` is a normal git 3-way merge: the upstream changes since the last snapshot are applied onto the fork. Upstream commits are stored as `Upstream-Commit: <sha>` in the snapshot message.
- **`scripts/upstream-sync.sh`:** fetch upstream, write the new snapshot, merge it into `main`, then before the merge commit:
  - `app/assets/i18n` is removed again (English only);
  - the fork version is bumped in `app/pkg/appinfo.json` to `max(fork, upstream)` + 1 patch (only when upstream changed app code), the `-autoplay` version lines in `README.md` and `DEVELOPMENT.md` follow;
  - `scripts/fork-guard.sh` checks that every fork feature is still in the tree (auto-pick scoring and TV probe in `best.c`, default addons, Home on start, English only, subtitles off by default, live TV channel art, IPTV playlists (M3U and Xtream) in Live TV, GitHub updater with the `sameAppKey` guard, `-autoplay` version name, `stremio-autoplay-arm*` update names, no `assets/i18n`, the fork name in the About heading, the tour's About card, the start report, the crash and support cards, the log and report headers, `appinfo.json` and the window title). It also builds and runs the scoring test `app/tests/best/autoplay_test.c` with the host C compiler when one works. If the guard fails, the merge is dropped.
- **Conflicts:** a conflict in `app/pkg/appinfo.json` (the version line; the fork's `vendor`/`title` name is put back after upstream's file is taken) and in `app/assets/i18n/` (files this fork removed) is resolved by the script. Any other conflict stops the merge and changes nothing; the new snapshot stays on branch `upstream`. Fix it by hand: `git merge upstream`, edit, `git add`, `git commit`.
- **Commands:**
  - `bash scripts/upstream-sync.sh --check` : exit 0 = up to date, exit 3 = upstream has new commits, changes nothing.
  - `bash scripts/upstream-sync.sh` : merge, bump, guard, commit (nothing built or pushed).
  - `bash scripts/upstream-sync.sh --build` : the same, then build both APKs into `dist/`.
  - `bash scripts/upstream-sync.sh --push` : the same, then push `main` and `upstream` to origin.
  - `bash scripts/upstream-sync.sh --release` : merge, build, push, and publish the GitHub release (notes = the upstream commits).
- **GitHub Actions:** `.github/workflows/upstream-sync.yml` runs every day at 05:23 UTC (and on demand in the Actions tab). If upstream has new commits it runs `scripts/upstream-sync.sh --release` on an Ubuntu runner (Java 17, Android SDK, NDK r28c, Gradle 8.11.1). Docs-only upstream changes are merged but no APK is built or released.
  The workflow needs four repository secrets: **Settings › Secrets and variables › Actions**:
  `SB_KEYSTORE_B64` (`base64 -w0 toolchain/keys/autoplay.jks`), `SB_STORE_PASSWORD`, `SB_KEY_ALIAS`, `SB_KEY_PASSWORD` (the values are in `toolchain/keys/keystore.properties`). Without them the workflow stops before the merge: nothing is merged or published.
- **Do not rebase `main`:** the link merge and the snapshot commits must stay in its history, or the next upstream merge loses its merge base. When `origin/main` has new commits from another machine, use `git pull --no-rebase origin main` (or push a merge), never `git pull --rebase`.

## Build check on every push

`.github/workflows/build-check.yml` runs on every push to `main`: it runs `scripts/fork-guard.sh` (which also compiles and runs the scoring test with the runner's host compiler), runs the scoring test `app/tests/best/autoplay_test.c` on its own, then builds `libmain.so` and the release APK for `armv7`/`armeabi-v7a` and `arm64`/`arm64-v8a` with the Linux path of `scripts/build-native.sh` and `scripts/build-apk.sh` (Java 17, Android platform 36, NDK r28c, Gradle 8.11.1). The job has read-only permissions and no signing key, so the APK stays unsigned and nothing is uploaded or published. A failure shows on the commit's checks page before any release.
