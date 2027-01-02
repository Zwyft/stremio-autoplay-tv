#!/usr/bin/env python3
"""Download the iptv-org main playlist, keep English channels from the
countries the TV app offers, drop dead streams, and write one cached copy.

Order: United States first, then the other countries (UK, CA, AU, IE, NZ, ZA, SG).
The new playlist is written to a temp file, checked, and only then swapped in
(the old copy stays when the download or the check fails). The US TV guide
(epg.kanya.io, the guide the iptv-org playlist names) is cached beside it, and
so is a second US guide made from iptv-epg.org's US guide for the playlist's US
channels: the app reads the main guide first and the second one only fills the
channels the main guide does not list (and stands in when the main guide
fails). Its link is the second link of the playlist header's x-tvg-url.

Where the playlist header's x-tvg-url points: IPTV_GUIDE_URL, or IPTV_PUBLIC_BASE +
/guide/us.xml.gz, then IPTV_GUIDE_EXTRA_URL, or IPTV_PUBLIC_BASE + /guide/us-extra.xml.gz.
Defaults: the home box's LAN server. The GitHub Action .github/workflows/
iptv-cache.yml sets both to the guide assets it publishes (release tag iptv-cache).
IPTV_REQUIRE_GUIDE=1 makes a failed guide download fail the run (exit 1) instead of keeping the
old guide: the workflow sets it, so nothing is published with the old guide.
"""
import calendar
import concurrent.futures
import gzip
import html
import io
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
EXTRA_URL = os.environ.get("IPTV_EPG_URL", "https://iptv-epg.org/files/epg-us.xml.gz")
PUBLIC = os.environ.get("IPTV_PUBLIC_BASE", "http://192.168.4.40:8098")
GUIDE_PUBLIC = os.environ.get("IPTV_GUIDE_URL", PUBLIC + "/guide/us.xml.gz")
GUIDE_EXTRA_PUBLIC = os.environ.get("IPTV_GUIDE_EXTRA_URL", PUBLIC + "/guide/us-extra.xml.gz")
REQUIRE_GUIDE = os.environ.get("IPTV_REQUIRE_GUIDE", "") == "1"
UA = "Mozilla/5.0 (StremioAutoplay iptv-org cache)"

COUNTRIES = ["us", "uk", "ca", "au", "ie", "nz", "za", "sg"]
COUNTRY_ORDER = {c: i for i, c in enumerate(COUNTRIES)}
MIN_CHANNELS = 30
WORKERS = 48
TIMEOUT = 6
MAX_PLAYLIST = 32768
MAX_ATTR = 700
GUIDE_MAX = 16 * 1024 * 1024            # the main US guide (about 5 MB now)
EXTRA_MAX = 128 * 1024 * 1024           # iptv-epg.org's full US guide (about 67 MB gz, 1.1M programmes)
EXTRA_WINDOW_PAST = 6 * 3600            # the app keeps programmes from 6 hours back ...
EXTRA_WINDOW_FUTURE = 5 * 86400         # ... to 5 days ahead ...
EXTRA_PER_CHANNEL = 300                 # ... and 300 per channel: no more than it will keep
EXTRA_TOTAL = 60000
EPG_TITLE_MAX = 79                      # bytes the app keeps of a title (EPG_TITLE 80 with its NUL)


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


def guide_key(s):
    """The app's guide id match (epg.c id_key): the part before '@', lower case, letters and digits only."""
    b = s.split("@", 1)[0]
    return "".join(c.lower() for c in b if c.isalnum())


def guide_ts(s):
    """"YYYYMMDDhhmmss +ZZZZ" (an XMLTV time) -> seconds since 1970 (UTC), or None."""
    m = re.match(r"\s*(\d{4})(\d{2})(\d{2})(\d{2})(\d{2})(\d{2})(?:\s*([+-])(\d{2})(\d{2}))?", s or "")
    if not m:
        return None
    y, mo, d, h, mi, se = (int(x) for x in m.groups()[:6])
    if y < 1970 or not (1 <= mo <= 12 and 1 <= d <= 31 and h < 24 and mi < 60 and se <= 60):
        return None
    t = calendar.timegm((y, mo, d, h, mi, se, 0, 0, 0))
    if m.group(7):
        off = int(m.group(8)) * 3600 + int(m.group(9)) * 60
        t -= off if m.group(7) == "+" else -off
    return t


def guide_ts_out(t):
    return time.strftime("%Y%m%d%H%M%S +0000", time.gmtime(t))


def xml_esc(s):
    return s.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;").replace('"', "&quot;")


def guide_title(s):
    """A programme title as the app keeps it: tags out, entities back, one line, 79 bytes at most."""
    s = re.sub(r"<!\[CDATA\[(.*?)\]\]>", lambda m: m.group(1), s or "")
    s = html.unescape(re.sub(r"<[^>]*>", "", s))
    s = " ".join("".join(c if ord(c) >= 0x20 else " " for c in s).split())
    b = s.encode("utf-8")
    if len(b) > EPG_TITLE_MAX:
        b = b[:EPG_TITLE_MAX]
        while b and (b[-1] & 0xC0) == 0x80:
            b = b[:-1]
        s = b.decode("utf-8", "ignore")
    return s


def build_extra_guide(us_channels, gz_bytes, now):
    """The second US guide from iptv-epg.org's US guide (its gz bytes): the programmes of the playlist's US
    channels, 6 hours back to 5 days ahead, 300 a channel and EXTRA_TOTAL in all, written under the playlist's
    own tvg-id (the app then matches them exactly). Returns (gz bytes, channels, programmes); (None, 0, 0) when
    no programme is found."""
    exact = {tid for tid, _ in us_channels}
    by_key = {}
    for tid, _ in us_channels:
        by_key.setdefault(guide_key(tid), tid)
    names = dict(us_channels)
    targets = {}

    def target(gid):  # the playlist's US ids a guide channel stands for (the app's own rule: the id, else its key)
        if gid not in targets:
            if gid in exact:
                targets[gid] = [gid]
            else:
                k = by_key.get(guide_key(gid))
                targets[gid] = [k] if k else []
        return targets[gid]

    lo, hi = now - EXTRA_WINDOW_PAST, now + EXTRA_WINDOW_FUTURE
    progs = {}
    total = 0
    cur = None      # [channel, start, stop, title] of the programme being read
    tag = None      # the opening tag of a <programme> until its '>' arrives (it can span lines)

    def add(ch, s, e, title):
        nonlocal total
        for tid in target(ch):
            if total >= EXTRA_TOTAL:
                break
            ps = progs.setdefault(tid, [])
            if len(ps) < EXTRA_PER_CHANNEL:
                ps.append((s, e, title))
                total += 1

    with gzip.GzipFile(fileobj=io.BytesIO(gz_bytes)) as f:
        for raw in f:
            line = raw.decode("utf-8", "replace")
            if cur is None:
                if tag is None:
                    i = line.find("<programme")
                    nxt = line[i + 10:i + 11] if i >= 0 else ""
                    if i < 0 or (nxt and nxt != ">" and not nxt.isspace()):
                        continue
                    tag = line[i:]
                else:
                    tag += line
                gt = tag.find(">")
                if gt < 0:
                    if len(tag) > 8192:  # (not a programme element after all: drop it)
                        tag = None
                    continue
                head, rest = tag[:gt + 1], tag[gt + 1:]
                tag = None
                if head[gt - 1] == "/":  # (an empty <programme .../>)
                    continue
                m = [re.search(r'\b' + k + r'="([^"]*)"', head) for k in ("channel", "start", "stop")]
                if not all(m):
                    continue
                s, e = guide_ts(m[1].group(1)), guide_ts(m[2].group(1))
                if s is None or e is None or e <= s or e <= lo or s >= hi:
                    continue
                cur = [m[0].group(1), s, e, ""]
            else:
                rest = line
            if not cur[3] and "<title" in rest:
                m = re.search(r"<title[^>]*>(.*?)</title>", rest)
                if m:
                    cur[3] = guide_title(m.group(1))
            if "</programme>" in rest:
                if cur[3]:
                    add(cur[0], cur[1], cur[2], cur[3])
                cur = None
    if not total:
        return None, 0, 0
    out = ['<?xml version="1.0" encoding="UTF-8"?>',
           '<tv source-info-name="IPTV-EPG.org" source-info-url="https://iptv-epg.org">']
    for tid, _ in us_channels:
        if tid in progs:
            out.append('  <channel id="%s"><display-name>%s</display-name></channel>' % (xml_esc(tid), xml_esc(names[tid])))
    for tid, _ in us_channels:
        ps = progs.get(tid)
        if not ps:
            continue
        ps.sort(key=lambda p: p[0])
        for s, e, title in ps:
            out.append('  <programme start="%s" stop="%s" channel="%s"><title lang="en">%s</title></programme>' % (
                guide_ts_out(s), guide_ts_out(e), xml_esc(tid), xml_esc(title)))
    out.append("</tv>")
    body = ("\n".join(out) + "\n").encode("utf-8")
    buf = io.BytesIO()
    with gzip.GzipFile(fileobj=buf, mode="wb", mtime=0) as g:
        g.write(body)
    return buf.getvalue(), len(progs), total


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


def fetch_guide(url, cap, timeout):
    """The bytes of a guide link (None when it is not a gzip file or is too big)."""
    req = urllib.request.Request(url, headers={"User-Agent": UA})
    with urllib.request.urlopen(req, timeout=timeout) as r:
        g = r.read(cap + 1)
    if len(g) > cap or len(g) <= 100000 or g[:2] != b"\x1f\x8b":
        return None
    return g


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

    # the US guides: the main one (kanya, the guide the iptv-org playlist names), then iptv-epg.org's US guide
    guide_gz = None
    guide_ok = False
    guide_bytes = 0
    try:
        guide_gz = fetch_guide(GUIDE_URL, GUIDE_MAX, 120)
        if guide_gz:
            guide_ok = True
            guide_bytes = len(guide_gz)
            log("update: US guide cached (%d bytes)" % guide_bytes)
        else:
            log("update: guide answer was not a gzip file: keeping the old guide")
    except Exception as e:
        log("update: guide download failed (%s): keeping the old guide" % e)
    extra_gz = None
    extra_ok = False
    extra_ch = extra_prog = extra_bytes = 0
    try:
        src = fetch_guide(EXTRA_URL, EXTRA_MAX, 180)
        if not src:
            raise ValueError("not a gzip file or too big")
        log("update: iptv-epg.org US guide downloaded (%d bytes), building the second US guide" % len(src))
        us = [(c["tvg-id"], c["name"]) for c in picked if c["country"] == "us"]
        extra_gz, extra_ch, extra_prog = build_extra_guide(us, src, time.time())
        if not extra_gz:
            raise ValueError("no programme for the playlist's US channels")
        extra_ok = True
        extra_bytes = len(extra_gz)
        log("update: second US guide built: %d channels, %d programmes (%d bytes)" % (extra_ch, extra_prog, extra_bytes))
    except Exception as e:
        log("update: iptv-epg.org US guide failed (%s): keeping the old second guide" % e)

    tvg = GUIDE_PUBLIC + ("," + GUIDE_EXTRA_PUBLIC if extra_ok else "")
    lines = ['#EXTM3U x-tvg-url="%s"' % tvg]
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
    # the US guides (one cached copy each; the header above points to them)
    if guide_ok and guide_gz:
        write_atomic(CUR / "us-guide.xml.gz", guide_gz)
    if extra_ok and extra_gz:
        write_atomic(CUR / "us-guide-extra.xml.gz", extra_gz)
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
        "guide_extra": extra_ok,
        "guide_extra_bytes": extra_bytes,
        "guide_extra_channels": extra_ch,
        "guide_extra_programmes": extra_prog,
        "seconds": round(time.time() - t0, 1),
    }
    write_atomic(HERE / "status.json", json.dumps(status, indent=1).encode("utf-8"))
    log("update: done in %.1f s: %d channels %s" % (time.time() - t0, len(check), per_country))
    if REQUIRE_GUIDE and not (guide_ok and extra_ok):
        log("update: a US guide failed and IPTV_REQUIRE_GUIDE is set: this run fails, nothing is published")
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
