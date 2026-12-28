#!/usr/bin/env python3
"""Publish a Stremio Autoplay release on GitHub (REST API, no extra tools).

  github_release.py release <version> <file> [<file> ...]

- creates the repository Zwyft/stremio-autoplay-tv when it is missing (public),
- creates the release v<version> when it is missing (or reuses it),
- uploads each file as a release asset (an asset with the same name is replaced),
- prints the release page and the asset download links.

The token comes from $GITHUB_TOKEN, or from the stored git credential for github.com.
"""
import json
import os
import subprocess
import sys
import urllib.error
import urllib.parse
import urllib.request

REPO = os.environ.get("SB_GH_REPO", "Zwyft/stremio-autoplay-tv")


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
         "User-Agent": "stremio-autoplay-release", "X-GitHub-Api-Version": "2022-11-28"}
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


def ensure_repo():
    owner, name = REPO.split("/")
    st, j = api("GET", "/repos/" + REPO)
    if st == 200:
        return j
    if st != 404:
        sys.exit("cannot read %s: HTTP %s %s" % (REPO, st, j))
    st, j = api("POST", "/user/repos", {
        "name": name,
        "description": "Stremio client for Android TV that picks and starts the best stream for the TV. 32-bit and 64-bit APKs; updates itself from GitHub releases.",
        "private": False,
        "has_issues": True,
        "has_wiki": False,
    })
    if st != 201:
        sys.exit("cannot create %s: HTTP %s %s" % (REPO, st, j))
    print("created repository", j["html_url"])
    return j


def ensure_release(ver, body):
    tag = "v" + ver
    st, j = api("GET", "/repos/%s/releases/tags/%s" % (REPO, tag))
    if st == 200:
        if body and j.get("body") != body:
            api("PATCH", "/repos/%s/releases/%d" % (REPO, j["id"]), {"body": body})
        return j
    if st != 404:
        sys.exit("cannot read release %s: HTTP %s %s" % (tag, st, j))
    st, j = api("POST", "/repos/%s/releases" % REPO, {
        "tag_name": tag, "name": "Stremio Autoplay " + ver, "body": body,
        "draft": False, "prerelease": False,
    })
    if st != 201:
        sys.exit("cannot create release %s: HTTP %s %s" % (tag, st, j))
    print("created release", j["html_url"])
    return j


def upload(rel, path):
    name = os.path.basename(path)
    for a in rel.get("assets", []):
        if a["name"] == name:
            st, _ = api("DELETE", "/repos/%s/releases/assets/%d" % (REPO, a["id"]))
            if st not in (204, 404):
                sys.exit("cannot remove old asset %s: HTTP %s" % (name, st))
    size = os.path.getsize(path)
    with open(path, "rb") as f:
        data = f.read()
    q = urllib.parse.urlencode({"name": name})
    st, j = api("POST", "https://uploads.github.com/repos/%s/releases/%d/assets?%s" % (REPO, rel["id"], q),
                raw=data, headers={"Content-Type": "application/vnd.android.package-archive"})
    if st != 201:
        sys.exit("cannot upload %s: HTTP %s %s" % (name, st, j))
    print("  uploaded %-42s %9d bytes  digest %s" % (name, size, j.get("digest")))


def main():
    if len(sys.argv) < 4 or sys.argv[1] != "release":
        sys.exit(__doc__)
    ver = sys.argv[2]
    files = sys.argv[3:]
    body = os.environ.get("SB_RELEASE_NOTES", "")
    ensure_repo()
    rel = ensure_release(ver, body)
    for f in files:
        if not os.path.isfile(f):
            sys.exit("missing file " + f)
        upload(rel, f)
    print("release page: https://github.com/%s/releases/tag/v%s" % (REPO, ver))


if __name__ == "__main__":
    main()
