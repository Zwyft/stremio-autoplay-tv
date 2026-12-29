/* IPTV: the viewer's own M3U playlist or Xtream Codes login, as extra Live TV channels.
   - Settings > Live TV shows a code for the phone: the page (core/httpd.c, /iptv) takes an M3U link or an
     Xtream server, username and password; it stays on this TV (store: iptvMode, iptvUrl, iptvUser, iptvPass).
   - The list is fetched and parsed on a thread of its own: M3U (group-title, tvg-logo, the name after the comma,
     the URL on the next line) or Xtream (player_api.php: login, get_live_categories, get_live_streams; the
     channel plays from <server>/live/<user>/<pass>/<id>.ts, with .m3u8 as its second address).
   - Each channel keeps its guide id (M3U tvg-id, Xtream epg_channel_id). After the list loads, the TV guide
     (core/epg.c) is fetched from the playlist's own XMLTV link (the M3U header's x-tvg-url / url-tvg, or the
     link typed on the phone page) or, for Xtream, from <server>/xmltv.php.
   - live.c lists the channels as live catalogs (Home's Live TV row, All channels, groups, favorites, recent,
     the preview and zapping); iptv_streams() gives the live player the channel's own address. */
#ifndef SB_IPTV_H
#define SB_IPTV_H
#include <stddef.h>
#include "core/live.h"

#define IPTV_PFX "iptv:"   /* channel ids of the playlist (the addons' ids never start with it) */

int  iptv_id(const char *id);                     /* a channel of the playlist */
void iptv_init(void);                             /* once at start (main thread, first iptv_tick): load the saved settings, register the phone page */
void iptv_tick(void);                             /* every frame (main thread): settings saved from the phone, list changed, Live TV refreshed */
int  iptv_configured(void);                       /* a playlist (or Xtream login) is saved (main thread) */
unsigned iptv_cfg_gen(void);                      /* bumps when the saved settings change (the phone card's tick) */
unsigned iptv_gen(void);                          /* bumps whenever the channel list changes */
int  iptv_groups(void);                           /* how many channel groups the list has */
int  iptv_group(int i, char *title, size_t cap, LiveCh **out); /* the group's channels, malloc'd (caller frees): count */
int  iptv_streams(const char *id, Stream *out, int max); /* the channel's stream(s): 1 (M3U) or 2 (.ts, .m3u8: Xtream); 0 when none */
void iptv_clear(void);                            /* remove the playlist (main thread) */
void iptv_state_text(char *out, size_t cap);      /* one line for Settings: what is set and how it went */
int  iptv_epg_id(const char *id, char *out, size_t cap); /* the channel's guide id (tvg-id / epg_channel_id): 1 = it has one */
int  iptv_from_phone(const char *kind, const char *url, const char *user, const char *pass, const char *epg); /* the phone page's Save (server thread): 1 = taken */
#endif
