/* Angel Studios: the built-in addon (see core/angel.h).
   Sources, all public and with no sign-in:
   - https://www.angel.com/category/free: the "Free" collection page. Its server-rendered data lists the titles with
     some free content; a film's watchableAvailabilityStatus (WATCHABLE) or a series' firstWatchable one says
     whether free content is playable now (a series whose first episode is paid can still have free ones: the API
     is asked for those few). The playable ones are the two free catalogs (Angel TV films and Angel TV series).
   - https://api.angelstudios.com/graphql:
     * projects: every title, with the date it came to Angel for Guild members (GuildAvailabilityAction.startDatetime).
       The films of the last ANGEL_NEWWIN days are the "New on Angel" row: most are Guild titles (an Angel account
       with a Guild membership plays them on angel.com). A title with a free source in GUILD_SRC (Fawesome, free
       with ads) plays here; the others show Angel's own trailer. ANGEL_PINS stay in the row (the titles asked for).
     * project(slug): a film's title.url, a series' episodes' source.url() carry the signed HLS link when the title
       (episode) is free to watch, and are null when it is not; a film's trailers do too. The links are made per
       request, so the streams request asks for them fresh (a project's answer is kept 15 min for the title page
       and the stream request). */
#include "core/angel.h"
#include "core/net.h"
#include "core/store.h"
#include "core/json.h"
#include "cJSON.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <time.h>
#include <pthread.h>

#define ANGEL_TU   "builtin://angel/manifest.json"
#define ANGEL_PRE  "builtin://angel/"
#define ANGEL_GQL  "https://api.angelstudios.com/graphql"
#define ANGEL_FREE "https://www.angel.com/category/free"
#define ANGEL_IMG_P "https://images.angelstudios.com/image/upload/c_limit,w_342,q_auto,f_jpg/"   /* 2:3 covers: a card's size on the TV (small: the line is slow) */
#define ANGEL_IMG_L "https://images.angelstudios.com/image/upload/c_limit,w_780,q_auto,f_jpg/"   /* 16:9 art, episode stills */
#define ANGEL_IMG_G "https://images.angelstudios.com/image/upload/c_limit,w_300,q_auto,f_png/"   /* titles' logos */
#define ANGEL_CK   "angel.free.v2"   /* the playable titles on disk */
#define ANGEL_NEW  "angel.new.v2"    /* the New on Angel titles on disk (with their length) */
#define ANGEL_KEEP 43200             /* a list on disk: 12 h */
#define ANGEL_TTL  900               /* a title's links asked again after 15 min */
#define ANGEL_ID   160
#define ANGEL_NEWWIN 180             /* days: a title that came to Angel in this time is new */
#define ANGEL_NEWMAX 220             /* the New row's most titles */
#define ANGEL_BATCH 25               /* project(slug:) queries in one request */

/* the New on Angel row always keeps these first (the title asked for, then the rest by date) */
static const char *const ANGEL_PINS[] = { "carry-me-home", NULL };
/* Guild titles that also play free with ads on Fawesome: the slug, its Fawesome page (the page carries the HLS link) */
static const struct { const char *slug, *page; } GUILD_SRC[] = {
  { "carry-me-home", "https://fawesome.tv/movies/10652697/carry-me-home-a-remember-america-film" },
  { NULL, NULL }
};

#define Q_MOVIE "query($s: String!){ project(slug: $s){ title { __typename ... on ContentMovie { url duration } } trailers { name source { url(input: {segmentFormat: M4S}) } } } }"
#define Q_SERIES "query($s: String!){ project(slug: $s){ seasons { episodes { seasonNumber episodeNumber name subtitle description duration releaseDate publiclyAvailableDate posterLandscapeCloudinaryPath source { url(input: {segmentFormat: M4S}) } } } } }"
#define Q_NEW1 "{ projects { slug public title { __typename ... on ContentMovie { actionsToWatch { __typename ... on GuildAvailabilityAction { startDatetime } } } } } }"
#define Q_NEW2(slug) "project(slug:\"" slug "\"){ title { __typename ... on ContentMovie { name description originalReleaseDate duration genres contentRatings { rating } posterCloudinaryPath ta: images(category: TITLE_ART) { aspect cloudinaryPath } bd: images(category: BACKDROP) { aspect cloudinaryPath } lg: images(category: LOGO) { aspect cloudinaryPath } } } }"

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static cJSON *g_free; /* the playable titles of the Free collection, in the page's order */
static cJSON *g_new;  /* the films new on Angel, pins first then by date */
static struct { char slug[96]; time_t at; int kind; /* 1 series, 2 film, 0 none */ double dur; char url[1024]; char tr[1024]; cJSON *vids; } g_proj; /* the last title asked of the API */

/* ---- small buffers and escapes ------------------------------------------------------------ */
typedef struct { char *p; size_t n, cap; } Buf;
static void bput(Buf *b, const char *s, size_t k) {
  if (b->n + k + 1 > b->cap) { size_t c = (b->n + k + 1) * 2 + 256; char *q = realloc(b->p, c); if (!q) return; b->p = q; b->cap = c; }
  memcpy(b->p + b->n, s, k); b->n += k; b->p[b->n] = 0;
}
static void bch(Buf *b, char c) { bput(b, &c, 1); }
static void bstr(Buf *b, const char *s) { bput(b, s, strlen(s)); }
static void bcp(Buf *b, unsigned cp) { /* one code point as UTF-8 */
  char t[4];
  if (cp < 0x80) { t[0] = (char)cp; bput(b, t, 1); }
  else if (cp < 0x800) { t[0] = (char)(0xC0 | (cp >> 6)); t[1] = (char)(0x80 | (cp & 63)); bput(b, t, 2); }
  else if (cp < 0x10000) { t[0] = (char)(0xE0 | (cp >> 12)); t[1] = (char)(0x80 | ((cp >> 6) & 63)); t[2] = (char)(0x80 | (cp & 63)); bput(b, t, 3); }
  else { t[0] = (char)(0xF0 | (cp >> 18)); t[1] = (char)(0x80 | ((cp >> 12) & 63)); t[2] = (char)(0x80 | ((cp >> 6) & 63)); t[3] = (char)(0x80 | (cp & 63)); bput(b, t, 4); }
}
static unsigned hex4(const char *s) { unsigned v = 0; for (int i = 0; i < 4; i++) { int c = (unsigned char)s[i]; int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : 0; v = v << 4 | (unsigned)d; } return v; }
static int hexv(int c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }
static void udec(const char *s, char *out, size_t cap) { /* %XX back to its byte (the addon protocol encodes catalog and title ids) */
  size_t o = 0; for (; s && *s && o + 1 < cap; s++) {
    if (*s == '%' && hexv((unsigned char)s[1]) >= 0 && hexv((unsigned char)s[2]) >= 0) { int h = hexv((unsigned char)s[1]) << 4 | hexv((unsigned char)s[2]); if (h) out[o++] = (char)h; s += 2; }
    else out[o++] = *s; }
  out[o] = 0;
}
static void strip_json(char *s) { size_t n = strlen(s); if (n > 5 && !strcmp(s + n - 5, ".json")) s[n - 5] = 0; }
static int slug_ok(const char *s) { if (!s || !*s) return 0; for (; *s; s++) if (!((*s >= 'a' && *s <= 'z') || (*s >= '0' && *s <= '9') || *s == '-')) return 0; return 1; }
/* "YYYY-MM-DDTHH:MM:SSZ" (UTC) as seconds since 1970; 0 when it is not one */
static time_t iso_epoch(const char *s) {
  int y = 0, m = 0, d = 0, hh = 0, mm = 0, ss = 0;
  if (!s || sscanf(s, "%4d-%2d-%2dT%2d:%2d:%2d", &y, &m, &d, &hh, &mm, &ss) < 3 || y < 1970 || m < 1 || m > 12 || d < 1 || d > 31) return 0;
  int yy = y - (m <= 2); long era = (yy >= 0 ? yy : yy - 399) / 400; long yoe = yy - era * 400;
  long doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1, doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  long days = era * 146097 + doe - 719468;
  return (time_t)days * 86400 + hh * 3600 + mm * 60 + ss;
}

/* the text of the page's server-rendered data: its self.__next_f.push([1,"..."]) strings, JSON-unescaped and joined */
static char *flight_text(const char *html) {
  Buf b = { 0 }; const char *p = html;
  while ((p = strstr(p, "__next_f.push([1,\""))) {
    const char *s = p + 18;
    while (*s) {
      char c = *s++;
      if (c == '"') break;
      if (c != '\\' || !*s) { bch(&b, c); continue; }
      char e = *s++;
      switch (e) {
        case 'n': bch(&b, '\n'); break; case 't': bch(&b, '\t'); break; case 'r': bch(&b, '\r'); break; case 'b': bch(&b, '\b'); break; case 'f': bch(&b, '\f'); break;
        case 'u': { unsigned cp = hex4(s); s += 4; /* (the chunk ends only at an unescaped quote: four hex digits are there) */
          if (cp >= 0xD800 && cp <= 0xDBFF && s[0] == '\\' && s[1] == 'u') { unsigned lo = hex4(s + 2); if (lo >= 0xDC00 && lo <= 0xDFFF) { cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00); s += 6; } }
          bcp(&b, cp); break; }
        default: bch(&b, e); break; /* \" \\ \/ and anything else as itself */
      }
    }
    if (!*s) break;
    p = s + 1;
  }
  return b.p;
}

/* ---- Angel's public API ---------------------------------------------------------------------- */
static cJSON *gql_send(char *body) {
  static const char *const HS[] = { "Content-Type: application/json", "Accept: application/json", "Origin: https://www.angel.com", "Referer: https://www.angel.com/", NULL };
  size_t bl = 0; int st = 0; unsigned char *resp = net_post_fetch_sync(ANGEL_GQL, HS, body, strlen(body), 60000, &bl, &st);
  free(body); if (!resp) { fprintf(stderr, "[angel] the Angel API: no answer\n"); return NULL; }
  cJSON *j = cJSON_Parse((const char *)resp); free(resp);
  if (!cJSON_IsObject(j)) { fprintf(stderr, "[angel] the Angel API: an answer that is not JSON (HTTP %d)\n", st); cJSON_Delete(j); return NULL; }
  if (cJSON_GetObjectItemCaseSensitive(j, "errors")) { fprintf(stderr, "[angel] the Angel API: HTTP %d with errors\n", st); cJSON_Delete(j); return NULL; }
  return j;
}
static cJSON *gql_send_q(const char *q) { cJSON *o = cJSON_CreateObject(); if (!o) return NULL; cJSON_AddStringToObject(o, "query", q); char *b = cJSON_PrintUnformatted(o); cJSON_Delete(o); return b ? gql_send(b) : NULL; }
static cJSON *gql_post(const char *q, const char *slug) {
  cJSON *o = cJSON_CreateObject(); if (!o) return NULL;
  cJSON_AddStringToObject(o, "query", q);
  cJSON *v = cJSON_CreateObject(); cJSON_AddStringToObject(v, "s", slug); cJSON_AddItemToObject(o, "variables", v);
  char *body = cJSON_PrintUnformatted(o); cJSON_Delete(o); if (!body) return NULL;
  return gql_send(body);
}

/* ---- the free titles ------------------------------------------------------------------------ */
static const char *pick_path(const cJSON *node, const char *const *keys) { for (int i = 0; keys[i]; i++) { const char *p = js_str(js_obj(node, keys[i]), "cloudinaryPath", ""); if (*p) return p; } return ""; }

/* a series the page does not mark as free now: does the API give any of its episodes a link? (only asked for those few) */
static int series_has_free(const char *slug) {
  cJSON *doc = gql_post("query($s: String!){ project(slug: $s){ seasons { episodes { source { url(input: {segmentFormat: M4S}) } } } } }", slug);
  const cJSON *p = js_obj(js_obj(doc, "data"), "project"), *se, *ep; int ok = 0, asked = doc && p;
  cJSON_ArrayForEach(se, js_arr(p, "seasons")) { cJSON_ArrayForEach(ep, js_arr(se, "episodes")) if (*js_str(js_obj(ep, "source"), "url", "")) { ok = 1; break; } if (ok) break; }
  cJSON_Delete(doc);
  if (asked) fprintf(stderr, "[angel] %s: %s free episode(s)\n", slug, ok ? "has" : "no");
  return asked ? ok : 1; /* (no answer: kept, the title page and the stream find out) */
}

/* the ContentCollectionEdge nodes of the Free page: the titles with free content, playable ones only */
static cJSON *free_parse(const char *fl) {
  static const char *const PK[] = { "posterTitleImage", "posterNonTitleImage", "posterStillImage", "posterAngelImage", "squareNonTitleImage", NULL };
  static const char *const LK[] = { "landscapeTitleImage", "landscapeBackdropImage", "landscapeStillImage", "landscapeAngelImage", "landscapeNonTitleImage", NULL };
  static const char *const GK[] = { "logoImage", NULL };
  cJSON *out = cJSON_CreateArray(); if (!out) return NULL;
  char seen[128][72]; int ns = 0;
  const char *p = fl, *tag = "{\"__typename\":\"ContentCollectionEdge\"";
  while ((p = strstr(p, tag))) {
    const char *e = NULL; cJSON *edge = cJSON_ParseWithOpts(p, &e, 0);
    if (!edge || !e || e == p) { if (edge) cJSON_Delete(edge); p += 8; continue; }
    p = e;
    const cJSON *node = js_obj(edge, "node"), *pr = js_obj(node, "project");
    const char *slug = js_str(pr, "slug", NULL), *tn = js_str(node, "__typename", "");
    int series = !strcmp(tn, "ContentSeries"), ok = 0;
    if (series)
      ok = !strcmp(js_str(js_obj(node, "firstWatchable"), "watchableAvailabilityStatus", ""), "WATCHABLE")
        || (slug && slug_ok(slug) && strlen(slug) < sizeof seen[0] && series_has_free(slug)); /* (a series whose first episode is paid can still have free episodes: Somebody's Gotta Do It) */
    else if (!strcmp(tn, "ContentMovie")) ok = !strcmp(js_str(node, "watchableAvailabilityStatus", ""), "WATCHABLE");
    if (!ok || !slug || !*slug || strlen(slug) >= sizeof seen[0]) { cJSON_Delete(edge); continue; }
    int dup = 0; for (int i = 0; i < ns; i++) if (!strcmp(seen[i], slug)) { dup = 1; break; }
    if (dup) { cJSON_Delete(edge); continue; }
    snprintf(seen[ns++], sizeof seen[0], "%s", slug);
    cJSON *it = cJSON_CreateObject();
    cJSON_AddStringToObject(it, "slug", slug);
    cJSON_AddStringToObject(it, "kind", series ? "series" : "movie");
    cJSON_AddStringToObject(it, "name", js_str(node, "name", slug));
    cJSON_AddStringToObject(it, "desc", js_str(node, "description", ""));
    { const char *dt = js_str(node, "originalReleaseDate", ""); char yr[8] = ""; if (strlen(dt) >= 4) { memcpy(yr, dt, 4); yr[4] = 0; } cJSON_AddStringToObject(it, "year", yr); }
    { const cJSON *ga = js_arr(node, "genres"), *g; cJSON *gj = cJSON_CreateArray(); cJSON_ArrayForEach(g, ga) if (cJSON_IsString(g) && g->valuestring[0]) cJSON_AddItemToArray(gj, cJSON_CreateString(g->valuestring)); cJSON_AddItemToObject(it, "genres", gj); }
    { const char *rt = js_str(cJSON_GetArrayItem(js_arr(node, "contentRatings"), 0), "rating", ""); if (*rt) cJSON_AddStringToObject(it, "rating", rt); }
    cJSON_AddStringToObject(it, "pp", pick_path(node, PK)); cJSON_AddStringToObject(it, "lp", pick_path(node, LK)); cJSON_AddStringToObject(it, "lg", pick_path(node, GK));
    cJSON_AddNumberToObject(it, "score", js_num(pr, "highestScore", 0));
    cJSON_AddItemToArray(out, it);
    cJSON_Delete(edge);
  }
  return out;
}

/* the playable titles: kept in memory for the session and on disk for 12 h (under mu) */
static cJSON *free_list(void) {
  if (g_free) return g_free;
  size_t l = 0; unsigned char *d = cache_read(ANGEL_CK, ANGEL_KEEP, &l);
  if (d) { cJSON *j = cJSON_Parse((const char *)d); free(d); if (cJSON_IsArray(j) && cJSON_GetArraySize(j)) { g_free = j; return g_free; } cJSON_Delete(j); }
  size_t hl = 0; int st = 0; unsigned char *html = net_fetch_sync(ANGEL_FREE, &hl, &st, 30000);
  if (!html || st != 200 || !hl) { fprintf(stderr, "[angel] the free page: %s\n", st ? "an error answer" : "no answer"); free(html); return NULL; }
  char *fl = flight_text((const char *)html); free(html);
  if (!fl) { fprintf(stderr, "[angel] the free page: no data in it\n"); return NULL; }
  cJSON *arr = free_parse(fl); free(fl);
  if (!arr || !cJSON_GetArraySize(arr)) { fprintf(stderr, "[angel] the free page: no free titles found\n"); cJSON_Delete(arr); return NULL; }
  { char *txt = cJSON_PrintUnformatted(arr); if (txt) { cache_write(ANGEL_CK, (const unsigned char *)txt, strlen(txt)); free(txt); } }
  { int nm = 0, nf = 0; const cJSON *x; cJSON_ArrayForEach(x, arr) { if (!strcmp(js_str(x, "kind", ""), "movie")) nm++; else nf++; } fprintf(stderr, "[angel] free titles: %d (%d films, %d series)\n", nm + nf, nm, nf); }
  g_free = arr; return g_free;
}
static int has_genre(const cJSON *it, const char *genre) { const cJSON *g; cJSON_ArrayForEach(g, js_arr(it, "genres")) if (cJSON_IsString(g) && !strcasecmp(g->valuestring, genre)) return 1; return 0; }
static const cJSON *free_item(const char *slug) { const cJSON *x, *l = g_free; cJSON_ArrayForEach(x, l) if (!strcmp(js_str(x, "slug", ""), slug)) return x; return NULL; }

/* ---- the New on Angel titles ---------------------------------------------------------------- */
typedef struct { char slug[96]; time_t at; } NItem;
static int nitem_cmp(const void *a, const void *b) { const NItem *x = a, *y = b; return x->at < y->at ? 1 : x->at > y->at ? -1 : 0; }
static const char *img_aspect(const cJSON *arr, const char *aspect) {
  const cJSON *im; cJSON_ArrayForEach(im, arr) if (!strcmp(js_str(im, "aspect", ""), aspect)) { const char *p = js_str(im, "cloudinaryPath", ""); if (*p) return p; }
  return "";
}

/* the films that came to Angel in the last ANGEL_NEWWIN days (from the API's projects list): pins first, then the
   newest; each one's name, description, year, genres, rating and pictures from project(slug) in batches.
   Kept in memory and on disk for 12 h (under mu); NULL when the API gave no answer (asked again later) */
static cJSON *new_list(void) {
  if (g_new) return g_new;
  size_t l = 0; unsigned char *d = cache_read(ANGEL_NEW, ANGEL_KEEP, &l);
  if (d) { cJSON *j = cJSON_Parse((const char *)d); free(d); if (cJSON_IsArray(j) && cJSON_GetArraySize(j)) { g_new = j; return g_new; } cJSON_Delete(j); }
  cJSON *doc = gql_send_q(Q_NEW1);
  const cJSON *pr = js_arr(js_obj(doc, "data"), "projects"), *p;
  if (!doc || !pr) { fprintf(stderr, "[angel] new on Angel: no list from the Angel API\n"); cJSON_Delete(doc); return NULL; }
  time_t now = time(NULL); NItem *sel = NULL; int ns = 0, cap = 0;
  cJSON_ArrayForEach(p, pr) {
    const char *slug = js_str(p, "slug", NULL); const cJSON *t = js_obj(p, "title");
    if (!slug_ok(slug) || strlen(slug) >= sizeof sel[0].slug || !js_bool(p, "public", 0) || strcmp(js_str(t, "__typename", ""), "ContentMovie")) continue;
    time_t at = 0; const cJSON *a;
    cJSON_ArrayForEach(a, js_arr(t, "actionsToWatch")) if (!strcmp(js_str(a, "__typename", ""), "GuildAvailabilityAction")) { time_t v = iso_epoch(js_str(a, "startDatetime", "")); if (v > at) at = v; }
    if (!at) continue;
    int pin = 0; for (int i = 0; ANGEL_PINS[i]; i++) if (!strcmp(ANGEL_PINS[i], slug)) pin = 1;
    if (!pin && (at > now || now - at > (time_t)ANGEL_NEWWIN * 86400)) continue;
    if (ns == cap) { int nc = cap ? cap * 2 : 128; NItem *q2 = realloc(sel, (size_t)nc * sizeof *q2); if (!q2) break; sel = q2; cap = nc; }
    snprintf(sel[ns].slug, sizeof sel[0].slug, "%s", slug); sel[ns].at = at; ns++;
  }
  cJSON_Delete(doc);
  if (!ns) { fprintf(stderr, "[angel] new on Angel: none found\n"); free(sel); return NULL; }
  qsort(sel, (size_t)ns, sizeof *sel, nitem_cmp);
  NItem *ord = malloc((size_t)ns * sizeof *ord); int no = 0;
  if (ord) {
    for (int i = 0; ANGEL_PINS[i]; i++) for (int k = 0; k < ns; k++) if (!strcmp(sel[k].slug, ANGEL_PINS[i])) { int dup = 0; for (int q2 = 0; q2 < no; q2++) if (!strcmp(ord[q2].slug, sel[k].slug)) dup = 1; if (!dup) ord[no++] = sel[k]; }
    for (int k = 0; k < ns && no < ANGEL_NEWMAX; k++) { int pin = 0; for (int i = 0; ANGEL_PINS[i]; i++) if (!strcmp(sel[k].slug, ANGEL_PINS[i])) pin = 1; if (!pin) ord[no++] = sel[k]; }
  }
  free(sel);
  cJSON *out = cJSON_CreateArray(); int ok = ord != NULL && out != NULL;
  for (int k = 0; k < no && ok; k += ANGEL_BATCH) {
    int nb = no - k < ANGEL_BATCH ? no - k : ANGEL_BATCH;
    Buf q = { 0 }; bch(&q, '{');
    for (int i = 0; i < nb; i++) { char al[1200]; snprintf(al, sizeof al, "p%d:" Q_NEW2("%s") " ", i, ord[k + i].slug); bstr(&q, al); }
    bch(&q, '}');
    cJSON *d2 = gql_send_q(q.p); free(q.p);
    if (!d2) { ok = 0; break; }
    for (int i = 0; i < nb; i++) {
      char ak[16]; snprintf(ak, sizeof ak, "p%d", i);
      const cJSON *it = js_obj(js_obj(js_obj(d2, "data"), ak), "title"), *g;
      const char *name = js_str(it, "name", ""); if (!*name) continue;
      cJSON *o = cJSON_CreateObject(); if (!o) continue;
      cJSON_AddStringToObject(o, "slug", ord[k + i].slug); cJSON_AddStringToObject(o, "kind", "movie"); cJSON_AddStringToObject(o, "name", name);
      cJSON_AddStringToObject(o, "desc", js_str(it, "description", ""));
      { const char *dt = js_str(it, "originalReleaseDate", ""); char yr[8] = ""; if (strlen(dt) >= 4) { memcpy(yr, dt, 4); yr[4] = 0; } cJSON_AddStringToObject(o, "year", yr); }
      { double dur = js_num(it, "duration", 0); if (dur > 0) cJSON_AddNumberToObject(o, "dur", dur); }
      { cJSON *gj = cJSON_CreateArray(); cJSON_ArrayForEach(g, js_arr(it, "genres")) if (cJSON_IsString(g) && g->valuestring[0]) cJSON_AddItemToArray(gj, cJSON_CreateString(g->valuestring)); cJSON_AddItemToObject(o, "genres", gj); }
      { const char *rt = js_str(cJSON_GetArrayItem(js_arr(it, "contentRatings"), 0), "rating", ""); if (*rt) cJSON_AddStringToObject(o, "rating", rt); }
      { const cJSON *ta = js_arr(it, "ta"), *bd = js_arr(it, "bd"), *lg = js_arr(it, "lg");
        const char *pp = img_aspect(ta, "2:3"); if (!*pp) pp = js_str(it, "posterCloudinaryPath", "");
        const char *lp = img_aspect(bd, "16:9"); if (!*lp) lp = img_aspect(ta, "16:9");
        const char *lo = img_aspect(lg, "9:5"); if (!*lo) lo = img_aspect(lg, "2:1");
        cJSON_AddStringToObject(o, "pp", pp); cJSON_AddStringToObject(o, "lp", lp); cJSON_AddStringToObject(o, "lg", lo); }
      cJSON_AddItemToArray(out, o);
    }
    cJSON_Delete(d2);
  }
  free(ord);
  if (!ok || !cJSON_GetArraySize(out)) { fprintf(stderr, "[angel] new on Angel: the titles could not be read\n"); cJSON_Delete(out); return NULL; }
  { char *txt = cJSON_PrintUnformatted(out); if (txt) { cache_write(ANGEL_NEW, (const unsigned char *)txt, strlen(txt)); free(txt); } }
  fprintf(stderr, "[angel] new on Angel: %d film(s)\n", cJSON_GetArraySize(out));
  g_new = out; return g_new;
}
static const cJSON *new_item(const char *slug) { const cJSON *x, *l = g_new; cJSON_ArrayForEach(x, l) if (!strcmp(js_str(x, "slug", ""), slug)) return x; return NULL; }

/* ---- the free source of a Guild title (Fawesome: free with ads) ------------------------------- */
static const char *src_page(const char *slug) { for (int i = 0; GUILD_SRC[i].slug; i++) if (!strcmp(GUILD_SRC[i].slug, slug)) return GUILD_SRC[i].page; return NULL; }
/* the HLS link from the title's Fawesome page (kept 6 h in memory, under mu) */
static int fawesome_get(const char *slug, char *out, size_t cap) {
  const char *page = src_page(slug); if (!page) return 0;
  static char cSlug[64], cUrl[700]; static time_t cAt;
  if (cAt && time(NULL) - cAt < 21600 && !strcmp(cSlug, slug) && cUrl[0]) { snprintf(out, cap, "%s", cUrl); return 1; }
  size_t len = 0; int st = 0; unsigned char *html = net_fetch_sync(page, &len, &st, 30000);
  if (!html || st != 200 || !len) { fprintf(stderr, "[angel] fawesome: %s for %s\n", st ? "an error answer" : "no answer", slug); free(html); return 0; }
  const char *p = strstr((const char *)html, "\"video_hls_url\":\""); size_t o = 0;
  if (p) { p += 17; while (*p && *p != '"' && o + 1 < sizeof cUrl) { if (*p == '\\' && p[1] == '/') { cUrl[o++] = '/'; p += 2; } else if (*p == '\\' && p[1]) { cUrl[o++] = p[1]; p += 2; } else cUrl[o++] = *p++; } }
  cUrl[o] = 0; free(html);
  if (strncmp(cUrl, "https://", 8) || !strstr(cUrl, ".m3u8")) { fprintf(stderr, "[angel] fawesome: no HLS link in the page of %s\n", slug); cUrl[0] = 0; return 0; }
  fprintf(stderr, "[angel] %s: a Fawesome link\n", slug);
  snprintf(cSlug, sizeof cSlug, "%s", slug); cAt = time(NULL);
  snprintf(out, cap, "%s", cUrl); return 1;
}

/* the title's playable links (under mu): 1 series (vids: the free episodes; each has its signed link in "u"),
   2 film (url, dur seconds, tr: the trailer's link), 0 when it could not be had now (the API gave no answer; asked again next time) */
static int proj_get(const char *slug, int series) {
  int kind = series ? 1 : 2; time_t now = time(NULL);
  if (g_proj.at && g_proj.kind == kind && now - g_proj.at < ANGEL_TTL && !strcmp(g_proj.slug, slug)) return kind;
  if (g_proj.vids) cJSON_Delete(g_proj.vids);
  memset(&g_proj, 0, sizeof g_proj); snprintf(g_proj.slug, sizeof g_proj.slug, "%s", slug);
  cJSON *doc = gql_post(series ? Q_SERIES : Q_MOVIE, slug);
  const cJSON *proj = js_obj(js_obj(doc, "data"), "project");
  if (!doc || !proj) { fprintf(stderr, "[angel] %s: the Angel API has no answer for this title\n", slug); cJSON_Delete(doc); g_proj.slug[0] = 0; return 0; }
  if (series) {
    cJSON *vids = cJSON_CreateArray(); const cJSON *se, *ep; int total = 0;
    cJSON_ArrayForEach(se, js_arr(proj, "seasons")) cJSON_ArrayForEach(ep, js_arr(se, "episodes")) {
      total++;
      const char *u = js_str(js_obj(ep, "source"), "url", ""); if (!*u) continue;
      int sn = (int)js_num(ep, "seasonNumber", -1), en = (int)js_num(ep, "episodeNumber", -1); if (sn < 0 || en < 0) continue;
      char id[ANGEL_ID]; snprintf(id, sizeof id, "angel:%s:%d:%d", slug, sn, en);
      int dup = 0; const cJSON *x; cJSON_ArrayForEach(x, vids) if (!strcmp(js_str(x, "id", ""), id)) { dup = 1; break; } if (dup) continue;
      const char *nm = js_str(ep, "subtitle", ""); if (!*nm) nm = js_str(ep, "name", "");
      cJSON *v = cJSON_CreateObject();
      cJSON_AddStringToObject(v, "id", id); cJSON_AddNumberToObject(v, "season", sn); cJSON_AddNumberToObject(v, "episode", en);
      cJSON_AddStringToObject(v, "name", nm); cJSON_AddStringToObject(v, "title", nm);
      { const char *ov = js_str(ep, "description", ""); if (*ov) cJSON_AddStringToObject(v, "overview", ov); }
      { const char *th = js_str(ep, "posterLandscapeCloudinaryPath", ""); if (*th) { char tb[640]; snprintf(tb, sizeof tb, ANGEL_IMG_L "%s", th); cJSON_AddStringToObject(v, "thumbnail", tb); } }
      { const char *rd = js_str(ep, "publiclyAvailableDate", ""); if (!*rd) rd = js_str(ep, "releaseDate", ""); if (strlen(rd) >= 10) { char d[11]; memcpy(d, rd, 10); d[10] = 0; cJSON_AddStringToObject(v, "released", d); } }
      cJSON_AddStringToObject(v, "u", u);
      cJSON_AddItemToArray(vids, v);
    }
    g_proj.vids = vids; g_proj.kind = 1;
    fprintf(stderr, "[angel] %s: %d free episode(s) of %d\n", slug, cJSON_GetArraySize(vids), total);
  } else {
    const cJSON *t = js_obj(proj, "title"), *tr;
    snprintf(g_proj.url, sizeof g_proj.url, "%s", js_str(t, "url", ""));
    g_proj.dur = js_num(t, "duration", 0); g_proj.kind = 2;
    cJSON_ArrayForEach(tr, js_arr(proj, "trailers")) { const char *tu = js_str(js_obj(tr, "source"), "url", ""); if (*tu) { snprintf(g_proj.tr, sizeof g_proj.tr, "%s", tu); break; } }
    fprintf(stderr, "[angel] %s: %s\n", slug, g_proj.url[0] ? "a free film" : g_proj.tr[0] ? "not free to watch now (a trailer)" : "not free to watch now");
  }
  cJSON_Delete(doc); g_proj.at = now; return kind;
}

/* ---- the addon's answers -------------------------------------------------------------------- */
static int img_url(char *out, size_t cap, const char *prefix, const char *path) { if (!path || !*path) { out[0] = 0; return 0; } snprintf(out, cap, "%s%s", prefix, path); return 1; }
static void add_pics(cJSON *m, const cJSON *it) {
  char u[700];
  if (img_url(u, sizeof u, ANGEL_IMG_P, js_str(it, "pp", ""))) cJSON_AddStringToObject(m, "poster", u);
  if (img_url(u, sizeof u, ANGEL_IMG_L, js_str(it, "lp", ""))) cJSON_AddStringToObject(m, "background", u);
  if (img_url(u, sizeof u, ANGEL_IMG_G, js_str(it, "lg", ""))) cJSON_AddStringToObject(m, "logo", u);
}
static void add_genres(cJSON *m, const cJSON *it) { const cJSON *ga = js_arr(it, "genres"); if (ga && cJSON_GetArraySize(ga)) cJSON_AddItemToObject(m, "genres", cJSON_Duplicate(ga, 1)); }
static void add_year(cJSON *m, const cJSON *it) { const char *yr = js_str(it, "year", ""); if (*yr) cJSON_AddStringToObject(m, "releaseInfo", yr); }
static void runtime_fmt(double secs, char *out, size_t cap);
static void add_runtime(cJSON *m, const cJSON *it) { double dur = js_num(it, "dur", 0); if (dur > 0) { char rt[32]; runtime_fmt(dur, rt, sizeof rt); cJSON_AddStringToObject(m, "runtime", rt); } }

static cJSON *catalog_meta(const cJSON *it) {
  cJSON *m = cJSON_CreateObject(); char id[ANGEL_ID]; snprintf(id, sizeof id, "angel:%s", js_str(it, "slug", ""));
  cJSON_AddStringToObject(m, "id", id); cJSON_AddStringToObject(m, "type", js_str(it, "kind", "movie")); cJSON_AddStringToObject(m, "name", js_str(it, "name", id));
  add_pics(m, it); cJSON_AddStringToObject(m, "posterShape", "poster");
  cJSON_AddStringToObject(m, "description", js_str(it, "desc", "")); add_year(m, it); add_genres(m, it); add_runtime(m, it);
  return m;
}
static void parse_extra(const char *ex, char *genre, size_t gcap, int *skip) {
  genre[0] = 0; *skip = 0; if (!ex) return;
  const char *p = ex;
  while (*p) { const char *e = strchr(p, '&'); if (!e) e = p + strlen(p); char tok[256]; size_t l = (size_t)(e - p); if (l >= sizeof tok) l = sizeof tok - 1; memcpy(tok, p, l); tok[l] = 0;
    if (!strncmp(tok, "genre=", 6)) udec(tok + 6, genre, gcap); else if (!strncmp(tok, "skip=", 5)) *skip = atoi(tok + 5);
    p = *e ? e + 1 : e; }
}
static void runtime_fmt(double secs, char *out, size_t cap) { int mn = (int)((secs + 30) / 60); if (mn <= 0) { out[0] = 0; return; } if (mn >= 60) { if (mn % 60) snprintf(out, cap, "%dh %dmin", mn / 60, mn % 60); else snprintf(out, cap, "%dh", mn / 60); } else snprintf(out, cap, "%dmin", mn); }

static void serve_catalog(const char *type, const char *cid, const char *extra, unsigned char **body, size_t *len, int *status) {
  int isnew = !strcmp(cid, "angel-tv-new");
  cJSON *list = isnew ? new_list() : free_list(); if (!list) return; /* no answer: the row keeps what it had, asked again later */
  char genre[48]; int skip = 0; parse_extra(extra, genre, sizeof genre, &skip);
  int series = !strcmp(type, "series"); cJSON *metas = cJSON_CreateArray(); const cJSON *it; int idx = 0;
  cJSON_ArrayForEach(it, list) {
    if (!isnew && ((!strcmp(js_str(it, "kind", ""), "series") ? 1 : 0) != series)) continue;
    if (!isnew && genre[0] && strcasecmp(genre, "All") && !has_genre(it, genre)) continue;
    if (idx++ < skip) continue;
    cJSON_AddItemToArray(metas, catalog_meta(it));
  }
  cJSON *o = cJSON_CreateObject(); cJSON_AddItemToObject(o, "metas", metas); cJSON_AddBoolToObject(o, "hasMore", 0); cJSON_AddNumberToObject(o, "cacheMaxAge", 21600);
  char *t = cJSON_PrintUnformatted(o); cJSON_Delete(o); if (!t) return;
  *body = (unsigned char *)t; *len = strlen(t); *status = 200;
}
static void serve_meta(const char *type, const char *id, unsigned char **body, size_t *len, int *status) {
  cJSON *out = cJSON_CreateObject(); if (!out) return;
  const cJSON *it = NULL; const char *slug = ""; int series = 0, fromnew = 0;
  if (!strncmp(id, "angel:", 6)) {
    slug = id + 6;
    if (free_list()) it = free_item(slug);
    if (!it && new_list()) { it = new_item(slug); if (it) fromnew = 1; }
  }
  if (!it || (type && *type && strcmp(type, !strcmp(js_str(it, "kind", ""), "series") ? "series" : "movie"))) { cJSON_AddNullToObject(out, "meta"); }
  else {
    series = !strcmp(js_str(it, "kind", ""), "series");
    cJSON *m = NULL;
    const char *ds = js_str(it, "desc", ""), *rt = js_str(it, "rating", "");
    if (fromnew && !series) { /* a film of the New list: the list already holds every fact its title page shows (name, story, year,
        genres, rating, pictures, length), so the page is made from it with no request to the Angel API: the row's titles
        open at once on a slow line (the stream request asks the API for the trailer link) */
      m = cJSON_CreateObject(); if (!m) { cJSON_Delete(out); return; }
      cJSON_AddStringToObject(m, "id", id); cJSON_AddStringToObject(m, "type", "movie"); cJSON_AddStringToObject(m, "name", js_str(it, "name", slug));
      add_pics(m, it); add_year(m, it); add_genres(m, it); add_runtime(m, it);
      if (*rt) cJSON_AddStringToObject(m, "contentRating", rt);
      { char db[1800]; snprintf(db, sizeof db, "%s%s%s", ds, *ds ? "\n\n" : "", src_page(slug) ? "On Angel Studios for Guild members. Plays free with ads from Fawesome here." : "On Angel Studios for Guild members. Only the trailer plays here."); cJSON_AddStringToObject(m, "description", db); }
    } else {
      if (!proj_get(slug, series)) { cJSON_Delete(out); return; } /* the API didn't answer: not kept; asked again on the next visit */
      m = cJSON_CreateObject(); if (!m) { cJSON_Delete(out); return; }
      cJSON_AddStringToObject(m, "id", id); cJSON_AddStringToObject(m, "type", series ? "series" : "movie"); cJSON_AddStringToObject(m, "name", js_str(it, "name", slug));
      add_pics(m, it); add_year(m, it); add_genres(m, it);
      if (*rt) cJSON_AddStringToObject(m, "contentRating", rt); cJSON_AddStringToObject(m, "description", ds);
      if (!series) { if (g_proj.dur > 0) { char rs[32]; runtime_fmt(g_proj.dur, rs, sizeof rs); cJSON_AddStringToObject(m, "runtime", rs); } }
      else {
        cJSON *vs = cJSON_CreateArray(); const cJSON *v;
        cJSON_ArrayForEach(v, g_proj.vids) { cJSON *d = cJSON_Duplicate(v, 1); if (!d) continue; cJSON_DeleteItemFromObjectCaseSensitive(d, "u"); cJSON_AddItemToArray(vs, d); }
        cJSON_AddItemToObject(m, "videos", vs);
      }
    }
    cJSON_AddItemToObject(out, "meta", m);
    cJSON_AddNumberToObject(out, "cacheMaxAge", 21600);
  }
  char *t = cJSON_PrintUnformatted(out); cJSON_Delete(out); if (!t) return;
  *body = (unsigned char *)t; *len = strlen(t); *status = 200;
}
static void add_stream(cJSON *arr, const char *name, const char *title, const char *url) {
  cJSON *s = cJSON_CreateObject(); if (!s) return;
  cJSON_AddStringToObject(s, "name", name); cJSON_AddStringToObject(s, "title", title); cJSON_AddStringToObject(s, "url", url);
  cJSON_AddItemToArray(arr, s);
}
static void serve_stream(const char *type, const char *id, unsigned char **body, size_t *len, int *status) {
  cJSON *out = cJSON_CreateObject(); if (!out) return;
  cJSON *arr = cJSON_CreateArray(); cJSON_AddItemToObject(out, "streams", arr);
  const char *url = NULL; char fu[700] = ""; int movie = !strcmp(type, "movie"), kind = 0;
  if (!strncmp(id, "angel:", 6)) {
    const char *slug = id + 6;
    if (movie) { kind = proj_get(slug, 0); if (kind == 2) { url = g_proj.url; if (!*url) fawesome_get(slug, fu, sizeof fu); } }
    else {
      const char *c2 = strrchr(slug, ':'), *c1 = c2 ? c2 - 1 : NULL; while (c1 && c1 > slug && *c1 != ':') c1--;
      if (c1 && c1 > slug && c2 && c1 + 1 < c2) {
        char sb[96]; size_t sl = (size_t)(c1 - slug); int se = atoi(c1 + 1), en = atoi(c2 + 1);
        if (sl < sizeof sb) { memcpy(sb, slug, sl); sb[sl] = 0;
          if (proj_get(sb, 1) == 1) { const cJSON *v; cJSON_ArrayForEach(v, g_proj.vids) if ((int)js_num(v, "season", -1) == se && (int)js_num(v, "episode", -1) == en) { url = js_str(v, "u", NULL); break; } } }
      }
    }
  }
  if (url && *url) { add_stream(arr, "Angel Studios", "Free \xc2\xb7 HLS", url); fprintf(stderr, "[angel] %s: a free stream\n", id); }
  else {
    int n = 0;
    if (fu[0]) { add_stream(arr, "Fawesome", "Free with ads \xc2\xb7 HLS", fu); n++; }
    if (movie && kind == 2 && g_proj.tr[0]) { add_stream(arr, "Angel Studios", "Trailer", g_proj.tr); n++; }
    if (n) fprintf(stderr, "[angel] %s: %s\n", id, fu[0] ? "a Fawesome stream" : "a trailer");
    else fprintf(stderr, "[angel] %s: no stream\n", id);
  }
  char *t = cJSON_PrintUnformatted(out); cJSON_Delete(out); if (!t) return;
  *body = (unsigned char *)t; *len = strlen(t); *status = 200;
}

/* ---- the addon's entry ---------------------------------------------------------------------- */
static const char *const GENRES[] = { "Action", "Adventure", "Animation", "Biography", "Comedy", "Documentary", "Drama", "Family", "Fantasy", "History", "Musical", "Mystery", "Reality", "Religious", "Romance", "Sci-Fi", "Sport", "Thriller", "War", "Western", NULL };
static cJSON *catalog_def(const char *type, const char *id, const char *name, int genre) {
  cJSON *c = cJSON_CreateObject(); cJSON_AddStringToObject(c, "type", type); cJSON_AddStringToObject(c, "id", id); cJSON_AddStringToObject(c, "name", name);
  if (genre) {
    cJSON *ex = cJSON_CreateArray(), *g = cJSON_CreateObject(), *opts = cJSON_CreateArray();
    cJSON_AddStringToObject(g, "name", "genre"); for (int i = 0; GENRES[i]; i++) cJSON_AddItemToArray(opts, cJSON_CreateString(GENRES[i])); cJSON_AddItemToObject(g, "options", opts); cJSON_AddItemToArray(ex, g); cJSON_AddItemToObject(c, "extra", ex);
  }
  return c;
}
cJSON *angel_addon_entry(void) {
  cJSON *ad = cJSON_CreateObject(); if (!ad) return NULL;
  cJSON_AddStringToObject(ad, "transportUrl", ANGEL_TU);
  cJSON *m = cJSON_CreateObject(), *res = cJSON_CreateArray(), *types = cJSON_CreateArray(), *pf = cJSON_CreateArray(), *cats = cJSON_CreateArray();
  cJSON_AddStringToObject(m, "id", "org.angelstudios.free"); cJSON_AddStringToObject(m, "version", "1.1.0"); cJSON_AddStringToObject(m, "name", "Angel Studios");
  cJSON_AddStringToObject(m, "description", "Free films and series from Angel Studios, and what is new on Angel (angel.com)");
  cJSON_AddItemToArray(res, cJSON_CreateString("catalog")); cJSON_AddItemToArray(res, cJSON_CreateString("meta")); cJSON_AddItemToArray(res, cJSON_CreateString("stream")); cJSON_AddItemToObject(m, "resources", res);
  cJSON_AddItemToArray(types, cJSON_CreateString("movie")); cJSON_AddItemToArray(types, cJSON_CreateString("series")); cJSON_AddItemToObject(m, "types", types);
  cJSON_AddItemToArray(pf, cJSON_CreateString("angel:")); cJSON_AddItemToObject(m, "idPrefixes", pf);
  cJSON_AddItemToArray(cats, catalog_def("movie", "angel-tv-movies", "Angel TV", 1)); cJSON_AddItemToArray(cats, catalog_def("series", "angel-tv-series", "Angel TV", 1));
  cJSON_AddItemToArray(cats, catalog_def("movie", "angel-tv-new", "New on Angel", 0)); cJSON_AddItemToObject(m, "catalogs", cats);
  cJSON_AddItemToObject(ad, "manifest", m);
  return ad;
}

/* ---- requests -------------------------------------------------------------------------------- */
void angel_serve(const char *url, unsigned char **body, size_t *len, int *status) {
  *body = NULL; *len = 0; *status = 0;
  size_t pl = strlen(ANGEL_PRE); if (strncmp(url, ANGEL_PRE, pl)) return;
  const char *p = url + pl; char path[1200]; size_t n = strcspn(p, "?#"); if (n >= sizeof path) n = sizeof path - 1; memcpy(path, p, n); path[n] = 0;
  if (!strcmp(path, "manifest.json")) { cJSON *ad = angel_addon_entry(); const cJSON *m = js_obj(ad, "manifest"); cJSON *o = m ? cJSON_Duplicate(m, 1) : NULL; cJSON_Delete(ad); if (!o) return; char *t = cJSON_PrintUnformatted(o); cJSON_Delete(o); if (!t) return; *body = (unsigned char *)t; *len = strlen(t); *status = 200; return; }
  char *seg[5]; int ns = 0; char *q = path;
  while (ns < 5) { seg[ns++] = q; char *sl = strchr(q, '/'); if (!sl) break; *sl = 0; q = sl + 1; }
  if (ns < 3) return;
  char id[ANGEL_ID], extra[300] = "";
  pthread_mutex_lock(&mu);
  if (!strcmp(seg[0], "catalog")) {
    char cid[160]; udec(seg[2], cid, sizeof cid); strip_json(cid);
    if (ns >= 4) { udec(seg[3], extra, sizeof extra); strip_json(extra); }
    serve_catalog(seg[1], cid, extra, body, len, status);
  } else if (!strcmp(seg[0], "meta") || !strcmp(seg[0], "stream")) {
    udec(seg[2], id, sizeof id); strip_json(id);
    if (!strcmp(seg[0], "meta")) serve_meta(seg[1], id, body, len, status); else serve_stream(seg[1], id, body, len, status);
  }
  pthread_mutex_unlock(&mu);
}
