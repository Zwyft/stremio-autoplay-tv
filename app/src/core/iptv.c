#include "core/iptv.h"
#include "core/app.h"
#include "core/epg.h"
#include "core/net.h"
#include "core/store.h"
#include "screens/board.h"
#include "screens/player.h"
#include <ctype.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>

#define IPTV_MAXCH 6000     /* channels kept from the box's playlist */
#define IPTV_MAXG 16        /* country groups listed at once */
#define IPTV_URL 768        /* a channel's address kept */
#define IPTV_EPID 80        /* its guide id (tvg-id) */
#define IPTV_FETCH_MS 20000 /* the public copy answers in ms */
#define IPTV_BOX_MS 3500    /* the home box answers at once when it is on this network */

/* the countries the box carries, in the order needed: the United States first, then the rest */
static const struct { const char *cc, *name; } CC[] = {
  { "us", "United States" }, { "uk", "United Kingdom" }, { "ca", "Canada" }, { "au", "Australia" },
  { "ie", "Ireland" }, { "nz", "New Zealand" }, { "za", "South Africa" }, { "sg", "Singapore" },
};
#define NCC ((int)(sizeof CC / sizeof CC[0]))

typedef struct { LiveCh c; char url[IPTV_URL]; char epid[IPTV_EPID]; char cc[4]; } ICh;
typedef struct { ICh *ch; int n; char epg[EPG_MAXURL][EPG_URLMAX]; int nepg; } IData;

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static IData *raw;              /* the box's list as fetched (main thread only) */
static double rawAt;            /* when it came in */
static IData *incoming;         /* fetched, not taken in yet (under mu) */
static unsigned fetchTok, resGen; static int fetchState; /* 0 idle, 1 loading, 2 ready, 3 failed (under mu) */
static double lastTry;          /* when the last fetch started (main thread) */
static char err[96];            /* the last failure's words (under mu) */
static unsigned gen;            /* bumps whenever the listed channels change (main thread) */

/* the country groups switched on, built from raw (main thread only) */
typedef struct { char title[96]; LiveCh *ch; int n; } FGroup;
static FGroup fg[IPTV_MAXG]; static int nfg, nvis;

static void free_data(IData *d) { if (!d) return; free(d->ch); free(d); }
int iptv_id(const char *id) { return id && !strncmp(id, IPTV_PFX, 5); }
int iptv_on(void) { return strcmp(store_get("iptvOrgOn", "true"), "false") != 0; }
unsigned iptv_gen(void) { return gen; }

static void cc_key(const char *cc, char *out, size_t cap) { snprintf(out, cap, "iptvOrgCc_%s", cc ? cc : ""); }
static int cc_index(const char *cc) { for (int i = 0; cc && i < NCC; i++) if (!strcasecmp(CC[i].cc, cc)) return i; return -1; }
int iptv_country_count(void) { return NCC; }
const char *iptv_country_code(int i) { return i >= 0 && i < NCC ? CC[i].cc : ""; }
const char *iptv_country_name(int i) { return i >= 0 && i < NCC ? CC[i].name : ""; }
int iptv_country_on(const char *cc) {
  int i = cc_index(cc); if (i < 0) return 0; char k[32]; cc_key(CC[i].cc, k, sizeof k);
  return strcmp(store_get(k, i == 0 ? "true" : "false"), "false") != 0;
}

/* ---- helpers ------------------------------------------------------------------------------------- */
static unsigned long long fnv64(const char *s) { unsigned long long h = 1469598103934665603ULL; for (; *s; s++) { h ^= (unsigned char)*s; h *= 1099511628211ULL; } return h; }
/* a UTF-8 copy that never cuts a character in two and drops control characters */
static void utf8_cp(char *out, size_t cap, const char *in) {
  size_t o = 0; if (!cap) return; const unsigned char *s = (const unsigned char *)(in ? in : "");
  while (*s && o + 1 < cap) {
    unsigned c = *s; int n = c < 0x80 ? 1 : (c & 0xe0) == 0xc0 ? 2 : (c & 0xf0) == 0xe0 ? 3 : (c & 0xf8) == 0xf0 ? 4 : 0;
    if (!n) { s++; continue; }
    int ok = 1; for (int i = 1; i < n; i++) if ((s[i] & 0xc0) != 0x80) { ok = 0; break; }
    if (!ok) { s++; continue; }
    if (o + (size_t)n >= cap) break;
    if (n == 1 && (c < 0x20 || c == 0x7f)) { out[o++] = ' '; s++; continue; }
    memcpy(out + o, s, (size_t)n); o += (size_t)n; s += (size_t)n;
  }
  while (o && out[o - 1] == ' ') o--;
  out[o] = 0;
}
/* "name=\"value\"" in an #EXTINF line (the attribute's own name, not the tail of another one) */
static void m3u_attr(const char *line, const char *key, char *out, size_t cap) {
  char pat[32]; snprintf(pat, sizeof pat, "%s=\"", key); size_t pl = strlen(pat); out[0] = 0;
  for (const char *p = line; (p = strstr(p, pat)); p += pl) {
    if (p != line && p[-1] != ' ' && p[-1] != ',' && p[-1] != '"') continue;
    const char *v = p + pl, *e = strchr(v, '"'); if (!e) e = v + strlen(v);
    size_t n = (size_t)(e - v); if (n >= cap) n = cap - 1; memcpy(out, v, n); out[n] = 0; return; }
  out[0] = 0;
}
static void trim(char *s) {
  char *p = s; while (*p == ' ' || *p == '\t') p++; if (p != s) memmove(s, p, strlen(p) + 1);
  size_t n = strlen(s); while (n && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\r' || s[n - 1] == '\n')) s[--n] = 0;
}
/* the country part of a guide id: "00sReplay.us@SD" -> "us", "4seven.uk@SD" -> "uk"; "" when it has none */
static void epid_cc(const char *id, char *out, size_t cap) {
  out[0] = 0; char t[IPTV_EPID]; size_t n = strcspn(id, "@"); if (n >= sizeof t) n = sizeof t - 1; memcpy(t, id, n); t[n] = 0;
  char *dot = strrchr(t, '.'); if (!dot || dot == t) return; const char *u = dot + 1; size_t nl = 0;
  while (nl < 3 && isalpha((unsigned char)u[nl])) nl++;
  if (nl < 2 || (u[nl] && !(isdigit((unsigned char)u[nl]) && !u[nl + 1])) || nl + 1 > cap) return;
  for (size_t i = 0; i < nl; i++) out[i] = (char)tolower((unsigned char)u[i]); out[nl] = 0;
}
/* the playlist header's own guide links: x-tvg-url (or url-tvg / tvg-url), comma-separated, in their order */
static void add_epg_url(IData *d, const char *u, size_t n) {
  while (n && (*u == ' ' || *u == '\t')) { u++; n--; }
  while (n && (u[n - 1] == ' ' || u[n - 1] == '\t' || u[n - 1] == '\r')) n--;
  if (!n || n >= EPG_URLMAX || d->nepg >= EPG_MAXURL) return;
  if (strncasecmp(u, "http://", 7) && strncasecmp(u, "https://", 8)) return;
  for (const char *p = u; p < u + n; p++) if ((unsigned char)*p <= 0x20 || (unsigned char)*p == 0x7f || *p == '"') return;
  for (int i = 0; i < d->nepg; i++) if (!strncmp(d->epg[i], u, n) && !d->epg[i][n]) return;
  memcpy(d->epg[d->nepg], u, n); d->epg[d->nepg][n] = 0; d->nepg++;
}
static void header_epg(const char *line, IData *d) {
  static const char *const keys[] = { "x-tvg-url=", "url-tvg=", "tvg-url=" };
  for (int k = 0; k < 3; k++) { size_t kl = strlen(keys[k]);
    for (const char *p = line; (p = strstr(p, keys[k])); p += kl) {
      if (p != line && p[-1] != ' ' && p[-1] != '\t') continue;
      const char *v = p + kl; char q = 0; if (*v == '"' || *v == '\'') q = *v++;
      const char *e = q ? strchr(v, q) : v + strlen(v); if (!e) return;
      for (const char *s = v; s < e; ) { const char *cm = memchr(s, ',', (size_t)(e - s)), *ce = cm ? cm : e; add_epg_url(d, s, (size_t)(ce - s)); if (!cm) break; s = cm + 1; }
      return; } }
}

/* ---- parsing the box's playlist (on the fetch thread) -------------------------------------------- */
static IData *parse_m3u(const unsigned char *buf, size_t len) {
  char *txt = malloc(len + 1); if (!txt) return NULL; memcpy(txt, buf, len); txt[len] = 0;
  char *p = txt; if ((unsigned char)p[0] == 0xef && (unsigned char)p[1] == 0xbb && (unsigned char)p[2] == 0xbf) p += 3;
  IData *d = calloc(1, sizeof *d); if (!d) { free(txt); return NULL; }
  char grp[96] = "", logo[300] = "", name[96] = "", tvg[96] = "", epid[IPTV_EPID] = "";
  int haveInf = 0, cap = 0;
  for (char *ln = p; ln && *ln; ) {
    char *nl = strchr(ln, '\n'); if (nl) *nl = 0; trim(ln);
    if (!ln[0]) { ln = nl ? nl + 1 : NULL; continue; }
    if (!strncmp(ln, "#EXTM3U", 7)) header_epg(ln, d);
    else if (!strncmp(ln, "#EXTINF", 7)) {
      grp[0] = logo[0] = name[0] = tvg[0] = epid[0] = 0;
      m3u_attr(ln, "group-title", grp, sizeof grp); m3u_attr(ln, "tvg-logo", logo, sizeof logo); m3u_attr(ln, "tvg-name", tvg, sizeof tvg); m3u_attr(ln, "tvg-id", epid, sizeof epid);
      const char *comma = strrchr(ln, ','); char nm[300] = ""; if (comma) { snprintf(nm, sizeof nm, "%s", comma + 1); trim(nm); }
      snprintf(name, sizeof name, "%s", nm[0] ? nm : tvg); haveInf = 1;
    } else if (ln[0] == '#') { /* (other comments: skipped) */ }
    else if (haveInf && (!strncasecmp(ln, "http://", 7) || !strncasecmp(ln, "https://", 8))) {
      char cc[4]; epid_cc(epid, cc, sizeof cc);
      if (name[0] && cc[0] && cc_index(cc) >= 0 && strlen(ln) < IPTV_URL && d->n < IPTV_MAXCH) {
        if (d->n >= cap) { int nc = cap ? cap * 2 : 256; if (nc > IPTV_MAXCH) nc = IPTV_MAXCH; ICh *v = realloc(d->ch, sizeof(ICh) * (size_t)nc); if (!v) break; d->ch = v; cap = nc; }
        ICh *c = &d->ch[d->n]; memset(c, 0, sizeof *c);
        char id[24]; snprintf(id, sizeof id, "%016llx", fnv64(ln)); snprintf(c->c.id, sizeof c->c.id, IPTV_PFX "%s", id);
        snprintf(c->c.type, sizeof c->c.type, "tv"); utf8_cp(c->c.name, sizeof c->c.name, name);
        if (logo[0]) utf8_cp(c->c.logo, sizeof c->c.logo, logo);
        snprintf(c->url, sizeof c->url, "%s", ln); utf8_cp(c->epid, sizeof c->epid, epid); snprintf(c->cc, sizeof c->cc, "%s", cc);
        d->n++;
      }
      haveInf = 0;
    }
    ln = nl ? nl + 1 : NULL;
  }
  free(txt);
  if (!d->n) fprintf(stderr, "[iptv] the playlist had no channels (%d bytes)\n", (int)len);
  return d;
}

/* ---- the country groups (main thread) ------------------------------------------------------------ */
static void rebuild_groups(void) {
  for (int i = 0; i < nfg; i++) free(fg[i].ch);
  nfg = 0; nvis = 0;
  if (!iptv_on() || !raw || !raw->n) return;
  for (int ci = 0; ci < NCC && nfg < IPTV_MAXG; ci++) {
    if (!iptv_country_on(CC[ci].cc)) continue;
    int n = 0; for (int k = 0; k < raw->n; k++) if (!strcmp(raw->ch[k].cc, CC[ci].cc)) n++;
    if (n <= 0) continue;
    FGroup *g = &fg[nfg]; memset(g, 0, sizeof *g); g->ch = malloc(sizeof(LiveCh) * (size_t)n); if (!g->ch) continue;
    snprintf(g->title, sizeof g->title, "%s", CC[ci].name);
    for (int k = 0; k < raw->n; k++) if (!strcmp(raw->ch[k].cc, CC[ci].cc) && g->n < n) g->ch[g->n++] = raw->ch[k].c;
    nvis += g->n; nfg++;
  }
}
/* the guide: all of the list's channel ids, so switching a country on or off needs no new download */
static void post_epg(void) {
  if (!raw) return;
  int n = 0; for (int k = 0; k < raw->n; k++) if (raw->ch[k].epid[0]) n++;
  char (*ids)[EPG_IDMAX] = n > 0 ? calloc((size_t)n, sizeof *ids) : NULL; int m = 0;
  if (ids) for (int k = 0; k < raw->n && m < n; k++) {
    if (!raw->ch[k].epid[0]) continue;
    int dup = 0; for (int j = 0; j < m && !dup; j++) dup = !strcmp(ids[j], raw->ch[k].epid);
    if (!dup) snprintf(ids[m++], EPG_IDMAX, "%s", raw->ch[k].epid);
  }
  fprintf(stderr, "[iptv] tv guide: %d header link(s), %d channel id(s)\n", raw->nepg, m);
  epg_post(raw->epg, raw->nepg, ids, ids ? m : 0);
  free(ids);
}

/* ---- fetching the list: the home box first, then the public copy (a thread of its own) ------------- */
static IData *fetch_one(const char *url, int timeoutMs, int *statusOut) {
  size_t len = 0; int status = 0;
  unsigned char *body = net_fetch_sync(url, &len, &status, timeoutMs);
  IData *d = body && len ? parse_m3u(body, len) : NULL;
  free(body);
  if (d && !d->n) { free_data(d); d = NULL; } /* (a page, not a list: nothing kept, the next address gets a turn) */
  *statusOut = status;
  return d;
}
static void *fetch_main(void *arg) {
  unsigned tok = (unsigned)(uintptr_t)arg;
  int st = 0;
  IData *d = fetch_one(IPTV_BOX_URL, IPTV_BOX_MS, &st);
  const char *from = IPTV_BOX_URL;
  if (!d) { st = 0; d = fetch_one(IPTV_SRC_URL, IPTV_FETCH_MS, &st); from = IPTV_SRC_URL; } /* (away from home, or the box is off: the public copy) */
  char msg[96] = "";
  if (!d) { if (st) snprintf(msg, sizeof msg, "The channel list server answered HTTP %d", st); else snprintf(msg, sizeof msg, "Could not load the channel list"); }
  pthread_mutex_lock(&mu);
  if (tok == fetchTok) {
    if (d) { IData *old = incoming; incoming = d; fetchState = 2; err[0] = 0; if (old) free_data(old); }
    else { fetchState = 3; snprintf(err, sizeof err, "%s", msg); }
    resGen++;
  } else if (d) free_data(d);
  pthread_mutex_unlock(&mu);
  if (d) fprintf(stderr, "[iptv] playlist loaded from %s: %d channels\n", from, d->n);
  else fprintf(stderr, "[iptv] playlist failed: %s\n", msg);
  return NULL;
}
static void start_fetch(void) {
  lastTry = time(NULL);
  pthread_mutex_lock(&mu); if (fetchState == 1) { pthread_mutex_unlock(&mu); return; } fetchState = 1; unsigned tok = ++fetchTok; err[0] = 0; pthread_mutex_unlock(&mu);
  pthread_t th; if (pthread_create(&th, NULL, fetch_main, (void *)(uintptr_t)tok)) { pthread_mutex_lock(&mu); if (fetchTok == tok) fetchState = 3; pthread_mutex_unlock(&mu); return; }
  pthread_detach(th);
  fprintf(stderr, "[iptv] fetching %s (box first: %s)\n", IPTV_SRC_URL, IPTV_BOX_URL);
}

/* ---- settings changes (main thread) -------------------------------------------------------------- */
static void changed(void) { rebuild_groups(); gen++; }
void iptv_set_on(int on) { store_set("iptvOrgOn", on ? "true" : "false"); changed(); if (on && !raw) start_fetch(); }
void iptv_set_country(const char *cc, int on) {
  int i = cc_index(cc); if (i < 0) return; char k[32]; cc_key(CC[i].cc, k, sizeof k); store_set(k, on ? "true" : "false"); changed();
}

/* ---- main thread --------------------------------------------------------------------------------- */
void iptv_init(void) {
  /* the old playlist settings are gone (a playlist link, a login, a guide link): out of the store */
  static const char *const legacy[] = { "iptvMode", "iptvUrl", "iptvUser", "iptvPass", "iptvEpg" };
  for (int i = 0; i < 5; i++) if (store_get(legacy[i], "")[0]) store_set(legacy[i], "");
  char ccs[64] = ""; for (int i = 0; i < NCC; i++) if (iptv_country_on(CC[i].cc)) { if (ccs[0]) snprintf(ccs + strlen(ccs), sizeof ccs - strlen(ccs), ","); snprintf(ccs + strlen(ccs), sizeof ccs - strlen(ccs), "%s", CC[i].cc); }
  fprintf(stderr, "[iptv] iptv-org %s (countries: %s)\n", iptv_on() ? "on" : "off", ccs[0] ? ccs : "none");
  if (iptv_on()) start_fetch();
}
void iptv_tick(void) {
  static int inited; static unsigned seenGen;
  if (!inited) { inited = 1; iptv_init(); seenGen = gen; }
  epg_tick(); /* (main thread: starts a guide a finished playlist handed over, drops the old one) */
  IData *in = NULL; int st;
  pthread_mutex_lock(&mu); if (incoming) { in = incoming; incoming = NULL; } st = fetchState; pthread_mutex_unlock(&mu);
  if (in) {
    free_data(raw); raw = in; rawAt = time(NULL);
    rebuild_groups(); post_epg(); gen++;
    fprintf(stderr, "[iptv] list in use: %d channels, %d shown in %d group(s)\n", raw->n, nvis, nfg);
  }
  double now = time(NULL);
  if (iptv_on() && st != 1) {
    if (!raw && now - lastTry > 20) start_fetch(); /* (no list yet: tried again every 20 s) */
    else if (raw && now - rawAt > 12 * 3600 && now - lastTry > 3600) start_fetch(); /* (the list refreshes daily: a new copy comes in quietly) */
  }
  if (gen != seenGen) {
    seenGen = gen; live_refresh(1); board_invalidate();
    if (board_home_ready() && SCR == SCR_HOME && !player_open() && !app_overlay) board_rebuild();
  }
}
int iptv_groups(void) { return nfg; }
int iptv_group(int i, char *title, size_t cap, LiveCh **out) {
  if (out) *out = NULL; if (title && cap) title[0] = 0;
  if (i < 0 || i >= nfg) return 0;
  FGroup *g = &fg[i]; int n = g->n;
  if (title && cap) snprintf(title, cap, "%s", g->title);
  LiveCh *v = n > 0 ? malloc(sizeof(LiveCh) * (size_t)n) : NULL; if (!v) return 0;
  memcpy(v, g->ch, sizeof(LiveCh) * (size_t)n);
  if (out) *out = v; else free(v);
  return n;
}
int iptv_streams(const char *id, Stream *out, int max) {
  if (!id || !out || max < 1 || !iptv_id(id) || !raw) return 0;
  for (int k = 0; k < raw->n; k++) if (!strcmp(raw->ch[k].c.id, id)) {
    memset(&out[0], 0, sizeof out[0]); snprintf(out[0].addon, sizeof out[0].addon, "IPTV"); snprintf(out[0].name, sizeof out[0].name, "iptv-org");
    snprintf(out[0].title, sizeof out[0].title, "%s", raw->ch[k].c.name); snprintf(out[0].url, sizeof out[0].url, "%s", raw->ch[k].url);
    return 1;
  }
  return 0;
}
int iptv_epg_id(const char *id, char *out, size_t cap) {
  if (out && cap) out[0] = 0; if (!id || !out || !cap || !iptv_id(id) || !raw) return 0;
  for (int k = 0; k < raw->n; k++) if (!strcmp(raw->ch[k].c.id, id)) { if (raw->ch[k].epid[0]) { snprintf(out, cap, "%s", raw->ch[k].epid); return 1; } return 0; }
  return 0;
}
void iptv_state_text(char *out, size_t cap) {
  if (!out || !cap) return; out[0] = 0;
  if (!iptv_on()) { snprintf(out, cap, "Off"); return; }
  pthread_mutex_lock(&mu); int st = fetchState; char e[110]; snprintf(e, sizeof e, "%s", err); pthread_mutex_unlock(&mu);
  if (!raw) {
    if (st == 3) snprintf(out, cap, "%s. Trying again…", e[0] ? e : "Could not load the channel list");
    else if (st == 1) snprintf(out, cap, "Loading channels…");
    else snprintf(out, cap, "Waiting for the channel list…");
    return;
  }
  int es = epg_state();
  if (es == 1) snprintf(out, cap, "%d channels · TV guide loading…", nvis);
  else if (epg_channels() > 0) snprintf(out, cap, "%d channels · TV guide: %d channels", nvis, epg_channels());
  else if (es == 3) snprintf(out, cap, "%d channels · no TV guide", nvis);
  else snprintf(out, cap, "%d channels", nvis);
}
