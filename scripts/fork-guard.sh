#!/usr/bin/env bash
# fork-guard.sh : checks that this tree still contains the Stremio Autoplay fork's features.
# scripts/upstream-sync.sh runs it before an upstream merge is committed; run it by hand after big changes too.
#   bash scripts/fork-guard.sh     exit 0 = every fork feature is present, exit 1 = something is missing
set -uo pipefail
WS="$(cd "$(dirname "$0")/.." && pwd)"; cd "$WS"
FAILED=0

need_file()   { [ -f "$1" ] || { echo "GUARD: missing file $1 ($2)"; FAILED=$((FAILED+1)); }; }
need_absent() { [ ! -e "$1" ] || { echo "GUARD: $1 must not exist ($2)"; FAILED=$((FAILED+1)); }; }
need_text()   { if [ -f "$1" ] && grep -qF -- "$2" "$1"; then :; else echo "GUARD: $1 no longer contains: $2  ($3)"; FAILED=$((FAILED+1)); fi; }
need_no_text() { if [ -f "$1" ] && grep -qF -- "$2" "$1"; then echo "GUARD: $1 must not contain: $2  ($3)"; FAILED=$((FAILED+1)); fi; }

# --- files and features of the fork ---
need_file app/src/core/best.c "best-stream scoring (auto-pick)"
need_file app/src/core/best.h "best-stream scoring header"
need_file app/src/core/live.c "live TV channel art"
need_file app/src/core/live.h "live TV channel art header"
need_file app/assets/default_addons.json "default addons (Cinemeta, Torrentio)"
need_file app/tests/best/autoplay_test.c "scoring test"
need_file .github/workflows/upstream-sync.yml "daily GitHub Action that merges Stremio Origin updates"

need_text app/src/core/best.h "best_pick(" "best-stream pick (auto-pick)"
need_text app/src/core/best.h "best_rate(" "stream score (auto-pick)"
need_text app/src/core/best.c "best_rate(" "stream score (auto-pick)"
need_text app/src/core/best.h "TvCaps" "TV probe (TV caps)"

need_text app/src/core/live.c "live_logo_shared" "live TV art: shared badge filter"
need_text app/src/core/live.h "live_logo_shared" "live TV art: shared badge filter"
need_text app/src/core/live.c "SHARED_MIN 4" "live TV art: shared badge filter"
need_text app/src/core/stremio.c "live_logo_shared(it->logo)" "live TV art: logo picked per channel"
need_text app/src/core/stremio.c "seed_default_addons" "default addons on first start"
need_text app/src/screens/board.c "its Live TV row gets them" "live TV row refresh"
need_text app/src/screens/board.c "logo_src(hi" "live TV art in the hero box"
need_text app/src/screens/livehub.c "the logo only when it has none" "live TV art in All channels"
need_text app/src/ui/livewall.c "ch[i].poster[0] ? ch[i].poster : ch[i].logo" "live TV art on the wall"
need_text app/src/ui/widgets.c "it->poster[0] ? it->poster : it->logo[0] ? it->logo" "live TV art in the widgets"

need_file app/src/core/iptv.c "iptv-org: the free IPTV channels in Live TV"
need_file app/src/core/iptv.h "iptv-org header"
need_file box/iptv-org/update.py "the GMKtec box's iptv-org cache: English, alive, US first, atomic daily swap"
need_file box/iptv-org/server.py "the GMKtec box's iptv-org HTTP server (port 8098)"
need_text app/src/core/iptv.c "group-title" "iptv-org: M3U groups and logos"
need_text app/src/core/iptv.c "IPTV_SRC_URL" "iptv-org: the cached playlist (the public copy on any network)"
need_text app/src/core/iptv.c "IPTV_BOX_URL" "iptv-org: the GMKtec box's copy on the home network, tried first"
need_text app/src/core/iptv.h "releases/download/iptv-cache/playlist.m3u" "iptv-org: the public playlist URL"
need_file box/iptv-org/publish.py "the public iptv-org cache: uploads the playlist and guide to the iptv-cache release"
need_file .github/workflows/iptv-cache.yml "daily GitHub Action that rebuilds the public iptv-org cache"
need_text app/src/core/iptv.c "iptvOrgCc_" "iptv-org: countries kept per device"
need_text app/src/core/iptv.c "iptv_state_text" "iptv-org: Settings state line"
need_text app/src/core/iptv.c "iptv_set_country" "iptv-org: countries switched at once"
need_text app/src/core/live.c "iptv_group(" "iptv-org: country groups as Live TV catalogs"
need_text app/src/core/live.c "iptv_streams(" "iptv-org: channels play from the list"
need_text app/src/core/live.c "#define MAXCAT 160" "Live TV: room for the country catalogs"
need_text app/src/screens/livehub.c "#define MAXTAB 180" "All channels: room for the country tabs"
need_text app/src/screens/settings.c '"iptv-org channels"' "iptv-org: switch in Settings > Live TV"
need_text app/src/screens/settings.c '"Sports section"' "Sports: its own switch in Settings > Sports"
# the old playlist / Xtream / epgshare / phone-page code paths are gone
need_no_text app/src/core/iptv.c "player_api.php" "old Xtream login removed"
need_no_text app/src/core/iptv.c "xmltv.php" "old Xtream guide removed"
need_no_text app/src/core/iptv.c "Xtream" "old Xtream code removed"
need_no_text app/src/core/iptv.c "ALL_SOURCES" "old epgshare guide selection removed"
need_no_text app/src/core/epg.c "epgshare" "old epgshare guide code removed"
need_no_text app/src/core/epg.c "epg_next_name" "old epgshare 404 retry removed"
need_no_text app/src/core/httpd.c "/iptv/set" "old IPTV phone page removed"
need_no_text app/src/ui/qrcard.c "qrcard_show_iptv" "old IPTV QR card removed"
need_no_text app/src/screens/settings.c '"IPTV playlist"' "old IPTV playlist row removed"

# Sports: the Nuvio live sports addon in its own row and hub, separate from Live TV
need_text app/src/core/live.h "SPORTS_ALL_ID" "Sports: its own All channels card"
need_text app/src/core/live.c "sports_band" "Sports: its own Home row"
need_text app/src/core/stremio.c "addon_is_sports" "Sports: Nuvio live catalogs told apart"
need_text app/src/core/homeslots.c '"sports"' "Sports: its own Home slot"
need_text app/src/screens/board.c "sports_band" "Sports: Home row built like the rest"
need_text app/src/screens/livehub.c "live_catalogs_sports" "Sports: its own hub list"

need_file app/src/core/epg.c "EPG: the TV guide for the iptv-org channels (XMLTV)"
need_file app/src/core/epg.h "EPG header"
need_text app/src/core/epg.c "inflateInit2" "EPG: .gz guides unpacked on the TV"
need_text app/src/core/epg.c "<programme" "EPG: XMLTV programmes read"
need_text app/src/core/iptv.c "x-tvg-url" "EPG: the M3U header's guide link"
need_text app/src/core/iptv.c "iptv_epg_id" "EPG: each channel's guide id"
need_text app/src/core/net.c "net_fetch_max" "EPG: guide downloads size-capped"
need_text app/src/screens/livehub.c 'T("TV Guide")' "EPG: the guide screen in All channels"
need_text app/src/screens/livehub.c "K_BLUE" "EPG: the blue key opens the guide"
need_text app/src/screens/livehub.c 'T("NOW")' "EPG: now and next under the channel"
need_text app/src/core/epg.c "id_key" "EPG: the guide id match (feed mark @SD/@HD left off)"
need_text app/src/core/epg.c "a later link never adds a second set of programmes" "EPG: the first guide link that lists a channel is its guide (no duplicates from a second guide)"
need_text box/iptv-org/update.py "us-guide-extra.xml.gz" "iptv-epg.org's US guide: the second US guide the cache writes"
need_text box/iptv-org/update.py "iptv-epg.org/files/epg-us.xml.gz" "iptv-epg.org's US guide source"
need_text box/iptv-org/publish.py "guide_extra" "public iptv-org cache: the second US guide is checked and uploaded"
need_text box/iptv-org/server.py "us-guide-extra.xml.gz" "the GMKtec box serves the second US guide"
need_text .github/workflows/iptv-cache.yml "IPTV_GUIDE_EXTRA_URL" "the GitHub cache publishes the second US guide"
need_no_text app/src/core/epg.c "epgshare01" "old epgshare guide host removed"
need_no_text app/src/core/iptv.c "select_epg" "old epgshare country-guide selection removed"

need_text app/src/main.c "always Home" "app starts on Home, no login"
need_text app/src/core/i18n.c "English only" "English only, no dictionaries"
need_text app/src/core/applog.c '{ "autoBest", "true" }' "auto-pick on by default"
need_text app/src/core/applog.c '{ "subsLang", "" }' "subtitles off by default"
need_text app/src/screens/settings.c "Picks the best stream for this TV and starts it" "auto-pick setting text"
need_text app/src/screens/player.c 'store_get("subsLang", "")' "subtitles off by default in the player"
need_text app/src/screens/player.c "sb_logo_of(it" "live TV art in the player loading art"
need_text app/src/screens/welcome.c "no first-run tour" "no first-run tour"
# no support card, support QR or Discord code: the files are gone and nothing calls them
need_absent app/src/screens/supportcard.c "no support card: the card code is removed"
need_absent app/src/screens/supportcard.h "no support card header: removed"
need_absent app/src/ui/support.c "no support QR codes: the QR code is removed"
need_absent app/src/ui/support.h "no support QR header: removed"
need_absent app/src/core/supcard.c "no support card timing: removed"
need_absent app/src/core/supcard.h "no support card timing header: removed"
need_absent app/tests/supcard "support card test: removed with the card"
need_no_text app/src/main.c "supportcard" "no support card is started or fit-checked"
need_no_text app/src/core/app.c "supportcard_" "no support card tick, cover or draw"
need_no_text app/src/screens/settings.c "discord_card" "no Discord card in Settings > About"
need_no_text app/src/screens/settings.c "DISCORD_URL" "no Discord link in the app"
need_no_text app/src/screens/settings.c '"__discord"' "no Discord row in Settings > About"
need_no_text app/src/screens/settings.c "disc_badge" "no Discord badge in Settings > About"
need_no_text app/src/screens/settings.c "Discord" "no Discord code in Settings > About"
need_no_text app/src/screens/welcome.c "welcome_support_url" "no support links in the guide code"
need_no_text app/src/screens/welcome.h "welcome_support_url" "no support links in the guide header"
need_no_text app/src/screens/welcome.c "welcome_github_url" "no support links in the guide code"
need_no_text app/src/screens/welcome.h "welcome_github_url" "no support links in the guide header"
need_no_text app/assets/whatsnew.json "ko-fi.com" "no Ko-fi code or link in the What's new page"
need_no_text app/assets/whatsnew.json "simussu" "no Ko-fi link in the What's new page"
need_no_text app/assets/whatsnew.json "github.com" "no GitHub code or link in the What's new page"
need_no_text app/src/screens/welcome.c "support_draw(" "no support codes in the What's new page"
need_no_text app/src/screens/settings.c "draw_support(" "no support codes in Settings > About"
need_no_text app/src/screens/settings.c "support_draw_side(" "no support codes in Settings > About"
need_text app/assets/whatsnew.json '"title": "Best stream first"' "What's new page lists the fork's updates"
need_text app/assets/whatsnew.json '"title": "Your own IPTV"' "What's new page lists the fork's updates"
need_text app/assets/whatsnew.json '"title": "Log out in Settings"' "What's new says Log out is under Settings > Account"
need_text app/src/screens/settings.c '"Account and system", "Account"' "Settings lists Account in the second group"
need_text app/src/screens/settings.c 'set_act(&acctS[0], "__logout"' "Account's page has the Log out row"
need_text app/assets/whatsnew.json '"title": "TV guide"' "What's new page lists the fork's updates"
need_text app/src/platform/androidtv/plat_atv.c "char caps[640]" "TV probe payload size"

need_text app/src/core/update.c "SB_UPD_REPO" "GitHub updater uses this fork's repository"
need_text app/androidtv/app/src/main/java/app/stremioorigin/tv/MainActivity.java "sameAppKey" "update guard: package name and signing key"
need_text app/androidtv/app/src/main/java/app/stremioorigin/tv/MainActivity.java "The update is not signed with this app's key" "update guard message"
need_text app/androidtv/app/src/main/AndroidManifest.xml "REQUEST_INSTALL_PACKAGES" "in-app update installer"
need_text app/androidtv/app/src/main/res/values/strings.xml "Stremio Autoplay" "app name"
# fork labels: upstream calls its app "Stremio Origin"; the fork name must stay in every label the user sees
need_text app/src/screens/settings.c '"Stremio Autoplay"' "About heading shows the fork name"
need_text app/src/screens/welcome.c '"Stremio Autoplay"' "tour About card shows the fork name"
need_text app/androidtv/app/src/main/java/app/stremioorigin/tv/StartReport.java '"Stremio Autoplay did not start last time"' "start report title shows the fork name"
need_text app/src/screens/crashcard.c '"Stremio Autoplay closed unexpectedly"' "crash card title shows the fork name"
need_text app/src/core/applog.c '"Stremio Autoplay logs - %s' "log header shows the fork name"
need_text app/src/core/crashrep.c '"Stremio Autoplay %s report' "report header shows the fork name"
need_text app/pkg/appinfo.json '"vendor": "Stremio Autoplay"' "app info vendor shows the fork name"
need_text app/pkg/appinfo.json '"title": "Stremio Autoplay"' "app info title shows the fork name"
need_text app/src/main.c 'SDL_CreateWindow("Stremio Autoplay"' "window title shows the fork name"
need_text app/androidtv/app/build.gradle "app.stremioorigin.tv" "package name (installs beside Stremio)"
need_text app/androidtv/app/build.gradle "ver + '-autoplay'" "version name suffix"
need_text app/androidtv/app/build.gradle "SB_KEY_PROPS" "the fork's own signing key"
need_text app/androidtv/app/build.gradle "SB_ABI" "one APK per ABI (32-bit and 64-bit)"
need_text scripts/build-native.sh 'SB_UPD_REPO=\"Zwyft/stremio-autoplay-tv\"' "updater repository in the native build"
need_text scripts/build-native.sh "stremio-autoplay-armv7-" "32-bit update asset name"
need_text scripts/build-native.sh "stremio-autoplay-arm64-" "64-bit update asset name"

# Angel TV: Angel Studios' free titles as a built-in addon (catalogs, title pages, streams)
need_file app/src/core/angel.c "Angel Studios: built-in addon (core/angel.c)"
need_file app/src/core/angel.h "Angel Studios built-in addon header"
need_text app/src/core/angel.c "builtin://angel/manifest.json" "Angel TV: the built-in addon's transport URL"
need_text app/src/core/angel.c "https://www.angel.com/category/free" "Angel TV: free titles from angel.com's Free page"
need_text app/src/core/angel.c "https://api.angelstudios.com/graphql" "Angel TV: streams and episodes from Angel's public API"
need_text app/src/core/angel.c "angel_addon_entry" "Angel TV: the addon's manifest"
need_text app/src/core/net.c "angel_serve(r->url, &r->body, &r->len, &r->status)" "Angel TV: net.c answers the built-in addon's requests"
need_text app/src/core/net.h "net_post_fetch_sync" "Angel TV: a POST with its answer (GraphQL)"
need_text app/src/core/stremio.c "addon_is_angel" "Angel TV: the built-in addon told apart from the account's addons"
need_text app/src/core/stremio.c "angel_ensure();" "Angel TV: the built-in addon kept in the addon list"
need_text app/src/core/angel.c "angel-tv-new" "New on Angel: the third catalog"
need_text app/src/core/angel.c "GuildAvailabilityAction" "New on Angel: the date a film came to Angel for Guild members"
need_text app/src/core/angel.c "carry-me-home" "New on Angel: Carry Me Home kept in the row"
need_text app/src/core/angel.c "fawesome.tv" "New on Angel: a Guild film's free source (Fawesome)"
need_text app/src/core/angel.c "trailers { name source" "New on Angel: a Guild film's trailer from Angel"
need_text app/src/core/angel.c "angel.new.v2" "New on Angel: the row's films kept with their length"
need_text app/src/core/angel.c "originalReleaseDate duration" "New on Angel: the film length asked with the row"

need_absent app/assets/i18n "English only: no translation files"

if [ ! -f app/pkg/appinfo.json ] || ! grep -Eq '"version"[[:space:]]*:[[:space:]]*"[0-9]+\.[0-9]+\.[0-9]+"' app/pkg/appinfo.json; then
  echo "GUARD: app/pkg/appinfo.json has no x.y.z version"; FAILED=$((FAILED+1))
fi

# --- the scoring test on the host (skipped where no working host C compiler exists) ---
TMPD="$WS/.tmp/guard"; mkdir -p "$TMPD"
if printf '#include <stdio.h>\nint main(void){puts("ok");return 0;}\n' | cc -x c - -o "$TMPD/cc-probe" 2>/dev/null && [ "$("$TMPD/cc-probe" 2>/dev/null || true)" = "ok" ]; then
  if cc -std=c11 -D_GNU_SOURCE -DSB_BEST_PURE -I app/src -I app/third_party/cjson \
      app/tests/best/autoplay_test.c app/src/core/best.c app/third_party/cjson/cJSON.c -lm \
      -o "$TMPD/autoplay_test" 2>"$TMPD/build.log"; then
    if "$TMPD/autoplay_test" >"$TMPD/run.log" 2>&1; then
      echo "GUARD: scoring test: $(grep -c '^ok:' "$TMPD/run.log") checks ok"
    else
      echo "GUARD: scoring test FAILED"; tail -5 "$TMPD/run.log"; FAILED=$((FAILED+1))
    fi
  else
    echo "GUARD: scoring test does not compile"; tail -5 "$TMPD/build.log"; FAILED=$((FAILED+1))
  fi
else
  echo "GUARD: no working host C compiler here: scoring test skipped"
fi

if [ "$FAILED" != 0 ]; then echo "GUARD: $FAILED fork feature check(s) FAILED"; exit 1; fi
echo "GUARD: every fork feature is present"
