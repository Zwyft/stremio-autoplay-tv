/* iptv-org: the free, legal channels of https://github.com/iptv-org/iptv, as Live TV's channel source.
   - The GMKtec box (192.168.4.40:8098) serves one cached copy of the playlist on the home network: English
     channels only, dead streams dropped, United States first, refreshed daily. GitHub serves the same copy
     publicly (the "iptv-cache" prerelease, rebuilt daily by .github/workflows/iptv-cache.yml), so Live TV
     works on any network: the app tries the box first (fast at home) and takes the public copy when the box
     cannot be reached or is not there. The app reads the M3U (tvg-id, tvg-logo, group-title, the name after
     the comma, the URL on the next line) and the playlist header's TV guide link (x-tvg-url, each copy's
     own guide).
   - Settings > Live TV has the iptv-org switch and the country switches (store: iptvOrgOn, iptvOrgCc_<cc>;
     United States on by default, kept per device). Only the channels of the countries switched on are listed,
     each country as a group (United States first), through live.c's live catalogs (Home's Live TV row,
     All channels, country tabs, favorites, recent, the preview and zapping).
   - iptv_streams() gives the live player the channel's own address; iptv_epg_id() its guide id. */
#ifndef SB_IPTV_H
#define SB_IPTV_H
#include <stddef.h>
#include "core/live.h"

#define IPTV_PFX "iptv:"   /* channel ids of the iptv-org list (the addons' ids never start with it) */
#define IPTV_BOX_URL "http://192.168.4.40:8098/playlist.m3u"   /* the home box's cached copy (tried first: fast on the home network) */
#define IPTV_SRC_URL "https://github.com/Zwyft/stremio-autoplay-tv/releases/download/iptv-cache/playlist.m3u" /* the public cached copy (any network) */

int  iptv_id(const char *id);                     /* a channel of the iptv-org list */
void iptv_init(void);                             /* once at start (first iptv_tick): old keys cleared, the list fetched */
void iptv_tick(void);                             /* every frame (main thread): a fetched list taken in, Live TV refreshed */
int  iptv_on(void);                               /* the iptv-org source is switched on (default: on) */
void iptv_set_on(int on);                         /* Settings: switch the source on or off (main thread) */
int  iptv_country_count(void);                    /* countries the source offers (US first) */
const char *iptv_country_code(int i);             /* "us", "uk", ... */
const char *iptv_country_name(int i);             /* "United States", ... */
int  iptv_country_on(const char *cc);             /* that country is switched on (US by default) */
void iptv_set_country(const char *cc, int on);    /* Settings: switch a country on or off (main thread) */
unsigned iptv_gen(void);                          /* bumps whenever the listed channels change */
int  iptv_groups(void);                           /* how many country groups are switched on and have channels */
int  iptv_group(int i, char *title, size_t cap, LiveCh **out); /* the group's channels, malloc'd (caller frees): count */
int  iptv_streams(const char *id, Stream *out, int max); /* the channel's stream: 1, or 0 when none */
void iptv_state_text(char *out, size_t cap);      /* one line for Settings: what is loaded and how it went */
int  iptv_epg_id(const char *id, char *out, size_t cap); /* the channel's guide id (tvg-id): 1 = it has one */
#endif
