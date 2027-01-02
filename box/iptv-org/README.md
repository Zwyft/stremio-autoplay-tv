# iptv-org cache for Stremio Autoplay (home box 192.168.4.40 and the public GitHub copy)

One cached, up-to-date copy of the free channels from
[iptv-org/iptv](https://github.com/iptv-org/iptv) for the app: served on the home network by the
GMKtec box (192.168.4.40:8098), and on any other network by GitHub (the `iptv-cache` prerelease
of this repository, rebuilt daily by `.github/workflows/iptv-cache.yml`).

- `update.py` downloads the main iptv-org playlist and its English list, keeps the channels of the
  countries the app offers (US first, then UK, CA, AU, IE, NZ, ZA, SG), probes every stream the same
  way the app does (a media playlist whose newest segment is media; DRM and "not on now" loops are
  dead), drops duplicate channel feeds, writes the new copy to a temp file, checks it, and only then
  swaps it in. A failed download or an empty check keeps the old copy. It also caches the US guide
  (`https://epg.kanya.io/us/guide.xml.gz`) that the playlist header names, and next to it a second
  US guide (`current/us-guide-extra.xml.gz`) made from [iptv-epg.org](https://iptv-epg.org)'s US
  guide (`https://iptv-epg.org/files/epg-us.xml.gz`, 67 MB gz): the programmes of the playlist's
  US channels, 6 hours back to 5 days ahead, 300 a channel at most, written under the playlist's
  own `tvg-id` (an exact id first, else the id key with `@...` and punctuation left off, the app's
  own match). The header lists both links; the app gives a channel the first link that lists it
  and the second link only adds the channels the first one lacks (and stands in when the first
  guide fails). Where the header's `x-tvg-url` points is `IPTV_GUIDE_URL` and
  `IPTV_GUIDE_EXTRA_URL`, or `IPTV_PUBLIC_BASE` + `/guide/us.xml.gz` and `/guide/us-extra.xml.gz`
  (default: the box's LAN server). The second link is left out when the second guide failed (the
  old file stays, unused).
- `server.py` serves the cached copy on port 8098 (home network):
  - `/playlist.m3u` - the playlist (`#EXTM3U x-tvg-url="http://192.168.4.40:8098/guide/us.xml.gz,http://192.168.4.40:8098/guide/us-extra.xml.gz"`)
  - `/guide/us.xml.gz` - the cached US guide (the main one)
  - `/guide/us-extra.xml.gz` - the second US guide (iptv-epg.org; fills the channels the main guide lacks)
  - `/status.json` - channels, per-country counts, guide facts (`guide`, `guide_extra`), last update
- `publish.py` uploads `current/playlist.m3u`, `current/us-guide.xml.gz`, `current/us-guide-extra.xml.gz`
  and `status.json` to the prerelease tagged `iptv-cache` on GitHub (an asset with the same name is
  replaced), so the app can load the same list on any network:
  - `https://github.com/Zwyft/stremio-autoplay-tv/releases/download/iptv-cache/playlist.m3u`
    (`#EXTM3U x-tvg-url="https://github.com/Zwyft/stremio-autoplay-tv/releases/download/iptv-cache/us-guide.xml.gz,https://github.com/Zwyft/stremio-autoplay-tv/releases/download/iptv-cache/us-guide-extra.xml.gz"`)
  - `https://github.com/Zwyft/stremio-autoplay-tv/releases/download/iptv-cache/us-guide.xml.gz`
  - `https://github.com/Zwyft/stremio-autoplay-tv/releases/download/iptv-cache/us-guide-extra.xml.gz`
  The release is a prerelease on purpose: the app's update check skips prereleases, so it never
  offers the cache as an app update and the repository's "Latest" release stays the app release.
  Before it deletes or uploads any asset, `publish.py` checks that `current/playlist.m3u`,
  `current/us-guide.xml.gz`, `current/us-guide-extra.xml.gz` and `status.json` all exist
  (non-empty) and that `status.json` says `"guide": true` and `"guide_extra": true`. If one is
  missing or a guide download failed, it stops before any API call: the playlist and guides already
  on GitHub stay as they are and the job fails.
- The app's Live TV (`app/src/core/iptv.h`: `IPTV_BOX_URL`, `IPTV_SRC_URL`) tries
  `http://192.168.4.40:8098/playlist.m3u` first (3.5 s: fast at home), then the public GitHub copy
  (20 s), and filters the list by the countries switched on in Settings > Live TV (US on by default).
  The guide link comes from the loaded playlist's own header, so each copy brings its own guide.

## Daily refresh

- Box (home network): cron of user `jak`, 04:30, runs `update.py`; `server.py` runs in Docker
  (`iptv-org-cache`, port 8098).
- GitHub (other networks): `.github/workflows/iptv-cache.yml` runs every day at 05:41 UTC and on
  demand (Actions tab > IPTV cache > Run workflow): `update.py` with `IPTV_GUIDE_URL` and
  `IPTV_GUIDE_EXTRA_URL` set to the published guide assets and `IPTV_REQUIRE_GUIDE=1` (a failed
  guide download fails the run with exit 1 instead of publishing with the old guide), then
  `publish.py`. No secrets needed: the workflow's own token uploads the assets.

## Install on the box

Files live in `/home/jak/iptv-org/` (`current/playlist.m3u`, `current/us-guide.xml.gz`,
`current/us-guide-extra.xml.gz`, `prev/playlist.m3u`, `status.json`, `update.log`).

On this box the LAN only reaches ports published through Docker (7000, 8099, ...): a plain
host Python server on 8098 was not reachable from the LAN, so the server runs as a small Docker
container that publishes 8098:

```sh
scp box/iptv-org/update.py box/iptv-org/server.py jak@192.168.4.40:/home/jak/iptv-org/
ssh jak@192.168.4.40 'cd /home/jak/iptv-org && python3 update.py && docker run -d --name iptv-org-cache --restart unless-stopped -p 8098:8098 -v /home/jak/iptv-org:/data:ro python:3.12-slim python3 -u /data/server.py'
```

Daily refresh (cron of user `jak`, 04:30; the update takes about 40 s):

```
30 4 * * * /usr/bin/python3 /home/jak/iptv-org/update.py >> /home/jak/iptv-org/update.log 2>&1
```

Check:

```sh
curl http://192.168.4.40:8098/status.json
curl -s http://192.168.4.40:8098/playlist.m3u | head
curl -sL https://github.com/Zwyft/stremio-autoplay-tv/releases/download/iptv-cache/playlist.m3u | head
```
