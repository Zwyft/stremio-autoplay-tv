#!/usr/bin/env bash
# upstream-sync.sh : merge new Stremio Origin (upstream) source into this fork and keep the fork's features.
#
#   scripts/upstream-sync.sh            merge + version bump + commit (nothing is built or pushed)
#   scripts/upstream-sync.sh --check    exit 0: up to date; exit 3: upstream has new commits; changes nothing
#   scripts/upstream-sync.sh --build    merge, then build both APKs into dist/ (scripts/release.sh --build-only)
#   scripts/upstream-sync.sh --push     merge, then push main and the upstream snapshot branch to origin
#   scripts/upstream-sync.sh --release  merge, build, push, and publish the GitHub release (notes = upstream commits)
#
# Upstream: https://github.com/stremio-origin/androidtv, branch main
#   (override for tests: SB_UPSTREAM_REPO and SB_UPSTREAM_BRANCH).
#
# How it merges: the branch 'upstream' holds snapshots of the upstream source placed under app/ (one commit per
# upstream state; the files listed in scripts/upstream-lf.txt are stored with LF, as this fork keeps them).
# Merging that branch into main is a normal git 3-way merge: the upstream changes since the last snapshot are
# applied onto the fork. Where upstream changed lines that the fork also changed, the merge stops and nothing
# is changed. Before the merge commit: app/assets/i18n is removed again (English only), the fork version is
# bumped (app/pkg/appinfo.json, max(fork, upstream) + 1 patch, only when app code changed), the version lines in
# README.md / DEVELOPMENT.md follow, and scripts/fork-guard.sh checks that every fork feature is still there.
set -euo pipefail
WS="$(cd "$(dirname "$0")/.." && pwd)"; cd "$WS"
UP_REPO="${SB_UPSTREAM_REPO:-https://github.com/stremio-origin/androidtv.git}"
UP_BRANCH="${SB_UPSTREAM_BRANCH:-main}"
SNAP="upstream"
MODE=merge; DO_BUILD=0; DO_PUSH=0; DO_RELEASE=0
for a in "$@"; do case "$a" in
  --check) MODE=check ;;
  --build) DO_BUILD=1 ;;
  --push) DO_PUSH=1 ;;
  --release) DO_RELEASE=1; DO_BUILD=1; DO_PUSH=1 ;;
  -h|--help) sed -n '2,19p' "$0"; exit 0 ;;
  *) echo "upstream-sync: unknown option $a" >&2; exit 2 ;;
esac; done
say() { echo "[sync] $*"; }

git rev-parse --verify -q HEAD >/dev/null || { echo "not a git work tree: $WS" >&2; exit 2; }
CUR_BRANCH="$(git symbolic-ref --short -q HEAD || true)"
mkdir -p "$WS/.tmp"

# --- the upstream state and the snapshot branch ---
say "fetch: $UP_REPO ($UP_BRANCH)"
git fetch -q --no-tags "$UP_REPO" "+refs/heads/$UP_BRANCH:refs/remotes/upstream/$UP_BRANCH"
UPSHA="$(git rev-parse "refs/remotes/upstream/$UP_BRANCH")"
if ! git rev-parse -q --verify "refs/heads/$SNAP" >/dev/null; then
  if ! git rev-parse -q --verify "refs/remotes/origin/$SNAP" >/dev/null; then
    git fetch -q origin "+refs/heads/$SNAP:refs/remotes/origin/$SNAP" 2>/dev/null || true
  fi
  if git rev-parse -q --verify "refs/remotes/origin/$SNAP" >/dev/null; then
    git branch "$SNAP" "refs/remotes/origin/$SNAP"
  fi
fi
SNAP_OLD="$(git rev-parse -q --verify "refs/heads/$SNAP" || true)"
PREV_UP=""
if [ -n "$SNAP_OLD" ]; then PREV_UP="$(git log -1 --format=%B "$SNAP_OLD" | sed -n 's/^Upstream-Commit: //p' | head -1)"; fi

# The upstream tree under app/, with the fork's LF files stored as LF (so line endings alone never conflict).
build_snapshot_tree() {
  local idx="$WS/.tmp/sync-index.$$" p sha new tree
  rm -f "$idx"
  GIT_INDEX_FILE="$idx" git read-tree --prefix=app/ "$UPSHA"
  while IFS= read -r p; do
    case "$p" in ''|'#'*) continue ;; esac
    sha="$(GIT_INDEX_FILE="$idx" git ls-files -s -- "app/$p" | awk '{print $2}')"
    [ -n "$sha" ] || continue
    new="$(git cat-file blob "$sha" | tr -d '\r' | git hash-object -w --stdin)"
    GIT_INDEX_FILE="$idx" git update-index --cacheinfo "100644,$new,app/$p"
  done < "$WS/scripts/upstream-lf.txt"
  tree="$(GIT_INDEX_FILE="$idx" git write-tree)"
  rm -f "$idx"
  echo "$tree"
}
TREE="$(build_snapshot_tree)"

if [ -n "$SNAP_OLD" ] && [ "$(git rev-parse "$SNAP_OLD^{tree}")" = "$TREE" ] && git merge-base --is-ancestor "$SNAP_OLD" HEAD 2>/dev/null; then
  say "up to date: Stremio Origin ${UPSHA:0:7} is already merged"
  exit 0
fi

UPLIST=""
if [ -n "$PREV_UP" ] && git cat-file -e "$PREV_UP^{commit}" 2>/dev/null; then
  UPLIST="$(git log --format='- %s' "$PREV_UP..$UPSHA" 2>/dev/null | head -30 || true)"
fi
if [ -z "$UPLIST" ]; then UPLIST="$(git log --format='- %s' -5 "$UPSHA")"; fi

if [ "$MODE" = check ]; then
  say "new Stremio Origin commits (${UPSHA:0:7}):"
  printf '%s\n' "$UPLIST" | sed 's/^/  /'
  exit 3
fi

# --- merge mode: the tree must be clean and on main ---
if [ -n "$(git status --porcelain --untracked-files=no)" ]; then
  echo "[sync] the working tree has uncommitted changes: commit or stash them first" >&2
  git status --short --untracked-files=no >&2
  exit 1
fi
[ "$CUR_BRANCH" = main ] || { echo "[sync] checkout main first (now on '${CUR_BRANCH:-detached HEAD}')" >&2; exit 1; }

write_snapshot() {
  local snap_msg snap_new
  snap_msg="Upstream stremio-origin/androidtv @ $UPSHA

Upstream-Commit: $UPSHA"
  if [ -n "$SNAP_OLD" ]; then snap_new="$(printf '%s\n' "$snap_msg" | git commit-tree "$TREE" -p "$SNAP_OLD")"
  else snap_new="$(printf '%s\n' "$snap_msg" | git commit-tree "$TREE")"; fi
  git update-ref "refs/heads/$SNAP" "$snap_new"
  say "snapshot: Stremio Origin ${UPSHA:0:7} on branch '$SNAP'"
}

if [ -z "$SNAP_OLD" ]; then
  # First sync: connect the two histories. The fork tree already holds this upstream state plus the fork's
  # features, so the link merge keeps our tree (-s ours) and only records the snapshot as a parent.
  write_snapshot
  git merge -s ours --allow-unrelated-histories -q \
    -m "Link Stremio Origin @ ${UPSHA:0:7}: base for upstream merges (source snapshot under app/)" "$SNAP"
  say "linked first upstream snapshot ${UPSHA:0:7}; the fork tree is unchanged"
  if [ "$DO_PUSH" = 1 ]; then git push origin "HEAD:main" "refs/heads/$SNAP:refs/heads/$SNAP"; fi
  exit 0
fi

# --- version: bump max(fork, upstream) by one patch when app code changed ---
UPVER="$(git show "$UPSHA:pkg/appinfo.json" | grep -o '"version"[[:space:]]*:[[:space:]]*"[^"]*"' | sed 's/.*"\([^"]*\)"$/\1/' || true)"
OLDVER="$(grep -o '"version"[[:space:]]*:[[:space:]]*"[^"]*"' app/pkg/appinfo.json | sed 's/.*"\([^"]*\)"$/\1/')"
MAXVER="$OLDVER"
if [ -n "$UPVER" ] && [ "$UPVER" != "$OLDVER" ] && [ "$(printf '%s\n%s\n' "$OLDVER" "$UPVER" | sort -V | tail -1)" = "$UPVER" ]; then MAXVER="$UPVER"; fi
if ! printf '%s' "$MAXVER" | grep -Eq '^[0-9]+\.[0-9]+\.[0-9]+$'; then
  echo "[sync] cannot read the version (fork '$OLDVER', upstream '$UPVER')" >&2; exit 1
fi
IFS=. read -r VM Vm Vp <<< "$MAXVER"
NEWP=$((Vp+1)); NEWVER="$VM.$Vm.$NEWP"; VCODE=$((VM*10000+Vm*100+NEWP+1))
CODE_CHANGED=1
if git cat-file -e "$PREV_UP^{commit}" 2>/dev/null; then
  # code paths of the upstream source (app/README.md and app/docs are documentation only)
  if [ -z "$(git diff --name-only "$PREV_UP" "$UPSHA" -- src androidtv pkg assets third_party tests tools)" ]; then CODE_CHANGED=0; fi
fi

# --- snapshot commit and the 3-way merge into main ---
write_snapshot
PRE="$(git rev-parse HEAD)"
if ! git merge --no-commit --no-ff -q "$SNAP" >/dev/null 2>&1; then :; fi

# mechanical conflicts the script resolves itself: appinfo.json takes upstream's file (the version is set below);
# translation files stay deleted (English only). Anything else stops the merge.
while IFS= read -r f; do
  [ -n "$f" ] || continue
  case "$f" in
    app/pkg/appinfo.json) git checkout --theirs -- "$f"; git add -- "$f" ;;
    app/assets/i18n/*) git rm -q --ignore-unmatch -- "$f" ;;
  esac
done <<< "$(git diff --name-only --diff-filter=U || true)"
UNRESOLVED="$(git diff --name-only --diff-filter=U || true)"
if [ -n "$UNRESOLVED" ] || ! git rev-parse -q --verify MERGE_HEAD >/dev/null; then
  git merge --abort 2>/dev/null || git reset --hard "$PRE" >/dev/null
  if [ -z "$UNRESOLVED" ]; then echo "[sync] git merge did not start (see 'git status'); nothing was changed" >&2; exit 1; fi
  echo "[sync] CONFLICT: Stremio Origin changed lines that this fork also changed. Nothing was changed:"
  printf '%s\n' "$UNRESOLVED" | sed 's/^/    /'
  echo "[sync] the new upstream snapshot is on branch '$SNAP'. Fix it by hand:"
  echo "    git merge $SNAP      # edit the files, git add them, git commit"
  exit 1
fi

if [ -e app/assets/i18n ] || [ -n "$(git ls-files -- app/assets/i18n)" ]; then
  git rm -r -q --ignore-unmatch -- app/assets/i18n >/dev/null 2>&1 || true
  rm -rf app/assets/i18n
  say "app/assets/i18n removed again (English only)"
fi

# an appinfo.json conflict takes upstream's file (which says "Stremio Origin"): put the fork's name back
sed -i -E 's/("vendor"[[:space:]]*:[[:space:]]*")[^"]*(")/\1Stremio Autoplay\2/; s/("title"[[:space:]]*:[[:space:]]*")[^"]*(")/\1Stremio Autoplay\2/' app/pkg/appinfo.json

if [ "$CODE_CHANGED" = 1 ]; then
  sed -i -E 's/("version"[[:space:]]*:[[:space:]]*")[^"]*(")/\1'"$NEWVER"'\2/' app/pkg/appinfo.json
  for doc in README.md DEVELOPMENT.md; do
    [ -f "$doc" ] || continue
    sed -i -E 's/`[0-9]+\.[0-9]+\.[0-9]+-autoplay` \(versionCode [0-9]+\)/`'"$NEWVER"'-autoplay` (versionCode '"$VCODE"')/g' "$doc"
  done
  say "version: $OLDVER -> $NEWVER (versionCode $VCODE)"
else
  say "upstream changed documentation only: no version bump"
fi
git add -u

if ! bash scripts/fork-guard.sh; then
  git reset --hard "$PRE" >/dev/null
  if [ -e app/assets/i18n ] && [ -z "$(git ls-files -- app/assets/i18n)" ]; then rm -rf app/assets/i18n; fi
  echo "[sync] the fork guard failed: the merge was dropped, nothing was changed" >&2
  exit 1
fi

if [ "$CODE_CHANGED" = 1 ]; then VERLINE="Version: $NEWVER (versionCode $VCODE)."
else VERLINE="No app code changed: no version bump."; fi
git commit -q -m "Merge Stremio Origin @ ${UPSHA:0:7} into the fork

Upstream commits:
$UPLIST

Fork features kept (scripts/fork-guard.sh passed). $VERLINE"
say "committed: $(git log -1 --format='%h %s')"

# --- optional: build / push / release ---
if [ "$DO_BUILD" = 1 ]; then
  if [ "$CODE_CHANGED" = 1 ]; then
    say "build: native libs and APKs for the 32-bit and 64-bit TVs"
    bash scripts/release.sh --build-only
  else
    say "no app code in this update: the APK build and release are skipped"
    DO_BUILD=0; DO_RELEASE=0
  fi
fi
if [ "$DO_PUSH" = 1 ]; then
  git push origin "HEAD:main" "refs/heads/$SNAP:refs/heads/$SNAP"
  say "pushed main and $SNAP to origin"
fi
if [ "$DO_RELEASE" = 1 ]; then
  NOTES="$WS/.tmp/notes-upstream-$NEWVER.txt"
  {
    echo "Stremio Origin @ ${UPSHA:0:7} merged into Stremio Autoplay $NEWVER."
    echo
    echo "From Stremio Origin:"
    printf '%s\n' "$UPLIST"
    echo
    echo "Fork features stay: best-stream auto-pick, live TV channel art, default addons (Cinemeta, Torrentio), Home on start, English only, subtitles off by default, and GitHub self-updates with the package and signing-key check."
  } > "$NOTES"
  SB_SKIP_BUILD=1 bash scripts/release.sh "$NOTES"
  say "released $NEWVER"
fi
exit 0
