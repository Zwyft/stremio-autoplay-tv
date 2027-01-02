#!/usr/bin/env python3
"""Publish the cached playlist and US guide as the public copy on GitHub.

  publish.py

Uploads current/playlist.m3u, current/us-guide.xml.gz, current/us-guide-extra.xml.gz and status.json
to the prerelease tagged "iptv-cache" in Zwyft/stremio-autoplay-tv (an asset with the same name is
replaced). The app
loads that copy on any network:
  https://github.com/Zwyft/stremio-autoplay-tv/releases/download/iptv-cache/playlist.m3u
The release is a prerelease on purpose: the app's own update check skips prereleases, and the
repository's "Latest" release stays the app release. The GitHub Action
.github/workflows/iptv-cache.yml runs update.py (with IPTV_GUIDE_URL pointing at the published
guide) and then this script. The token comes from $GITHUB_TOKEN, or from the stored git
credential for github.com (the same as scripts/github_release.py).

Nothing is deleted or uploaded until playlist.m3u, us-guide.xml.gz, us-guide-extra.xml.gz and
status.json are all there (non-empty) and status.json says both guides are in ("guide": true and
"guide_extra": true): a run whose guide download failed stops here and leaves the playlist and
guides on GitHub as they are.
"""
import json
import os
import subprocess
import sys
import urllib.error
import urllib.parse
import urllib.request

REPO = os.environ.get("SB_GH_REPO", "Zwyft/stremio-autoplay-tv")
TAG = "iptv-cache"
NAME = "IPTV cache (daily playlist and US guide)"
BODY = ("The public copy of the iptv-org channel list and the US TV guide for Stremio Autoplay, "
        "rebuilt daily by the IPTV cache workflow. A prerelease on purpose: it holds no app APK, "
        "and the app updates come from the other releases.\n\n"
        "- `playlist.m3u` - English channels of the offered countries, alive streams only, US first\n"
        "- `us-guide.xml.gz` - the cached US TV guide (the playlist's first `x-tvg-url` link)\n"
        "- `us-guide-extra.xml.gz` - the second US guide from iptv-epg.org (the playlist's second "
        "`x-tvg-url` link: the app uses it only for channels the first guide does not list)\n"
        "- `status.json` - channels, per-country counts, last update\n")
HERE = os.path.dirname(os.path.abspath(__file__))
FILES = [
    (os.path.join(HERE, "current", "playlist.m3u"), "audio/x-mpegurl; charset=utf-8"),
    (os.path.join(HERE, "current", "us-guide.xml.gz"), "application/gzip"),
    (os.path.join(HERE, "current", "us-guide-extra.xml.gz"), "application/gzip"),
    (os.path.join(HERE, "status.json"), "application/json"),
]


def token():
    t = os.environ.get("GITHUB_TOKEN")
    if t:
        return t
    p = subprocess.run(["git", "credential", "fill"],
                       input="protocol=https\nhost=github.com\n\n",
                       capture_output=True, text=True,
                       env={**os.environ, "GIT_TERMINAL_PROMPT": "0"})
    for line in p.stdout.splitlines():
        if line.startswith("password="):
            return line.split("=", 1)[1]
    sys.exit("no GitHub token: set GITHUB_TOKEN or store a git credential for github.com")


def api(method, path, data=None, headers=None, raw=None):
    url = path if path.startswith("https://") else "https://api.github.com" + path
    h = {"Authorization": "Bearer " + token(), "Accept": "application/vnd.github+json",
         "User-Agent": "stremio-autoplay-iptv-cache", "X-GitHub-Api-Version": "2022-11-28"}
    if headers:
        h.update(headers)
    body = raw
    if data is not None:
        body = json.dumps(data).encode()
        h["Content-Type"] = "application/json"
    req = urllib.request.Request(url, data=body, method=method, headers=h)
    try:
        with urllib.request.urlopen(req, timeout=600) as r:
            b = r.read()
            return r.status, (json.loads(b) if b[:1] in (b"{", b"[") else b)
    except urllib.error.HTTPError as e:
        b = e.read()
        try:
            j = json.loads(b)
        except Exception:
            j = b.decode(errors="replace")
        return e.code, j


def ensure_release():
    st, j = api("GET", "/repos/%s/releases/tags/%s" % (REPO, TAG))
    if st == 200:
        if j.get("body") != BODY or j.get("name") != NAME or not j.get("prerelease") or j.get("draft"):
            st, j = api("PATCH", "/repos/%s/releases/%d" % (REPO, j["id"]),
                        {"name": NAME, "body": BODY, "prerelease": True, "draft": False})
            if st != 200:
                sys.exit("cannot update release %s: HTTP %s %s" % (TAG, st, j))
        return j
    if st != 404:
        sys.exit("cannot read release %s: HTTP %s %s" % (TAG, st, j))
    st, j = api("POST", "/repos/%s/releases" % REPO, {
        "tag_name": TAG, "name": NAME, "body": BODY, "draft": False, "prerelease": True,
    })
    if st != 201:
        sys.exit("cannot create release %s: HTTP %s %s" % (TAG, st, j))
    print("created prerelease", j["html_url"])
    return j


def check_files():
    """Every file must be there before any asset is deleted or uploaded (no API call is made here)."""
    missing = []
    for path, _ in FILES:
        if not os.path.isfile(path) or os.path.getsize(path) == 0:
            missing.append(os.path.relpath(path, HERE).replace(os.sep, "/"))
    if missing:
        sys.exit("missing or empty: %s; nothing was deleted or uploaded (the copy on GitHub is unchanged)" % ", ".join(missing))
    try:
        with open(os.path.join(HERE, "status.json"), "rb") as f:
            status = json.load(f)
    except Exception as e:
        sys.exit("status.json cannot be read (%s); nothing was deleted or uploaded (the copy on GitHub is unchanged)" % e)
    if not isinstance(status, dict) or status.get("guide") is not True:
        sys.exit("status.json says the guide download failed (guide: %r); nothing was deleted or uploaded (the copy on GitHub is unchanged)" % (status.get("guide") if isinstance(status, dict) else None,))
    if status.get("guide_extra") is not True:
        sys.exit("status.json says the iptv-epg.org guide failed (guide_extra: %r); nothing was deleted or uploaded (the copy on GitHub is unchanged)" % (status.get("guide_extra"),))


def upload(rel, path, ctype):
    name = os.path.basename(path)
    if not os.path.isfile(path):
        sys.exit("missing file %s; nothing was deleted or uploaded" % path)  # (never remove the old asset without the new file)
    for a in rel.get("assets", []):
        if a["name"] == name:
            st, _ = api("DELETE", "/repos/%s/releases/assets/%d" % (REPO, a["id"]))
            if st not in (204, 404):
                sys.exit("cannot remove old asset %s: HTTP %s" % (name, st))
    with open(path, "rb") as f:
        data = f.read()
    q = urllib.parse.urlencode({"name": name})
    st, j = api("POST", "https://uploads.github.com/repos/%s/releases/%d/assets?%s" % (REPO, rel["id"], q),
                raw=data, headers={"Content-Type": ctype})
    if st != 201:
        sys.exit("cannot upload %s: HTTP %s %s" % (name, st, j))
    print("  uploaded %-20s %9d bytes  digest %s" % (name, len(data), j.get("digest")))


def main():
    check_files()  # (before ensure_release and every delete or upload: nothing on GitHub is touched when a file is missing)
    rel = ensure_release()
    for path, ctype in FILES:
        upload(rel, path, ctype)
    print("public playlist: https://github.com/%s/releases/download/%s/playlist.m3u" % (REPO, TAG))
    print("public guide:    https://github.com/%s/releases/download/%s/us-guide.xml.gz" % (REPO, TAG))
    print("public extra:    https://github.com/%s/releases/download/%s/us-guide-extra.xml.gz" % (REPO, TAG))


if __name__ == "__main__":
    main()
