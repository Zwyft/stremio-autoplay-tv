#!/usr/bin/env python3
"""Download the iptv-org main playlist, keep English channels from the
countries the TV app offers, drop dead streams, and write one cached copy.

Order: United States first, then the other countries (UK, CA, AU, IE, NZ, ZA, SG).
The new playlist is written to a temp file, checked, and only then swapped in
(the old copy stays when the download or the check fails). The US TV guide
(epg.kanya.io, the guide the iptv-org playlist names) is cached beside it.

Where the playlist header's x-tvg-url points: IPTV_GUIDE_URL, or IPTV_PUBLIC_BASE +
/guide/us.xml.gz. Defaults: the home box's LAN server. The GitHub Action .github/workflows/
iptv-cache.yml sets IPTV_GUIDE_URL to the guide asset it publishes (release tag iptv-cache).
IPTV_REQUIRE_GUIDE=1 makes a failed guide download fail the run (exit 1) instead of keeping the
old guide: the workflow sets it, so nothing is published with the old guide.
"""
import concurrent.futures
import gzip
import json
import os
import re
import sys
import time
import urllib.error
import urllib.parse
import urllib.request
from pathlib import Path

HERE = Path(__file__).resolve().parent
CUR = HERE / "current"
CUR.mkdir(exist_ok=True)

MAIN_URL = "https://iptv-org.github.io/iptv/index.m3u"
ENG_URL = "https://iptv-org.github.io/iptv/languages/eng.m3u"
GUIDE_URL = "https://epg.kanya.io/us/guide.xml.gz"
PUBLIC = os.environ.get("IPTV_PUBLIC_BASE", "http://192.168.4.40:8098")
GUIDE_PUBLIC = os.environ.get("IPTV_GUIDE_URL", PUBLIC + "/guide/us.xml.gz")
REQUIRE_GUIDE = os.environ.get("IPTV_REQUIRE_GUIDE", "") == "1"
UA = "Mozilla/5.0 (StremioAutoplay iptv-org cache)"

COUNTRIES = ["us", "uk", "ca", "au", "ie", "nz", "za", "sg"]
COUNTRY_ORDER = {c: i for i, c in enumerate(COUNTRIES)}
MIN_CHANNELS = 30
WORKERS = 48
TIMEOUT = 6
MAX_PLAYLIST = 32768
MAX_ATTR = 700


def log(msg):
    print(time.strftime("%Y-%m-%d %H:%M:%S"), msg, flush=True)


def fetch(url, limit=MAX_PLAYLIST, timeout=TIMEOUT, ua=UA):
    req = urllib.request.Request(url, headers={"User-Agent": ua})
    with urllib.request.urlopen(req, timeout=timeout) as r:
        status = getattr(r, "status", 200)
        if status not in (200, 206):
            return status, b"", r.geturl()
        data = r.read(limit + 1)
        return status, data[:limit], r.geturl()


def media_kind(d):
    """2: a media file this player reads (TS, fMP4, AAC, FLV, Matroska),
    0: text (a page or an error), 1: other binary."""
    n = len(d)
    if not n:
        return 0
    if d[0] == 0x47 or (n > 188 and d[188] == 0x47):
        return 2
    if d[:3] == b"ID3":
        return 2
    if n >= 2 and d[0] == 0xFF and (d[1] & 0xF0) == 0xF0:
        return 2
    if d[:3] == b"FLV":
        return 2
    if d[:4] == b"\x1a\x45\xdf\xa3":
        return 2
    if any(tag in d for tag in (b"ftyp", b"styp", b"moof", b"sidx")):
        return 2
    k = min(n, 96)
    txt = sum(1 for c in d[:k] if 0x20 <= c < 0x7F or c in (9, 10, 13))
    return 0 if txt == k else 1


def join_url(base, ref):
    if "://" in ref:
        return ref
    return urllib.parse.urljoin(base, ref)


def playlist_ok(body, url, depth=0):
    b = body.lstrip(b" \t\r\n\xef\xbb\xbf")
    if not b.startswith(b"#EXTM3U"):
        return media_kind(body) > 0, media_kind(body) > 0
    if any(x in b for x in (b"SAMPLE-AES", b"com.widevine", b"com.microsoft.playready", b"com.apple.streamingkeydelivery")):
        return False, "DRM"
    if b"#EXTINF" in b or b"#EXT-X-TARGETDURATION" in b:
        # a media playlist: its newest segment must be media, not a "not on now" loop or a page
        lines = b.decode("utf-8", "replace").splitlines()
        last_inf = None
        for i, ln in enumerate(lines):
            if ln.startswith("#EXTINF"):
                last_inf = i
        if last_inf is None:
            return False, "no segment"
        seg = None
        for ln in lines[last_inf + 1:]:
            s = ln.strip()
            if not s:
                continue
            if s.startswith("#"):
                continue
            seg = s
            break
        if not seg:
            return True, "ok"
        low = seg.lower()
        if any(x in low for x in ("offline", "not_available", "notavailable", "geoblock", "unavailable")):
            return False, "not-on-now loop"
        try:
            st, data, _ = fetch(join_url(url, seg), limit=2048)
        except Exception:
            return False, "segment failed"
        if st not in (200, 206) or not data:
            return False, "segment HTTP %s" % st
        return (media_kind(data) > 0), "segment"
    if b"#EXT-X-STREAM-INF" in b:
        if depth >= 1:
            return False, "nested master"
        lines = b.decode("utf-8", "replace").splitlines()
        tried = 0
        for i, ln in enumerate(lines):
            if not ln.startswith("#EXT-X-STREAM-INF"):
                continue
            for v in lines[i + 1:]:
                s = v.strip()
                if not s or s.startswith("#"):
                    continue
                tried += 1
                try:
                    st, data, eff = fetch(join_url(url, s), limit=MAX_PLAYLIST)
                    if st in (200, 206) and data:
                        ok, _ = playlist_ok(data, eff, depth + 1)
                        if ok:
                            return True, "variant"
                except Exception:
                    pass
                break
            if tried >= 3:
                break
        return False, "no working variant"
    return False, "empty playlist"


def check_stream(url):
    try:
        st, data, eff = fetch(url, limit=MAX_PLAYLIST)
        if st not in (200, 206) or not data:
            return False
        ok, _ = playlist_ok(data, eff)
        return ok
    except urllib.error.HTTPError:
        return False
    except Exception:
        return False


def parse_m3u(text):
    """[(attrs dict, name, url)] from an M3U playlist."""
    out = []
    cur = None
    for raw in text.splitlines():
        ln = raw.strip()
        if not ln:
            continue
        if ln.startswith("#EXTM3U"):
            continue
        if ln.startswith("#EXTINF"):
            attrs = {}
            for key in ("tvg-id", "tvg-logo", "group-title", "tvg-name"):
                m = re.search(r'(?:^|\s)' + re.escape(key) + r'="([^"]*)"', ln)
                attrs[key] = m.group(1).strip() if m else ""
            comma = ln.rfind(",")
            name = ln[comma + 1:].strip() if comma >= 0 else attrs.get("tvg-name", "")
            cur = (attrs, name)
        elif ln.startswith("#"):
            continue
        elif cur is not None and (ln.startswith("http://") or ln.startswith("https://")):
            out.append((cur[0], cur[1], ln))
            cur = None
    return out


def channel_country(tvg_id):
    """00sReplay.us@SD -> us"""
    base = tvg_id.split("@", 1)[0]
    m = re.search(r"\.([A-Za-z]{2})(?:\d+)?$", base)
    return m.group(1).lower() if m else ""


def download(url):
    req = urllib.request.Request(url, headers={"User-Agent": UA})
    with urllib.request.urlopen(req, timeout=60) as r:
        return r.read().decode("utf-8", "replace")


def write_atomic(path, data):
    tmp = path.with_name(path.name + ".tmp")
    with open(tmp, "wb") as f:
        f.write(data)
        f.flush()
        os.fsync(f.fileno())
    os.replace(tmp, path)


def main():
    t0 = time.time()
    log("update: fetching iptv-org")
    try:
        main_txt = download(MAIN_URL)
        eng_txt = download(ENG_URL)
    except Exception as e:
        log("update: download failed (%s): keeping the old copy" % e)
        return 1
    main_entries = parse_m3u(main_txt)
    eng_entries = parse_m3u(eng_txt)
    if not main_entries or not eng_entries:
        log("update: empty playlist answer: keeping the old copy")
        return 1
    eng_ids = set()
    for attrs, _, _ in eng_entries:
        tid = attrs.get("tvg-id", "")
        if tid:
            eng_ids.add(tid)
    cand = []
    seen = set()
    for attrs, name, url in main_entries:
        tid = attrs.get("tvg-id", "")
        if not tid or tid not in eng_ids:
            continue
        cc = channel_country(tid)
        if cc not in COUNTRY_ORDER:
            continue
        key = (tid, url)
        if key in seen:
            continue
        seen.add(key)
        cand.append({
            "tvg-id": tid,
            "tvg-logo": attrs.get("tvg-logo", ""),
            "group-title": attrs.get("group-title", ""),
            "name": name,
            "url": url,
            "country": cc,
        })
    log("update: %d English streams in offered countries, checking streams" % len(cand))
    alive = []
    dead = 0
    done = 0
    with concurrent.futures.ThreadPoolExecutor(max_workers=WORKERS) as ex:
        futs = {ex.submit(check_stream, c["url"]): c for c in cand}
        for fut in concurrent.futures.as_completed(futs):
            c = futs[fut]
            done += 1
            try:
                ok = fut.result()
            except Exception:
                ok = False
            if ok:
                alive.append(c)
            else:
                dead += 1
            if done % 250 == 0:
                log("update: checked %d/%d (%d alive, %d dead)" % (done, len(cand), len(alive), dead))
    alive.sort(key=lambda c: (COUNTRY_ORDER[c["country"]], c["name"].lower()))
    if len(alive) < MIN_CHANNELS:
        log("update: only %d alive channels (need %d): keeping the old copy" % (len(alive), MIN_CHANNELS))
        return 1
    # one stream per channel id + url; drop duplicate names within a country (same channel, another quality)
    picked = []
    seen_ids = set()
    for c in alive:
        k = (c["country"], c["tvg-id"])
        if k in seen_ids:
            continue
        seen_ids.add(k)
        picked.append(c)
    lines = ['#EXTM3U x-tvg-url="%s"' % GUIDE_PUBLIC]
    for c in picked:
        lines.append('#EXTINF:-1 tvg-id="%s" tvg-logo="%s" group-title="%s",%s' % (
            c["tvg-id"].replace('"', "'"), c["tvg-logo"].replace('"', "'"),
            c["group-title"].replace('"', "'"), c["name"]))
        lines.append(c["url"])
    body = ("\n".join(lines) + "\n").encode("utf-8")
    # check the new copy parses and has channels before swapping
    check = parse_m3u(body.decode("utf-8", "replace"))
    if len(check) < MIN_CHANNELS:
        log("update: new playlist check failed (%d channels): keeping the old copy" % len(check))
        return 1
    old = CUR / "playlist.m3u"
    if old.exists():
        try:
            (HERE / "prev").mkdir(exist_ok=True)
            (HERE / "prev" / "playlist.m3u").write_bytes(old.read_bytes())
        except Exception:
            pass
    write_atomic(old, body)
    log("update: swapped in %d channels (%d dead dropped)" % (len(check), dead))
    # the US guide (one cached copy; the header above points to it)
    guide_ok = False
    guide_bytes = 0
    try:
        req = urllib.request.Request(GUIDE_URL, headers={"User-Agent": UA})
        with urllib.request.urlopen(req, timeout=120) as r:
            g = r.read(16 * 1024 * 1024)
        if len(g) > 100000 and g[:2] == b"\x1f\x8b":
            write_atomic(CUR / "us-guide.xml.gz", g)
            guide_ok = True
            guide_bytes = len(g)
            log("update: US guide cached (%d bytes)" % guide_bytes)
        else:
            log("update: guide answer was not a gzip file: keeping the old guide")
    except Exception as e:
        log("update: guide download failed (%s): keeping the old guide" % e)
    per_country = {}
    for c in check:
        cc = channel_country(c[0].get("tvg-id", ""))
        per_country[cc] = per_country.get(cc, 0) + 1
    status = {
        "updated": int(time.time()),
        "updated_text": time.strftime("%Y-%m-%d %H:%M:%S"),
        "channels": len(check),
        "countries": per_country,
        "candidates": len(cand),
        "dead": dead,
        "guide": guide_ok,
        "guide_bytes": guide_bytes,
        "seconds": round(time.time() - t0, 1),
    }
    write_atomic(HERE / "status.json", json.dumps(status, indent=1).encode("utf-8"))
    log("update: done in %.1f s: %d channels %s" % (time.time() - t0, len(check), per_country))
    if REQUIRE_GUIDE and not guide_ok:
        log("update: the guide download failed and IPTV_REQUIRE_GUIDE is set: this run fails, nothing is published")
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
