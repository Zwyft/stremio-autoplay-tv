#include "core/epg.h"
#include "core/net.h"
#include <ctype.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <zlib.h>

#define EPG_CHCAP 300               /* programmes kept per channel */
#define EPG_TOTAL 80000             /* programmes kept in all */
#define EPG_PAST (6 * 3600LL)       /* kept from a little in the past (the guide shows what just ended) */
#define EPG_FUTURE (5 * 86400LL)    /* and some days ahead */
#define EPG_ELEM 262144             /* the largest <programme> element read */
#define EPG_MAXPLAIN (400ULL * 1024 * 1024) /* the most text read from one guide */
#define EPG_MAXBODY (24ULL * 1024 * 1024)   /* a guide link bigger than this is not taken (some are hundreds of MB) */
#define EPG_MAXALL (48ULL * 1024 * 1024)    /* every link of one playlist together */

typedef struct { char id[EPG_IDMAX]; EpgProg *p; int n, cap; } EChan;
typedef struct { EChan *ch; int n, cap; int *ht; int htcap; } EData; /* ht: id -> channel index + 1 */
typedef struct { unsigned tok; char urls[EPG_MAXURL][EPG_URLMAX]; int nurls; char (*ids)[EPG_IDMAX]; int nids; } EJob;

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static EData *edata;           /* the guide in use (main thread only, once swapped in) */
static EJob *pend;             /* posted, not started yet (main thread takes it in epg_tick) */
static unsigned tok, gen;
static int state;              /* 0 none, 1 loading, 2 ready, 3 no guide found */

static unsigned long long fnv(const char *s) { unsigned long long h = 1469598103934665603ULL; for (; *s; s++) { h ^= (unsigned char)*s; h *= 1099511628211ULL; } return h; }

/* ---- the guide in memory ------------------------------------------------------------------------ */
static void edata_free(EData *d) { if (!d) return; for (int i = 0; i < d->n; i++) free(d->ch[i].p); free(d->ch); free(d->ht); free(d); }
static int edata_rehash(EData *d, int ncap) {
  int *ht = calloc((size_t)ncap, sizeof(int)); if (!ht) return 0;
  for (int i = 0; i < d->n; i++) { int s = (int)(fnv(d->ch[i].id) & (unsigned)(ncap - 1)); while (ht[s]) s = (s + 1) & (ncap - 1); ht[s] = i + 1; }
  free(d->ht); d->ht = ht; d->htcap = ncap; return 1;
}
static EChan *edata_find(EData *d, const char *id) {
  if (!d || !d->htcap) return NULL; int s = (int)(fnv(id) & (unsigned)(d->htcap - 1));
  while (d->ht[s]) { EChan *c = &d->ch[d->ht[s] - 1]; if (!strcmp(c->id, id)) return c; s = (s + 1) & (d->htcap - 1); }
  return NULL;
}
static EChan *edata_get(EData *d, const char *id) {
  EChan *c = edata_find(d, id); if (c) return c;
  if (d->n >= d->cap) { int nc = d->cap ? d->cap * 2 : 32; EChan *v = realloc(d->ch, sizeof(EChan) * (size_t)nc); if (!v) return NULL; d->ch = v; d->cap = nc; }
  if (d->n + 1 > d->htcap / 2) { int nc = d->htcap ? d->htcap * 2 : 64; while (nc < (d->n + 1) * 4) nc *= 2; if (!edata_rehash(d, nc)) return NULL; }
  c = &d->ch[d->n]; memset(c, 0, sizeof *c); snprintf(c->id, sizeof c->id, "%s", id); d->n++;
  int s = (int)(fnv(id) & (unsigned)(d->htcap - 1)); while (d->ht[s]) s = (s + 1) & (d->htcap - 1); d->ht[s] = d->n;
  return c;
}

/* ---- the channel ids we want (a hash set of the playlist's ids) --------------------------------- */
/* A guide channel id is first taken as it is. If it is not equal to a playlist id, ids are also compared in
   a loose form: lower case, letters and digits only, with a trailing country part (".uk") and a trailing
   HD/SD mark ("HD", "FHD", "UHD", "SD", "4K") left out, so Free-TV's "BBCOne.uk" finds epgshare's
   "BBC.One.HD.uk" and "Channel5.uk" finds "Channel.5.HD.uk". The loose form leaves the country part out,
   so a match on it also needs the same country part on both sides (when both have one): a ".uk" channel is
   never given the programmes of a same-named channel of another country (epgshare's "BBC.News.kr").
   Two more things the loose form allows, for lists whose ids are older than the guide's: the country part
   may carry a number (epgshare's US2 file writes "Cheddar.us2" for "Cheddar.us"), and words that guides
   put after the channel's name ("TV", "Live", "Stream", "National", "Channel", "Network", "Official",
   "Television") are left out on both sides ("CBS.News.National.Stream.us2" for "CBSNews.us"), as long as
   3 letters of the name stay. */
/* the country part at the end of an id: 2-3 letters and maybe a number ("uk", "us", "us2"). Returns the
   number of letters ("us2" -> 2) and puts the dot before it in *dot; 0 when the id has none. */
static int cc_part(const char *b, const char **dot) {
  const char *d = strrchr(b, '.'); if (!d || d == b) return 0; const char *u = d + 1; int nl = 0;
  while (nl < 3 && isalpha((unsigned char)u[nl])) nl++;
  if (nl < 2 || (u[nl] && !(isdigit((unsigned char)u[nl]) && !u[nl + 1]))) return 0;
  if (dot) *dot = d; return nl;
}
/* the country part of an id in letters: "BBCOne.uk" -> "uk", "Cheddar.us2" -> "us"; "" when it has none */
static void id_cc(const char *s, char *out, size_t cap) {
  out[0] = 0; char b[EPG_IDMAX]; size_t n = strcspn(s, "@"); if (n >= sizeof b) n = sizeof b - 1; memcpy(b, s, n); b[n] = 0;
  const char *d = NULL; int nl = cc_part(b, &d); if (!nl || (size_t)nl + 1 > cap) return;
  for (int i = 0; i < nl; i++) out[i] = d[1 + i]; out[nl] = 0;
}
static void id_key(const char *s, char *out, size_t cap, int loose) {
  char b[EPG_IDMAX]; size_t n = strcspn(s, "@"); if (n >= sizeof b) n = sizeof b - 1; memcpy(b, s, n); b[n] = 0;
  if (loose) { const char *d = NULL; if (cc_part(b, &d)) b[d - b] = 0; }
  size_t o = 0; for (const char *p = b; *p && o + 1 < cap; p++) if (isalnum((unsigned char)*p)) out[o++] = (char)tolower((unsigned char)*p);
  out[o] = 0;
  if (loose) {
    static const char *mk[] = { "fhd", "uhd", "hd", "sd", "4k" }; for (int i = 0; i < 5; i++) { size_t ml = strlen(mk[i]);
      if (o >= ml + 3 && !strcmp(out + o - ml, mk[i])) { o -= ml; out[o] = 0; break; } }
    static const char *fw[] = { "television", "national", "official", "channel", "network", "stream", "live", "tv" };
    for (int cut = 1; cut; ) { cut = 0; for (int i = 0; i < 8; i++) { size_t fl = strlen(fw[i]);
      if (o > fl + 2 && !strcmp(out + o - fl, fw[i])) { o -= fl; out[o] = 0; cut = 1; break; } } }
  }
}
typedef struct { char (*ids)[EPG_IDMAX]; int *ht, *hn, *hc; int htcap; } WSet; /* hashes of: the id, its loose forms (without country, without HD mark) */
static void wset_free(WSet *w) { free(w->ht); free(w->hn); free(w->hc); memset(w, 0, sizeof *w); }
static int wset_init(WSet *w, char (*ids)[EPG_IDMAX], int n) {
  memset(w, 0, sizeof *w); int cap = 16; while (cap < n * 2) cap *= 2;
  w->ht = calloc((size_t)cap, sizeof(int)); w->hn = calloc((size_t)cap, sizeof(int)); w->hc = calloc((size_t)cap, sizeof(int));
  if (!w->ht || !w->hn || !w->hc) { wset_free(w); return 0; }
  w->ids = ids; w->htcap = cap;
  for (int i = 0; i < n; i++) { if (!ids[i][0]) continue; int s = (int)(fnv(ids[i]) & (unsigned)(cap - 1));
    while (w->ht[s]) { if (!strcmp(ids[w->ht[s] - 1], ids[i])) { s = -1; break; } s = (s + 1) & (cap - 1); }
    if (s >= 0) w->ht[s] = i + 1;
    for (int l = 0; l < 2; l++) { char k[EPG_IDMAX]; id_key(ids[i], k, sizeof k, l); if (!k[0]) continue; int *t = l ? w->hc : w->hn;
      int q = (int)(fnv(k) & (unsigned)(cap - 1)); int dup = 0;
      while (t[q]) { char k2[EPG_IDMAX]; id_key(w->ids[t[q] - 1], k2, sizeof k2, l); if (!strcmp(k, k2)) { dup = 1; break; } q = (q + 1) & (cap - 1); }
      if (!dup) t[q] = i + 1; } }
  return 1;
}
/* the playlist's own id that this guide channel id belongs to (NULL when none) */
static const char *wset_find(WSet *w, const char *id) {
  int s = (int)(fnv(id) & (unsigned)(w->htcap - 1));
  while (w->ht[s]) { if (!strcmp(w->ids[w->ht[s] - 1], id)) return w->ids[w->ht[s] - 1]; s = (s + 1) & (w->htcap - 1); }
  for (int l = 0; l < 2; l++) { char k[EPG_IDMAX]; id_key(id, k, sizeof k, l);
    if (!k[0] || (l && strlen(k) < 3)) continue; /* (very short loose keys would pair up channels that are not the same) */
    int *t = l ? w->hc : w->hn; s = (int)(fnv(k) & (unsigned)(w->htcap - 1));
    while (t[s]) { int ix = t[s] - 1; char k2[EPG_IDMAX]; id_key(w->ids[ix], k2, sizeof k2, l);
      if (!strcmp(k, k2)) {
        if (l) { /* (k leaves the country part out: the two ids must not be of two different countries) */
          char ca[4], cb[4]; id_cc(id, ca, sizeof ca); id_cc(w->ids[ix], cb, sizeof cb);
          if (ca[0] && cb[0] && strcasecmp(ca, cb)) { s = (s + 1) & (w->htcap - 1); continue; } }
        return w->ids[ix]; }
      s = (s + 1) & (w->htcap - 1); } }
  return NULL;
}

/* ---- small XMLTV reader --------------------------------------------------------------------------- */
static const char *find_sub(const char *h, size_t n, const char *needle) {
  size_t nl = strlen(needle); if (nl > n) return NULL;
  for (const char *p = h; (size_t)(h + n - p) >= nl; ) {
    const char *q = memchr(p, needle[0], (size_t)(h + n - p) - nl + 1); if (!q) return NULL;
    if (!memcmp(q, needle, nl)) return q; p = q + 1; }
  return NULL;
}
/* \"key=\\\"value\\\"\" inside an element's opening tag ([s, end)) */
static int p_attr(const char *s, const char *end, const char *key, char *out, size_t cap) {
  size_t kl = strlen(key); out[0] = 0;
  for (const char *p = s; p + kl < end; p++) {
    if (strncmp(p, key, kl) || (p != s && !isspace((unsigned char)p[-1]))) continue;
    const char *q = p + kl; while (q < end && isspace((unsigned char)*q)) q++;
    if (q >= end || *q != '=') continue; q++; while (q < end && isspace((unsigned char)*q)) q++;
    if (q >= end || (*q != '"' && *q != '\'')) continue;
    char qt = *q++; const char *e = memchr(q, qt, (size_t)(end - q)); if (!e) return 0;
    size_t n = (size_t)(e - q); if (n >= cap) n = cap - 1; memcpy(out, q, n); out[n] = 0; return 1; }
  return 0;
}
static long long days_from_civil(int y, unsigned m, unsigned d) {
  y -= m <= 2; const int era = (y >= 0 ? y : y - 399) / 400; const unsigned yoe = (unsigned)(y - era * 400);
  const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1; const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return (long long)era * 146097 + (long long)doe - 719468;
}
/* \"YYYYMMDDhhmmss +ZZZZ\" (the offset may be missing: then UTC) -> seconds since 1970; -1 when it is not one */
static long long t_parse(const char *s) {
  int Y, M, D, h, mi, se; char tz[24] = "";
  int n = sscanf(s, "%4d%2d%2d%2d%2d%2d %23s", &Y, &M, &D, &h, &mi, &se, tz);
  if (n < 6) return -1;
  if (Y < 1970 || Y > 2200 || M < 1 || M > 12 || D < 1 || D > 31 || h < 0 || h > 23 || mi < 0 || mi > 59 || se < 0 || se > 60) return -1;
  long long t = days_from_civil(Y, (unsigned)M, (unsigned)D) * 86400LL + h * 3600LL + mi * 60LL + se;
  if (tz[0] == '+' || tz[0] == '-') { int oh = 0, om = 0; if (sscanf(tz + 1, "%2d%2d", &oh, &om) == 2 && oh <= 14 && om < 60) t -= (tz[0] == '-' ? -1LL : 1LL) * (oh * 3600LL + om * 60LL); }
  return t;
}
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
    memcpy(out + o, s, (size_t)n); o += (size_t)n; s += (size_t)n; }
  while (o && (out[o - 1] == ' ' || out[o - 1] == '\t' || out[o - 1] == '\r' || out[o - 1] == '\n')) o--;
  out[o] = 0;
}
/* a title's text: inner tags dropped, the common entities decoded (&#8217; and friends as UTF-8) */
static void xml_text(char *out, size_t cap, const char *s, size_t len) {
  char tmp[EPG_TITLE * 6]; size_t o = 0;
  for (size_t i = 0; i < len && o + 8 < sizeof tmp; ) {
    unsigned char c = (unsigned char)s[i];
    if (c == '<') { while (i < len && s[i] != '>') i++; if (i < len) i++; continue; }
    if (c == '&') {
      size_t e = i + 1; while (e < len && e < i + 12 && s[e] != ';') e++;
      if (e < len && s[e] == ';') {
        const char *en = s + i + 1; size_t el = e - i - 1; unsigned cp = 0; int ok = 1;
        if (el == 3 && !strncasecmp(en, "amp", 3)) cp = '&'; else if (el == 2 && !strncasecmp(en, "lt", 2)) cp = '<'; else if (el == 2 && !strncasecmp(en, "gt", 2)) cp = '>';
        else if (el == 4 && !strncasecmp(en, "quot", 4)) cp = '"'; else if (el == 4 && !strncasecmp(en, "apos", 4)) cp = '\''; else if (el == 4 && !strncasecmp(en, "nbsp", 4)) cp = ' ';
        else if (el >= 2 && en[0] == '#') { cp = (el > 2 && (en[1] == 'x' || en[1] == 'X')) ? (unsigned)strtoul(en + 2, NULL, 16) : (unsigned)strtoul(en + 1, NULL, 10); if (cp == 0 || cp > 0x10FFFF) ok = 0; }
        else ok = 0;
        if (ok && cp) {
          if (cp < 0x80) tmp[o++] = (char)cp;
          else if (cp < 0x800) { tmp[o++] = (char)(0xC0 | (cp >> 6)); tmp[o++] = (char)(0x80 | (cp & 63)); }
          else if (cp < 0x10000) { tmp[o++] = (char)(0xE0 | (cp >> 12)); tmp[o++] = (char)(0x80 | ((cp >> 6) & 63)); tmp[o++] = (char)(0x80 | (cp & 63)); }
          else { tmp[o++] = (char)(0xF0 | (cp >> 18)); tmp[o++] = (char)(0x80 | ((cp >> 12) & 63)); tmp[o++] = (char)(0x80 | ((cp >> 6) & 63)); tmp[o++] = (char)(0x80 | (cp & 63)); }
          i = e + 1; continue; } } }
    tmp[o++] = (char)c; i++; }
  tmp[o] = 0; utf8_cp(out, cap, tmp);
}

typedef struct { EData *d; WSet w; long long now; int total; char *buf; size_t len, cap; } Parse;

static void p_prog(Parse *P, const char *el, size_t len) {
  const char *gt = memchr(el, '>', len); if (!gt) return;
  char ch[EPG_IDMAX], ts[40], te[40];
  if (!p_attr(el + 10, gt, "channel", ch, sizeof ch)) return;
  const char *wid = wset_find(&P->w, ch); if (!wid) return; /* (kept under the playlist's own id) */
  if (!p_attr(el + 10, gt, "start", ts, sizeof ts) || !p_attr(el + 10, gt, "stop", te, sizeof te)) return;
  long long s = t_parse(ts), e = t_parse(te); if (s < 0 || e <= s) return;
  if (e <= P->now - EPG_PAST || s >= P->now + EPG_FUTURE) return;
  if (P->total >= EPG_TOTAL) return;
  char title[EPG_TITLE]; title[0] = 0;
  const char *end = el + len;
  const char *tp = find_sub(gt, (size_t)(end - gt), "<title");
  if (tp) { const char *t1 = memchr(tp, '>', (size_t)(end - tp));
    if (t1) { const char *t2 = find_sub(t1 + 1, (size_t)(end - (t1 + 1)), "</title>"); if (t2) xml_text(title, sizeof title, t1 + 1, (size_t)(t2 - (t1 + 1))); } }
  if (!title[0]) return;
  EChan *c = edata_get(P->d, wid); if (!c || c->n >= EPG_CHCAP) return;
  if (c->n >= c->cap) { int nc = c->cap ? c->cap * 2 : 16; if (nc > EPG_CHCAP) nc = EPG_CHCAP; EpgProg *v = realloc(c->p, sizeof(EpgProg) * (size_t)nc); if (!v) return; c->p = v; c->cap = nc; }
  EpgProg *g = &c->p[c->n++]; g->s = s; g->e = e; snprintf(g->title, sizeof g->title, "%s", title); P->total++;
}
/* text in, whole <programme> elements out; a part element waits at the front of the buffer */
static void p_feed(Parse *P, const char *s, size_t n) {
  if (!n || P->total >= EPG_TOTAL) return;
  if (P->len + n + 1 > P->cap) {
    size_t nc = P->cap ? P->cap * 2 : 131072; while (nc < P->len + n + 1) nc <<= 1;
    if (nc > EPG_ELEM + 262144) nc = EPG_ELEM + 262144;
    if (nc < P->len + n + 1) P->len = 0; /* (more than any element: the rest of the old text goes) */
    char *v = realloc(P->buf, nc); if (!v) { P->len = 0; return; } P->buf = v; P->cap = nc; }
  memcpy(P->buf + P->len, s, n); P->len += n; P->buf[P->len] = 0;
  for (;;) {
    char *st = strstr(P->buf, "<programme");
    if (st && !(st[10] == '>' || isspace((unsigned char)st[10]))) { size_t off = (size_t)(st - P->buf), keep = P->len - off - 1; memmove(st, st + 1, keep); P->len--; P->buf[P->len] = 0; continue; }
    if (!st) { size_t keep = P->len < 12 ? P->len : 12; if (P->len > keep) memmove(P->buf, P->buf + P->len - keep, keep); P->len = keep; P->buf[P->len] = 0; return; }
    size_t off = (size_t)(st - P->buf);
    char *gt = memchr(st, '>', P->len - off);
    if (gt && gt[-1] == '/') { size_t end = (size_t)(gt - P->buf) + 1, rem = P->len - end; memmove(P->buf, P->buf + end, rem); P->len = rem; P->buf[P->len] = 0; continue; } /* (an empty <programme .../>) */
    char *en = strstr(st, "</programme>");
    if (!en) {
      if (P->len - off > EPG_ELEM) { size_t drop = off + 10, rem = P->len - drop; memmove(P->buf, P->buf + drop, rem); P->len = rem; P->buf[P->len] = 0; continue; } /* (too long: dropped) */
      if (off) { memmove(P->buf, st, P->len - off); P->len -= off; P->buf[P->len] = 0; }
      return; }
    size_t end = (size_t)(en - P->buf) + 12;
    p_prog(P, st, end - off);
    size_t rem = P->len - end; if (rem) memmove(P->buf, P->buf + end, rem); P->len = rem; P->buf[P->len] = 0;
    if (P->total >= EPG_TOTAL) { P->len = 0; return; }
  }
}
static void p_body(Parse *P, const unsigned char *body, size_t len, unsigned long long *fed) {
  if (len > 2 && body[0] == 0x1f && body[1] == 0x8b) { /* a .gz body (not a Content-Encoding: gunzip it here) */
    z_stream z; memset(&z, 0, sizeof z); if (inflateInit2(&z, 16 + 15) != Z_OK) return;
    unsigned char out[65536]; size_t in = 0; int rc = Z_OK;
    while (rc != Z_STREAM_END && *fed < EPG_MAXPLAIN && P->total < EPG_TOTAL) {
      if (z.avail_in == 0) { if (in >= len) break; size_t c = len - in; if (c > 65536) c = 65536; z.next_in = (Bytef *)(body + in); z.avail_in = (uInt)c; in += c; }
      z.next_out = out; z.avail_out = sizeof out; rc = inflate(&z, Z_NO_FLUSH);
      if (rc != Z_OK && rc != Z_STREAM_END && rc != Z_BUF_ERROR) break;
      size_t have = sizeof out - z.avail_out; if (have) { p_feed(P, (const char *)out, have); *fed += have; }
      if (rc == Z_BUF_ERROR && z.avail_in == 0 && in >= len) break; }
    inflateEnd(&z); return; }
  if (*fed < EPG_MAXPLAIN) { p_feed(P, (const char *)body, len); *fed += len; }
}

/* ---- loading (a thread of its own) --------------------------------------------------------------- */
static int cmp_prog(const void *a, const void *b) { const EpgProg *x = a, *y = b; return x->s < y->s ? -1 : x->s > y->s ? 1 : x->e < y->e ? -1 : x->e > y->e ? 1 : 0; }
/* epgshare renames a country file now and then (US1 -> US2, CA1 -> CA2). When one of its numbered links answers
   404, the next number of the same file name is tried once. */
static const char *epg_base(const char *url) { const char *s = strrchr(url, '/'); return s ? s + 1 : url; }
static int epg_next_name(const char *url, char *out, size_t cap) {
  if (strncasecmp(url, "https://epgshare01.online/", 26) && strncasecmp(url, "http://epgshare01.online/", 25)) return 0;
  const char *fn = epg_base(url); if (strncasecmp(fn, "epg_ripper_", 11)) return 0;
  size_t ul = strlen(url), xl = 7; if (ul < xl + 12 || strcasecmp(url + ul - xl, ".xml.gz")) return 0; /* (".xml.gz") */
  const char *d = url + ul - xl; if (!isdigit((unsigned char)d[-1]) || d[-1] == '9') return 0;
  if (d - 1 > fn && isdigit((unsigned char)d[-2])) return 0; /* (one digit only) */
  size_t pre = (size_t)(d - 1 - url); if (pre + 1 + xl + 1 > cap) return 0; /* (up to the digit before ".xml.gz") */
  memcpy(out, url, pre); out[pre] = (char)(d[-1] + 1); memcpy(out + pre + 1, ".xml.gz", xl + 1);
  return 1;
}
static void *epg_main(void *arg) {
  EJob *j = arg; unsigned my = j->tok; EData *d = calloc(1, sizeof *d);
  int st = 3, nch = 0, nprog = 0;
  Parse P; memset(&P, 0, sizeof P); P.d = d; P.now = (long long)time(NULL);
  if (!d || !wset_init(&P.w, j->ids, j->nids)) goto out;
  { unsigned long long fed = 0, down = 0;
    for (int u = 0; u < j->nurls && down < EPG_MAXALL; u++) {
      if (P.total >= EPG_TOTAL) break;
      pthread_mutex_lock(&mu); int stale = my != tok; pthread_mutex_unlock(&mu); if (stale) goto out;
      size_t blen = 0; int status = 0; unsigned char *body = net_fetch_max(j->urls[u], (size_t)EPG_MAXBODY, &blen, &status, 60000);
      if (!body && status == 404) { char alt[EPG_URLMAX]; /* (a numbered epgshare file that is gone: try the next number) */
        if (epg_next_name(j->urls[u], alt, sizeof alt)) { fprintf(stderr, "[epg] guide %d/%d: %s is gone (HTTP 404), trying %s\n", u + 1, j->nurls, epg_base(j->urls[u]), epg_base(alt));
          status = 0; blen = 0; body = net_fetch_max(alt, (size_t)EPG_MAXBODY, &blen, &status, 60000); } }
      fprintf(stderr, "[epg] guide %d/%d: %s (%d bytes, HTTP %d)\n", u + 1, j->nurls, body ? "fetched" : status ? "failed" : "no answer or too big", body ? (int)blen : 0, status);
      if (body && blen) { down += blen; p_body(&P, body, blen, &fed); } /* (each link in turn: the same channels are added to) */
      free(body); } }
  for (int i = 0; i < d->n; i++) { EChan *c = &d->ch[i]; if (!c->n) continue;
    qsort(c->p, (size_t)c->n, sizeof(EpgProg), cmp_prog);
    int w = 0; for (int k = 0; k < c->n; k++) { /* duplicates out (the same programme from two links) */
      if (w && c->p[w - 1].s == c->p[k].s && c->p[w - 1].e == c->p[k].e && !strcmp(c->p[w - 1].title, c->p[k].title)) continue;
      c->p[w++] = c->p[k]; } c->n = w; nch++; nprog += w; }
  st = nprog > 0 ? 2 : 3;
out:
  free(P.buf); wset_free(&P.w); free(j->ids); free(j);
  pthread_mutex_lock(&mu);
  if (my == tok) { if (st == 2 && d) { edata = d; d = NULL; } state = st; gen++; }
  pthread_mutex_unlock(&mu);
  edata_free(d);
  if (st != 2 || nprog == 0) fprintf(stderr, "[epg] no guide found for the playlist's channels\n");
  else fprintf(stderr, "[epg] ready: %d programmes on %d channels\n", nprog, nch);
  return NULL;
}

/* ---- the main thread's side ---------------------------------------------------------------------- */
void epg_reset(void) {
  pthread_mutex_lock(&mu); tok++; EData *old = edata; edata = NULL; EJob *pj = pend; pend = NULL; int had = state != 0 || old != NULL || pj != NULL; state = 0; if (had) gen++; pthread_mutex_unlock(&mu);
  edata_free(old); if (pj) { free(pj->ids); free(pj); }
}
void epg_post(char (*urls)[EPG_URLMAX], int nurls, char (*ids)[EPG_IDMAX], int nids) {
  EJob *j = calloc(1, sizeof *j); if (!j) return;
  if (nurls > EPG_MAXURL) nurls = EPG_MAXURL; if (nurls < 0) nurls = 0; if (nids < 0) nids = 0;
  j->nurls = nurls; j->nids = nids;
  for (int i = 0; i < nurls; i++) snprintf(j->urls[i], EPG_URLMAX, "%s", urls[i]);
  if (nids) { j->ids = malloc(sizeof *j->ids * (size_t)nids); if (!j->ids) { free(j); return; } memcpy(j->ids, ids, sizeof *j->ids * (size_t)nids); }
  pthread_mutex_lock(&mu); EJob *old = pend; pend = j; pthread_mutex_unlock(&mu);
  if (old) { free(old->ids); free(old); }
}
void epg_tick(void) {
  pthread_mutex_lock(&mu); EJob *j = pend; pend = NULL; unsigned my = 0; if (j) my = ++tok; pthread_mutex_unlock(&mu);
  if (!j) return;
  EData *old = edata; edata = NULL;
  pthread_mutex_lock(&mu); state = 1; gen++; pthread_mutex_unlock(&mu);
  edata_free(old);
  if (j->nurls <= 0 || j->nids <= 0) { pthread_mutex_lock(&mu); if (my == tok) { state = 0; gen++; } pthread_mutex_unlock(&mu); free(j->ids); free(j); return; }
  j->tok = my; pthread_t th;
  if (pthread_create(&th, NULL, epg_main, j)) { pthread_mutex_lock(&mu); if (my == tok) { state = 3; gen++; } pthread_mutex_unlock(&mu); free(j->ids); free(j); return; }
  pthread_detach(th);
  fprintf(stderr, "[epg] loading guide (%d link(s), %d channel id(s))\n", j->nurls, j->nids);
}
int epg_state(void) { pthread_mutex_lock(&mu); int s = state; pthread_mutex_unlock(&mu); return s; }
unsigned epg_gen(void) { pthread_mutex_lock(&mu); unsigned g = gen; pthread_mutex_unlock(&mu); return g; }
int epg_channels(void) { pthread_mutex_lock(&mu); int n = state == 2 && edata ? edata->n : 0; pthread_mutex_unlock(&mu); return n; }
int epg_count(void) { pthread_mutex_lock(&mu); int n = 0; if (state == 2 && edata) for (int i = 0; i < edata->n; i++) n += edata->ch[i].n; pthread_mutex_unlock(&mu); return n; }
const EpgProg *epg_list(const char *id, int *n) {
  if (n) *n = 0; if (!id || !*id) return NULL;
  pthread_mutex_lock(&mu); EChan *c = state == 2 ? edata_find(edata, id) : NULL; const EpgProg *p = c ? c->p : NULL; int cn = c ? c->n : 0; pthread_mutex_unlock(&mu);
  if (n) *n = cn; return p;
}
int epg_now(const char *id, long long now, EpgProg *cur, EpgProg *nxt) {
  if (cur) { memset(cur, 0, sizeof *cur); cur->s = cur->e = -1; } if (nxt) { memset(nxt, 0, sizeof *nxt); nxt->s = nxt->e = -1; }
  int n = 0; const EpgProg *p = epg_list(id, &n); if (!p || !n) return 0; int got = 0;
  for (int i = 0; i < n; i++) { if (p[i].s <= now && now < p[i].e) { if (cur) *cur = p[i]; got = 1;
      for (int k = i + 1; k < n; k++) if (p[k].s >= p[i].e) { if (nxt) *nxt = p[k]; got = 2; break; } return got; }
    if (p[i].s > now) { if (nxt) *nxt = p[i]; return 1; } }
  return 0;
}
