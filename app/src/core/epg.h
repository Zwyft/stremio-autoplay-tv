/* EPG: the TV guide for the iptv-org channels (XMLTV).
   - Where the guide comes from (core/iptv.c decides): the M3U header's own guide links (x-tvg-url / url-tvg); the
     GMKtec box serves two cached US guides: the main one (epg.kanya.io), the guide the iptv-org playlist names,
     and next to it a second one made from iptv-epg.org's US guide (it holds all of its channels that match the
     playlist's US ids; the channels the main guide already lists are simply left aside when it is read after it).
   - Loading (on a thread of its own, started by the main thread from epg_tick): each link is fetched, gunzipped
     when it is a .gz body, and streamed through a small XMLTV reader: only <programme> elements whose channel is
     one of our channels' tvg-id are kept (start, stop, title), sorted by start time. The first link that lists a
     channel gives its programmes; a later link only adds the channels the earlier links do not list (no channel
     shows two guides' programmes; a link that fails or lacks a channel lets the next one fill it). A guide channel
     id is taken as it is; failing that, the "@SD" / "@HD" feed mark after the name is left off on both sides (the
     same channel's feed tag can differ between the guide and the playlist). Nothing looser is paired.
   - The guide lives in memory only: programmes from 6 hours ago to 5 days ahead, up to 300 per channel and
     80000 in all. epg_reset (playlist gone) drops it. */
#ifndef SB_EPG_H
#define SB_EPG_H
#include <stddef.h>

#define EPG_TITLE 80      /* a programme's title kept */
#define EPG_IDMAX 80      /* an XMLTV channel id kept (tvg-id) */
#define EPG_URLMAX 1200   /* a guide link */
#define EPG_MAXURL 6      /* guide links taken from one playlist's header */

typedef struct { long long s, e; char title[EPG_TITLE]; } EpgProg;

/* main thread: stop a load, drop the guide (the playlist is going or gone) */
void epg_reset(void);
/* any thread: hand the main thread a guide to load for the given channel ids (urls are tried in turn;
   no urls or no ids: just drops the old guide) */
void epg_post(char (*urls)[EPG_URLMAX], int nurls, char (*ids)[EPG_IDMAX], int nids);
/* main thread, every frame: starts a posted guide and lets go of the old one */
void epg_tick(void);
int  epg_state(void);                 /* 0 none, 1 loading, 2 ready, 3 no guide found */
unsigned epg_gen(void);               /* bumps whenever the guide or its state changes */
int  epg_channels(void);              /* channels with at least one programme */
int  epg_count(void);                 /* programmes kept */
/* the channel's programmes by start time (NULL when none): kept until the guide is reset */
const EpgProg *epg_list(const char *id, int *n);
/* what is on now and what comes next (cur/nxt may be NULL): 0, 1 or 2 filled; an empty title means none */
int  epg_now(const char *id, long long now, EpgProg *cur, EpgProg *nxt);
#endif
