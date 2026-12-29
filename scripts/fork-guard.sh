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

need_file app/src/core/iptv.c "IPTV playlists (M3U link or Xtream Codes login) in Live TV"
need_file app/src/core/iptv.h "IPTV playlist header"
need_text app/src/core/iptv.c "group-title" "IPTV: M3U playlist groups and logos"
need_text app/src/core/iptv.c "player_api.php" "IPTV: Xtream Codes login and channels"
need_text app/src/core/iptv.c "iptv_state_text" "IPTV: Settings state line"
need_text app/src/core/live.c "iptv_group(" "IPTV: groups as Live TV catalogs"
need_text app/src/core/live.c "iptv_streams(" "IPTV: channels play from the playlist"
need_text app/src/core/live.c "#define MAXCAT 160" "Live TV: room for IPTV group catalogs"
need_text app/src/screens/livehub.c "#define MAXTAB 180" "All channels: room for IPTV group tabs"
need_text app/src/core/httpd.c "/iptv/set" "IPTV: phone page to add a playlist"
need_text app/src/ui/qrcard.c "qrcard_show_iptv" "IPTV: phone code card in Settings > Live TV"
need_text app/src/screens/settings.c '"IPTV playlist"' "IPTV: Settings > Live TV row"

need_file app/src/core/epg.c "EPG: the TV guide for the IPTV channels (XMLTV)"
need_file app/src/core/epg.h "EPG header"
need_text app/src/core/epg.c "inflateInit2" "EPG: .gz guides unpacked on the TV"
need_text app/src/core/epg.c "<programme" "EPG: XMLTV programmes read"
need_text app/src/core/iptv.c "x-tvg-url" "EPG: the M3U header's guide links"
need_text app/src/core/iptv.c "xmltv.php" "EPG: the Xtream server's guide"
need_text app/src/core/iptv.c "iptv_epg_id" "EPG: each channel's guide id"
need_text app/src/core/net.c "net_fetch_max" "EPG: guide downloads size-capped"
need_text app/src/core/httpd.c '"epg"' "EPG: optional guide link on the phone page"
need_text app/src/screens/livehub.c 'T("TV Guide")' "EPG: the guide screen in All channels"
need_text app/src/screens/livehub.c "K_BLUE" "EPG: the blue key opens the guide"
need_text app/src/screens/livehub.c 'T("NOW")' "EPG: now and next under the channel"
need_text app/src/core/iptv.c "ALL_SOURCES" "EPG: the giant ALL_SOURCES guide is left out"
need_text app/src/core/iptv.c "select_epg" "EPG: country guide links chosen for the playlist"
need_text app/src/core/epg.c "id_key" "EPG: loose guide id match (Free-TV / epgshare)"
need_text app/src/core/epg.c "epg_next_name" "EPG: a renamed numbered epgshare file (US1 -> US2) is tried once more"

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
