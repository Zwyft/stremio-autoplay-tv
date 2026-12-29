#include "core/iptv.h"
#include "core/app.h"
#include "core/epg.h"
#include "core/httpd.h"
#include "core/json.h"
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

#define IPTV_MAXG 40        /* channel groups kept */
#define IPTV_MAXCH 1000     /* channels per group (live.c's MAXCH) */
#define IPTV_MAXTOTAL 4000  /* channels in all */
#define IPTV_URL 768        /* a channel's address kept (M3U link), or its stream id (Xtream) */
#define IPTV_EPID 80        /* its guide id (tvg-id, epg_channel_id) */

typedef struct { LiveCh c; char url[IPTV_URL]; char epid[IPTV_EPID]; } ICh;
typedef struct { char title[96]; ICh *ch; int n, cap; } IGroup;
typedef struct { IGroup g[IPTV_MAXG]; int ng, nch; char epg[EPG_MAXURL][EPG_URLMAX]; int nepg; } IData;
typedef struct { unsigned tok; char mode[8], url[1024], user[128], pass[128], epg[EPG_URLMAX]; } FetchCfg;

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
/* the settings: written on the main thread only (init, a save from the phone, clear); the list is built from them */
static char cfgMode[8], cfgUrl[1024], cfgUser[128], cfgPass[128], cfgEpg[EPG_URLMAX];
/* under mu: the list, its generation, the fetch in progress, the last result, and what the phone sent */
static IData *data; static unsigned gen, cfgGen, fetchTok; static int state; /* 0 none, 1 loading, 2 ready, 3 failed */
static char err[96];
static struct { int has; char mode[8], url[1024], user[128], pass[128], epg[EPG_URLMAX]; } pend;

static void free_data(IData *d) { if (!d) return; for (int i = 0; i < d->ng; i++) free(d->g[i].ch); free(d); }
int iptv_id(const char *id) { return id && !strncmp(id, IPTV_PFX, 5); }
int iptv_configured(void) { return cfgMode[0] != 0; }
unsigned iptv_cfg_gen(void) { pthread_mutex_lock(&mu); unsigned g = cfgGen; pthread_mutex_unlock(&mu); return g; }
unsigned iptv_gen(void) { pthread_mutex_lock(&mu); unsigned g = gen; pthread_mutex_unlock(&mu); return g; }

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
static void urlenc(const char *in, char *out, size_t cap) {
  static const char *hex = "0123456789ABCDEF"; size_t o = 0;
  for (const unsigned char *s = (const unsigned char *)in; *s && o + 1 < cap; s++) {
    unsigned char c = *s;
    if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') { out[o++] = (char)c; continue; }
    if (o + 3 >= cap) break; out[o++] = '%'; out[o++] = hex[c >> 4]; out[o++] = hex[c & 15]; }
  out[o] = 0;
}
/* an Xtream server as kept: with its scheme, without a trailing slash ("" when it has no host) */
static void norm_host(char *s, size_t cap) {
  char t[512]; snprintf(t, sizeof t, "%s", s); trim(t);
  size_t n = strlen(t); while (n && t[n - 1] == '/') t[--n] = 0;
  const char *h = !strncasecmp(t, "http://", 7) ? t + 7 : !strncasecmp(t, "https://", 8) ? t + 8 : t;
  if (!*h) { s[0] = 0; return; }
  if (!strncasecmp(t, "http://", 7) || !strncasecmp(t, "https://", 8)) snprintf(s, cap, "%s", t);
  else snprintf(s, cap, "http://%s", t);
}
static void json_id(const cJSON *v, char *out, size_t cap) {
  out[0] = 0;
  if (!v) return;
  if (cJSON_IsString(v) && v->valuestring) { snprintf(out, cap, "%s", v->valuestring); return; }
  if (cJSON_IsNumber(v)) { double x = v->valuedouble; if (x == (double)(long long)x) snprintf(out, cap, "%lld", (long long)x); else snprintf(out, cap, "%.0f", x); return; }
  if (cJSON_IsBool(v)) snprintf(out, cap, "%d", cJSON_IsTrue(v) ? 1 : 0);
}

/* the playlist's own guide links: the M3U header's x-tvg-url (or url-tvg), one or more comma-separated links.
   A header can name a hundred links (Free-TV names 101), so they are first kept as candidates and then chosen
   (select_epg): the country guides of the playlist's own channels, not the giant ALL_SOURCES file. */
#define EPG_CANDMAX 256     /* header links read */
#define EPG_CANDLEN 384     /* a header link kept (longer ones are left out) */
typedef struct { char (*u)[EPG_CANDLEN]; int n, cap; } Cands;
static void cand_push(Cands *c, const char *u, size_t n) {
  if (c->n >= EPG_CANDMAX) return;
  while (n && (*u == ' ' || *u == '\t')) { u++; n--; }
  while (n && (u[n - 1] == ' ' || u[n - 1] == '\t' || u[n - 1] == '\r')) n--;
  if (n == 0 || n >= EPG_CANDLEN) return;
  char t[EPG_CANDLEN]; memcpy(t, u, n); t[n] = 0;
  if (strncasecmp(t, "http://", 7) && strncasecmp(t, "https://", 8)) return;
  for (const char *p = t; *p; p++) if ((unsigned char)*p <= 0x20 || (unsigned char)*p == 0x7f || *p == '"') return;
  for (int i = 0; i < c->n; i++) if (!strcmp(c->u[i], t)) return;
  if (c->n >= c->cap) { int nc = c->cap ? c->cap * 2 : 16; if (nc > EPG_CANDMAX) nc = EPG_CANDMAX;
    char (*v)[EPG_CANDLEN] = realloc(c->u, sizeof *v * (size_t)nc); if (!v) return; c->u = v; c->cap = nc; }
  snprintf(c->u[c->n], EPG_CANDLEN, "%s", t); c->n++;
}
static void header_epg(const char *line, Cands *c) {
  static const char *keys[] = { "x-tvg-url=", "url-tvg=", "tvg-url=" };
  for (int k = 0; k < 3; k++) { size_t kl = strlen(keys[k]);
    for (const char *p = line; (p = strstr(p, keys[k])); p += kl) {
      if (p != line && p[-1] != ' ' && p[-1] != '\t') continue;
      const char *v = p + kl; if (*v != '"' && *v != '\'') continue; char q = *v++; const char *e = strchr(v, q); if (!e) break;
      for (const char *s = v; s < e; ) { const char *cm = memchr(s, ',', (size_t)(e - s)), *ce = cm ? cm : e; cand_push(c, s, (size_t)(ce - s)); if (!cm) break; s = cm + 1; }
      return; } }
}
static void add_epg_url(IData *d, const char *u, size_t n) {
  if (d->nepg >= EPG_MAXURL || n == 0) return;
  if (n >= EPG_URLMAX) return;
  for (int i = 0; i < d->nepg; i++) if (!strncmp(d->epg[i], u, n) && !d->epg[i][n]) return;
  memcpy(d->epg[d->nepg], u, n); d->epg[d->nepg][n] = 0; d->nepg++;
}
/* a link's file name, upper case, without its query: ".../epg_ripper_UK1.xml.gz?x" -> "EPG_RIPPER_UK1.XML.GZ" */
static void url_file(const char *u, char *out, size_t cap) {
  const char *b = strrchr(u, '/'); b = b ? b + 1 : u; size_t o = 0;
  for (; *b && *b != '?' && *b != '#' && o + 1 < cap; b++) out[o++] = (char)toupper((unsigned char)*b);
  out[o] = 0;
}
/* the letters at the front of a guide file's name: "epg_ripper_UK1.xml.gz" -> "UK", "epg_ripper_US_LOCALS2..." -> "US" */
static void file_cc(const char *file, char *out, size_t cap) {
  const char *t = file; if (!strncmp(t, "EPG_RIPPER_", 11)) t += 11; size_t o = 0;
  while (isalpha((unsigned char)*t) && o + 1 < cap) out[o++] = *t++;
  out[o] = 0;
}
/* the 2-3 letters after a channel guide id's last dot: "BBCOne.uk" -> "UK", "Cheddar.us2" -> "US" (a number
   after the letters, as epgshare's US2/CA2 files write it, is left out); "" when it has none */
static void id_cc(const char *id, char *out, size_t cap) {
  out[0] = 0; char t[IPTV_EPID]; size_t n = strcspn(id, "@"); if (n >= sizeof t) return; memcpy(t, id, n); t[n] = 0;
  char *dot = strrchr(t, '.'); if (!dot || dot == t) return; const char *u = dot + 1; size_t nl = 0;
  while (nl < 3 && isalpha((unsigned char)u[nl])) nl++;
  if (nl < 2 || (u[nl] && !(isdigit((unsigned char)u[nl]) && !u[nl + 1])) || nl + 1 > cap) return;
  for (size_t i = 0; i < nl; i++) out[i] = (char)toupper((unsigned char)u[i]); out[nl] = 0;
}
/* Free-TV's header names 101 epgshare links; epgshare's ALL_SOURCES1 is the whole world in one file (200 MB and
   more, far over the guide's size cap) and the country guides are a few MB each. So: take the country guides of
   the playlist's own channels instead - a link whose file name starts with the country letters of the channels'
   guide ids ("epg_ripper_UK1.xml.gz" -> channels ending in ".uk"), the countries with the most channels first,
   up to EPG_MAXURL links. Guides named another way (one link, or names without a country) keep the header order. */
static void select_epg(IData *d, const Cands *c) {
  d->nepg = 0; if (!c || c->n <= 0) return;
  struct { char cc[4]; int n; } cnt[64]; int nc = 0;
  for (int g = 0; g < d->ng; g++) for (int k = 0; k < d->g[g].n; k++) {
    char cc[4]; id_cc(d->g[g].ch[k].epid, cc, sizeof cc); if (!cc[0]) continue;
    int i = 0; while (i < nc && strcmp(cnt[i].cc, cc)) i++;
    if (i == nc) { if (nc >= 64) continue; snprintf(cnt[nc].cc, sizeof cnt[nc].cc, "%s", cc); cnt[nc++].n = 0; }
    cnt[i].n++; }
  int picked[EPG_MAXURL], np = 0; unsigned char used[EPG_CANDMAX]; memset(used, 0, sizeof used);
  for (;;) {
    int best = -1, bs = 0;
    for (int i = 0; i < c->n; i++) { if (used[i]) continue; char f[96], fc[8]; url_file(c->u[i], f, sizeof f);
      if (strstr(f, "ALL_SOURCES")) continue;
      file_cc(f, fc, sizeof fc); int s = 0; for (int k = 0; k < nc; k++) if (!strcmp(cnt[k].cc, fc)) s = cnt[k].n;
      if (s > bs) { bs = s; best = i; } }
    if (best < 0 || np >= EPG_MAXURL) break; used[best] = 1; picked[np++] = best; }
  if (np == 0) { /* no country guide in the header: the links in their own order, still never ALL_SOURCES */
    for (int i = 0; i < c->n && np < EPG_MAXURL; i++) { char f[96]; url_file(c->u[i], f, sizeof f); if (strstr(f, "ALL_SOURCES")) continue; picked[np++] = i; } }
  for (int i = 0; i < np; i++) add_epg_url(d, c->u[picked[i]], strlen(c->u[picked[i]]));
  { char names[200] = ""; for (int i = 0; i < np; i++) { char f[96]; url_file(c->u[picked[i]], f, sizeof f); size_t nl = strlen(names), fl = strlen(f), room = sizeof names - nl - 1;
      if (fl > room) fl = room; if (nl && room > 2) { memcpy(names + nl, ", ", 2); nl += 2; room -= 2; }
      if (fl > room) fl = room; memcpy(names + nl, f, fl); names[nl + fl] = 0; }
    fprintf(stderr, "[iptv] tv guide: %d of %d header link(s): %s\n", np, c->n, names); }
}

/* ---- building the list (on the fetch thread) ---------------------------------------------------- */
static int add_ch(IData *d, const char *group, const char *name, const char *logo, const char *id, const char *url, const char *epid) {
  if (d->nch >= IPTV_MAXTOTAL) return 0;
  int gi = -1; for (int i = 0; i < d->ng; i++) if (!strcmp(d->g[i].title, group)) { gi = i; break; }
  if (gi < 0) { if (d->ng >= IPTV_MAXG) return 0; gi = d->ng++; memset(&d->g[gi], 0, sizeof d->g[gi]); utf8_cp(d->g[gi].title, sizeof d->g[gi].title, group); }
  IGroup *g = &d->g[gi]; if (g->n >= IPTV_MAXCH) return 0;
  if (g->n >= g->cap) { int nc = g->cap ? g->cap * 2 : 64; if (nc > IPTV_MAXCH) nc = IPTV_MAXCH; ICh *v = realloc(g->ch, sizeof(ICh) * (size_t)nc); if (!v) return 0; g->ch = v; g->cap = nc; }
  ICh *c = &g->ch[g->n]; memset(c, 0, sizeof *c);
  snprintf(c->c.id, sizeof c->c.id, IPTV_PFX "%s", id);
  snprintf(c->c.type, sizeof c->c.type, "tv");
  utf8_cp(c->c.name, sizeof c->c.name, name);
  if (logo && logo[0]) utf8_cp(c->c.logo, sizeof c->c.logo, logo);
  snprintf(c->url, sizeof c->url, "%s", url);
  if (epid && epid[0]) utf8_cp(c->epid, sizeof c->epid, epid);
  g->n++; d->nch++; return 1;
}
/* a fetched body as a NUL-ended buffer ("" with msg set when it could not be fetched) */
static char *fetch_body(const char *url, int timeoutMs, int *status, char *msg, size_t mcap) {
  size_t len = 0; *status = 0; unsigned char *b = net_fetch_sync(url, &len, status, timeoutMs);
  if (!b) { if (msg) snprintf(msg, mcap, *status == 0 ? "Could not reach the address" : "The address answered HTTP %d", *status); return NULL; }
  char *s = malloc(len + 1); if (!s) { free(b); if (msg) snprintf(msg, mcap, "Out of memory"); return NULL; }
  memcpy(s, b, len); s[len] = 0; free(b); return s;
}
static int load_m3u(const FetchCfg *fc, IData *d, char *msg, size_t mcap) {
  int status = 0; char *buf = fetch_body(fc->url, 45000, &status, msg, mcap); if (!buf) return 0;
  char *p = buf; if ((unsigned char)p[0] == 0xef && (unsigned char)p[1] == 0xbb && (unsigned char)p[2] == 0xbf) p += 3;
  int custom = fc->epg[0] != 0; if (custom) add_epg_url(d, fc->epg, strlen(fc->epg)); /* the link typed on the phone wins over the header's */
  Cands cand = {0};
  char grp[96] = "", logo[300] = "", name[96] = "", extgrp[96] = "", epid[IPTV_EPID] = ""; int haveInf = 0, lines = 0, sawM3u = 0;
  for (char *ln = p; ln && *ln; ) {
    char *nl = strchr(ln, '\n'); if (nl) *nl = 0; trim(ln); lines++;
    if (!strncmp(ln, "#EXTM3U", 7)) { sawM3u = 1; if (!custom) header_epg(ln, &cand); }
    else if (!strncmp(ln, "#EXTINF", 7)) {
      char tvg[96]; grp[0] = logo[0] = name[0] = extgrp[0] = 0; tvg[0] = 0; epid[0] = 0;
      m3u_attr(ln, "group-title", grp, sizeof grp); m3u_attr(ln, "tvg-logo", logo, sizeof logo); m3u_attr(ln, "tvg-name", tvg, sizeof tvg); m3u_attr(ln, "tvg-id", epid, sizeof epid);
      const char *comma = strrchr(ln, ','); char nm[300] = ""; if (comma) { snprintf(nm, sizeof nm, "%s", comma + 1); trim(nm); }
      snprintf(name, sizeof name, "%s", nm[0] ? nm : tvg); haveInf = 1;
    } else if (ln[0] == '#') {
      if (!strncmp(ln, "#EXTGRP:", 8)) { snprintf(extgrp, sizeof extgrp, "%s", ln + 8); trim(extgrp); }
    } else if (haveInf && ln[0]) {
      if (!strncasecmp(ln, "http://", 7) || !strncasecmp(ln, "https://", 8)) {
        if (strlen(ln) < IPTV_URL && name[0]) {
          const char *g = grp[0] ? grp : extgrp[0] ? extgrp : "Other"; char id[24]; snprintf(id, sizeof id, "%016llx", fnv64(ln));
          char ep[IPTV_EPID] = ""; /* (each channel's own line holds its tvg-id: read it in the #EXTINF branch) */
          (void)ep;
          add_ch(d, g, name, logo, id, ln, epid); }
      }
      haveInf = 0;
    }
    if (!nl) break; ln = nl + 1;
  }
  if (!custom) select_epg(d, &cand); /* (the channels are known now: their country letters pick the guide links) */
  free(cand.u); free(buf);
  if (!d->nch) { snprintf(msg, mcap, sawM3u || lines ? "No channels in the list" : "That address is not an M3U playlist"); return 0; }
  return 1;
}
static int load_xt(const FetchCfg *fc, IData *d, char *msg, size_t mcap) {
  char host[320]; snprintf(host, sizeof host, "%s", fc->url); norm_host(host, sizeof host); if (!host[0]) { snprintf(msg, mcap, "The server address is empty"); return 0; }
  char ue[400], pe[400]; urlenc(fc->user, ue, sizeof ue); urlenc(fc->pass, pe, sizeof pe);
  char base[1200]; snprintf(base, sizeof base, "%s/player_api.php?username=%s&password=%s", host, ue, pe);
  char u[1400], scratch[96]; int status = 0;
  /* 1. the login: user_info.auth is 1 when the account works */
  snprintf(u, sizeof u, "%s", base); char *body = fetch_body(u, 20000, &status, msg, mcap); if (!body) return 0;
  cJSON *j = cJSON_Parse(body); free(body);
  if (!j) { snprintf(msg, mcap, "The server did not answer the Xtream API"); return 0; }
  double auth = js_numstr(js_obj(j, "user_info"), "auth", 0); cJSON_Delete(j);
  if (auth != 1) { snprintf(msg, mcap, "The Xtream login was refused"); return 0; }
  /* the server's own guide: <server>/xmltv.php?username=..&password=.. */
  { int w = snprintf(d->epg[0], EPG_URLMAX, "%s/xmltv.php?username=%s&password=%s", host, ue, pe); if (w > 0 && w < EPG_URLMAX) d->nepg = 1; }
  /* 2. the live categories: their ids and names */
  char (*catId)[40] = calloc(64, sizeof *catId), (*catName)[96] = calloc(64, sizeof *catName); int ncat = 0;
  if (catId && catName) {
    snprintf(u, sizeof u, "%s&action=get_live_categories", base); body = fetch_body(u, 20000, &status, scratch, sizeof scratch);
    if (body) { j = cJSON_Parse(body); free(body);
      if (cJSON_IsArray(j)) { const cJSON *c; cJSON_ArrayForEach(c, j) { if (ncat >= 64) break; json_id(cJSON_GetObjectItemCaseSensitive(c, "category_id"), catId[ncat], sizeof catId[ncat]); const char *nm = js_str(c, "category_name", ""); utf8_cp(catName[ncat], sizeof catName[ncat], nm); if (catId[ncat][0]) ncat++; } }
      cJSON_Delete(j); }
  }
  /* 3. the live streams: each is a channel; <server>/live/<user>/<pass>/<id> plays it */
  snprintf(u, sizeof u, "%s&action=get_live_streams", base); body = fetch_body(u, 30000, &status, msg, mcap);
  if (!body) { free(catId); free(catName); return 0; }
  j = cJSON_Parse(body); free(body);
  if (!cJSON_IsArray(j)) { cJSON_Delete(j); free(catId); free(catName); snprintf(msg, mcap, "The server sent no live channels"); return 0; }
  const cJSON *s; cJSON_ArrayForEach(s, j) {
    const char *nm = js_str(s, "name", ""); if (!nm[0]) continue;
    char sid[40], cid[40], epid[IPTV_EPID] = ""; json_id(cJSON_GetObjectItemCaseSensitive(s, "stream_id"), sid, sizeof sid); if (!sid[0]) continue;
    json_id(cJSON_GetObjectItemCaseSensitive(s, "category_id"), cid, sizeof cid);
    json_id(cJSON_GetObjectItemCaseSensitive(s, "epg_channel_id"), epid, sizeof epid);
    const char *g = "Other"; for (int i = 0; i < ncat; i++) if (!strcmp(catId[i], cid)) { g = catName[i][0] ? catName[i] : "Other"; break; }
    const char *icon = js_str(s, "stream_icon", ""); if (strncasecmp(icon, "http://", 7) && strncasecmp(icon, "https://", 8)) icon = "";
    char key[400]; snprintf(key, sizeof key, "%s|%s", host, sid); char id[24]; snprintf(id, sizeof id, "%016llx", fnv64(key));
    add_ch(d, g, nm, icon, id, sid, epid);
  }
  cJSON_Delete(j); free(catId); free(catName);
  if (!d->nch) { snprintf(msg, mcap, "No live channels on this Xtream login"); return 0; }
  return 1;
}

/* ---- fetching (a thread of its own) ------------------------------------------------------------- */
static void *fetch_main(void *arg) {
  FetchCfg *fc = arg; IData *nd = calloc(1, sizeof *nd); char msg[110] = ""; int ok = 0;
  if (!nd) snprintf(msg, sizeof msg, "Out of memory");
  else if (!strcmp(fc->mode, "m3u")) ok = load_m3u(fc, nd, msg, sizeof msg);
  else ok = load_xt(fc, nd, msg, sizeof msg);
  if (ok && nd->nch <= 0) { ok = 0; snprintf(msg, sizeof msg, "No channels in the list"); }
  /* the channel ids the TV guide is read for: each channel's tvg-id (M3U) or epg_channel_id (Xtream) */
  char (*ids)[EPG_IDMAX] = NULL; int nids = 0;
  if (ok && nd) { ids = malloc(sizeof *ids * (size_t)(nd->nch > 0 ? nd->nch : 1));
    if (ids) for (int g = 0; g < nd->ng; g++) for (int k = 0; k < nd->g[g].n; k++) { const char *e = nd->g[g].ch[k].epid; if (!e[0]) continue;
      int dup = 0; for (int i = 0; i < nids && !dup; i++) if (!strcmp(ids[i], e)) dup = 1;
      if (!dup) { snprintf(ids[nids], EPG_IDMAX, "%s", e); nids++; } } }
  unsigned tok = fc->tok; free(fc);
  pthread_mutex_lock(&mu);
  if (tok != fetchTok) { pthread_mutex_unlock(&mu); free(ids); free_data(nd); return NULL; }
  if (ok) {
    IData *old = data; data = nd; state = 2; err[0] = 0; gen++;
    int nch = nd->nch, ng = nd->ng;
    epg_post(nd->epg, nd->nepg, ids, ids ? nids : 0); /* (the main thread starts it on its next frame) */
    pthread_mutex_unlock(&mu); free(ids); free_data(old);
    fprintf(stderr, "[iptv] loaded %d channels in %d groups\n", nch, ng);
  } else {
    state = 3; snprintf(err, sizeof err, "%s", msg[0] ? msg : "Could not load the playlist"); gen++;
    char e[110]; snprintf(e, sizeof e, "%s", err);
    pthread_mutex_unlock(&mu); free(ids); free_data(nd);
    fprintf(stderr, "[iptv] load failed: %s\n", e);
  }
  return NULL;
}
static void start_fetch(void) {
  if (!cfgMode[0]) return;
  FetchCfg *fc = calloc(1, sizeof *fc); if (!fc) return;
  snprintf(fc->mode, sizeof fc->mode, "%s", cfgMode); snprintf(fc->url, sizeof fc->url, "%s", cfgUrl);
  snprintf(fc->user, sizeof fc->user, "%s", cfgUser); snprintf(fc->pass, sizeof fc->pass, "%s", cfgPass); snprintf(fc->epg, sizeof fc->epg, "%s", cfgEpg);
  pthread_mutex_lock(&mu);
  fc->tok = ++fetchTok;
  IData *old = data; data = NULL; state = 1; err[0] = 0; gen++; /* the old list goes while the new one loads */
  pthread_mutex_unlock(&mu); free_data(old);
  epg_reset(); /* (the old guide goes with it; its own link comes with the new list) */
  pthread_t th; if (pthread_create(&th, NULL, fetch_main, fc)) { pthread_mutex_lock(&mu); if (fc->tok == fetchTok) { state = 3; snprintf(err, sizeof err, "Could not start the load"); gen++; } pthread_mutex_unlock(&mu); free(fc); }
  else pthread_detach(th);
  fprintf(stderr, "[iptv] loading (%s)\n", cfgMode);
}

/* ---- the main thread's side --------------------------------------------------------------------- */
void iptv_init(void) {
  static int done; if (done) return; done = 1;
  httpd_set_iptv_handler(iptv_from_phone);
  snprintf(cfgMode, sizeof cfgMode, "%s", store_get("iptvMode", ""));
  snprintf(cfgUrl, sizeof cfgUrl, "%s", store_get("iptvUrl", ""));
  snprintf(cfgUser, sizeof cfgUser, "%s", store_get("iptvUser", ""));
  snprintf(cfgPass, sizeof cfgPass, "%s", store_get("iptvPass", ""));
  snprintf(cfgEpg, sizeof cfgEpg, "%s", store_get("iptvEpg", ""));
  if (strcmp(cfgMode, "m3u") && strcmp(cfgMode, "xt")) cfgMode[0] = 0;
  if (!cfgMode[0] || !cfgUrl[0]) { cfgMode[0] = cfgUrl[0] = cfgUser[0] = cfgPass[0] = cfgEpg[0] = 0; return; }
  if (!strcmp(cfgMode, "xt")) norm_host(cfgUrl, sizeof cfgUrl);
  fprintf(stderr, "[iptv] saved playlist found (%s)\n", cfgMode);
  start_fetch();
}
void iptv_clear(void) {
  store_set("iptvMode", ""); store_set("iptvUrl", ""); store_set("iptvUser", ""); store_set("iptvPass", ""); store_set("iptvEpg", "");
  cfgMode[0] = cfgUrl[0] = cfgUser[0] = cfgPass[0] = cfgEpg[0] = 0;
  pthread_mutex_lock(&mu); fetchTok++; IData *old = data; data = NULL; state = 0; err[0] = 0; gen++; cfgGen++; pthread_mutex_unlock(&mu);
  free_data(old); epg_reset(); fprintf(stderr, "[iptv] playlist removed\n");
}
void iptv_tick(void) {
  static unsigned seenGen; static int inited;
  if (!inited) { inited = 1; iptv_init(); seenGen = iptv_gen(); } /* (the first frame: after the network layer is up) */
  epg_tick(); /* (main thread: starts a guide a finished playlist handed over, drops the old one) */
  int has = 0; struct { char mode[8], url[1024], user[128], pass[128], epg[EPG_URLMAX]; } p;
  pthread_mutex_lock(&mu); if (pend.has) { snprintf(p.mode, sizeof p.mode, "%s", pend.mode); snprintf(p.url, sizeof p.url, "%s", pend.url); snprintf(p.user, sizeof p.user, "%s", pend.user); snprintf(p.pass, sizeof p.pass, "%s", pend.pass); snprintf(p.epg, sizeof p.epg, "%s", pend.epg); pend.has = 0; has = 1; } pthread_mutex_unlock(&mu);
  if (has) {
    snprintf(cfgMode, sizeof cfgMode, "%s", p.mode); snprintf(cfgUrl, sizeof cfgUrl, "%s", p.url); snprintf(cfgUser, sizeof cfgUser, "%s", p.user); snprintf(cfgPass, sizeof cfgPass, "%s", p.pass); snprintf(cfgEpg, sizeof cfgEpg, "%s", p.epg);
    if (!strcmp(cfgMode, "xt")) norm_host(cfgUrl, sizeof cfgUrl);
    store_set("iptvMode", cfgMode); store_set("iptvUrl", cfgUrl); store_set("iptvUser", cfgUser); store_set("iptvPass", cfgPass); store_set("iptvEpg", cfgEpg);
    cfgGen++; start_fetch();
  }
  unsigned g = iptv_gen();
  if (g != seenGen) {
    seenGen = g; live_refresh(1); board_invalidate();
    if (board_home_ready() && SCR == SCR_HOME && !player_open() && !app_overlay) board_rebuild();
  }
}
int iptv_groups(void) { pthread_mutex_lock(&mu); int n = data ? data->ng : 0; pthread_mutex_unlock(&mu); return n; }
int iptv_group(int i, char *title, size_t cap, LiveCh **out) {
  if (out) *out = NULL; if (title && cap) title[0] = 0;
  pthread_mutex_lock(&mu); if (!data || i < 0 || i >= data->ng) { pthread_mutex_unlock(&mu); return 0; }
  IGroup *g = &data->g[i]; int n = g->n;
  if (title && cap) snprintf(title, cap, "%s", g->title);
  LiveCh *v = n > 0 ? malloc(sizeof(LiveCh) * (size_t)n) : NULL;
  if (!v) { pthread_mutex_unlock(&mu); return 0; }
  for (int k = 0; k < n; k++) v[k] = g->ch[k].c;
  pthread_mutex_unlock(&mu);
  if (out) *out = v; else free(v);
  return n;
}
int iptv_streams(const char *id, Stream *out, int max) {
  if (!id || !out || max < 1) return 0;
  char url[IPTV_URL] = "", name[96] = "", mode[8] = "", host[320] = "", user[128] = "", pass[128] = "";
  pthread_mutex_lock(&mu);
  const ICh *ch = NULL;
  if (data) for (int g = 0; g < data->ng && !ch; g++) for (int k = 0; k < data->g[g].n; k++) if (!strcmp(data->g[g].ch[k].c.id, id)) { ch = &data->g[g].ch[k]; break; }
  if (ch) { snprintf(url, sizeof url, "%s", ch->url); snprintf(name, sizeof name, "%s", ch->c.name); snprintf(mode, sizeof mode, "%s", cfgMode); snprintf(host, sizeof host, "%s", cfgUrl); snprintf(user, sizeof user, "%s", cfgUser); snprintf(pass, sizeof pass, "%s", cfgPass); }
  pthread_mutex_unlock(&mu);
  if (!ch) return 0;
  int n = 0;
  if (!strcmp(mode, "xt") && host[0] && user[0] && pass[0] && url[0]) {
    char base[1100]; snprintf(base, sizeof base, "%s/live/%s/%s/%s", host, user, pass, url);
    memset(&out[n], 0, sizeof out[n]); snprintf(out[n].addon, sizeof out[n].addon, "IPTV"); snprintf(out[n].name, sizeof out[n].name, "Xtream"); snprintf(out[n].title, sizeof out[n].title, "%s", name); snprintf(out[n].url, sizeof out[n].url, "%s.ts", base); n++;
    if (max >= 2) { memset(&out[n], 0, sizeof out[n]); snprintf(out[n].addon, sizeof out[n].addon, "IPTV"); snprintf(out[n].name, sizeof out[n].name, "Xtream"); snprintf(out[n].title, sizeof out[n].title, "%s", name); snprintf(out[n].url, sizeof out[n].url, "%s.m3u8", base); n++; }
  } else if (url[0]) {
    memset(&out[0], 0, sizeof out[0]); snprintf(out[0].addon, sizeof out[0].addon, "IPTV"); snprintf(out[0].name, sizeof out[0].name, "IPTV playlist"); snprintf(out[0].title, sizeof out[0].title, "%s", name); snprintf(out[0].url, sizeof out[0].url, "%s", url); n = 1;
  }
  return n;
}
int iptv_epg_id(const char *id, char *out, size_t cap) {
  if (out && cap) out[0] = 0; if (!id || !out || !cap) return 0;
  pthread_mutex_lock(&mu); int ok = 0;
  if (data) for (int g = 0; g < data->ng && !ok; g++) for (int k = 0; k < data->g[g].n; k++) if (!strcmp(data->g[g].ch[k].c.id, id)) { if (data->g[g].ch[k].epid[0]) { snprintf(out, cap, "%s", data->g[g].ch[k].epid); ok = 1; } break; }
  pthread_mutex_unlock(&mu); return ok;
}
void iptv_state_text(char *out, size_t cap) {
  if (!out || !cap) return; out[0] = 0; if (!cfgMode[0]) return;
  pthread_mutex_lock(&mu); int st = state, nch = data ? data->nch : 0; char e[110]; snprintf(e, sizeof e, "%s", err); pthread_mutex_unlock(&mu);
  const char *kind = !strcmp(cfgMode, "xt") ? "Xtream login" : "M3U playlist";
  if (st == 1) snprintf(out, cap, "%s · loading channels…", kind);
  else if (st == 3) snprintf(out, cap, "%s%s%s", kind, e[0] ? " · " : "", e);
  else if (st == 2) { int es = epg_state();
    if (es == 1) snprintf(out, cap, "%s · %d channels · TV guide loading…", kind, nch);
    else if (epg_channels() > 0) snprintf(out, cap, "%s · %d channels · TV guide: %d channels", kind, nch, epg_channels());
    else snprintf(out, cap, "%s · %d channels · no TV guide", kind, nch); }
  else snprintf(out, cap, "%s", kind);
}
/* the phone page's Save (server thread): checked, kept for the main thread's next frame */
int iptv_from_phone(const char *kind, const char *url, const char *user, const char *pass, const char *epg) {
  if (!kind || !url) return 0;
  char m[8]; if (!strcmp(kind, "m3u")) snprintf(m, sizeof m, "m3u"); else if (!strcmp(kind, "xt")) snprintf(m, sizeof m, "xt"); else return 0;
  char u[1024]; snprintf(u, sizeof u, "%s", url); trim(u);
  char us[128] = "", pw[128] = "", eg[EPG_URLMAX] = "";
  if (!strcmp(m, "m3u")) {
    if (strncasecmp(u, "http://", 7) && strncasecmp(u, "https://", 8)) return 0;
    if (!u[7] || strlen(u) > 950) return 0;
    for (const char *c = u; *c; c++) if ((unsigned char)*c <= 0x20 || (unsigned char)*c == 0x7f) return 0;
    if (epg) { snprintf(eg, sizeof eg, "%s", epg); trim(eg); /* (optional: a TV guide link of the viewer's own) */
      if (eg[0]) { if ((strncasecmp(eg, "http://", 7) && strncasecmp(eg, "https://", 8)) || strlen(eg) > 950) return 0;
        for (const char *c = eg; *c; c++) if ((unsigned char)*c <= 0x20 || (unsigned char)*c == 0x7f) return 0; } }
  } else {
    char t[320]; snprintf(t, sizeof t, "%s", u); norm_host(t, sizeof t); if (!t[0]) return 0; snprintf(u, sizeof u, "%s", t);
    const char *h = strstr(u, "://") + 3; if (!*h || strlen(h) > 280) return 0;
    for (const char *c = h; *c; c++) if (!(isalnum((unsigned char)*c) || strchr(".-:_[]%", *c))) return 0;
    if (user) snprintf(us, sizeof us, "%s", user); if (pass) snprintf(pw, sizeof pw, "%s", pass);
    trim(us); trim(pw); if (!us[0] || !pw[0]) return 0;
    for (const char *c = us; *c; c++) if ((unsigned char)*c <= 0x20 || (unsigned char)*c == 0x7f) return 0;
    for (const char *c = pw; *c; c++) if ((unsigned char)*c <= 0x20 || (unsigned char)*c == 0x7f) return 0;
  }
  pthread_mutex_lock(&mu); snprintf(pend.mode, sizeof pend.mode, "%s", m); snprintf(pend.url, sizeof pend.url, "%s", u); snprintf(pend.user, sizeof pend.user, "%s", us); snprintf(pend.pass, sizeof pend.pass, "%s", pw); snprintf(pend.epg, sizeof pend.epg, "%s", eg); pend.has = 1; pthread_mutex_unlock(&mu);
  return 1;
}
