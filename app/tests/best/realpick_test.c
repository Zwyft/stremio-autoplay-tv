/* A real Torrentio answer run through the scoring with a given TV's caps (pure C, runs on the TV too).
   realpick_test <torrentio.json> "<caps like SB_TVCAPS>" <mbps> [n]
   Prints the pick and the next best streams (out ones are left out). */
#include "core/best.h"
#include "cJSON.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char tbuf[4][256]; static int tn;
const char *T(const char *en) { return en; }
const char *T1(const char *en, const char *k, const char *v) { (void)k; (void)v; snprintf(tbuf[tn++ & 3], 256, "%s", en); return tbuf[tn & 3]; }
const char *T2(const char *en, const char *k1, const char *v1, const char *k2, const char *v2) { (void)k1; (void)v1; (void)k2; (void)v2; return en; }
const TvCaps *best_caps(void) { return NULL; }
double best_net_mbps(void) { return 0; }

static const char *jstr(const cJSON *o, const char *k) { const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k); return cJSON_IsString(v) ? v->valuestring : NULL; }
static int gi(const char *caps, const char *key) { char k[40]; snprintf(k, sizeof k, ",%s=", key); const char *p = strstr(caps, k); if (!p) return 0; return atoi(p + strlen(k)); }

int main(int argc, char **argv) {
  if (argc < 4) { fprintf(stderr, "usage: realpick_test file.json caps mbps [n]\n"); return 2; }
  FILE *f = fopen(argv[1], "rb"); if (!f) { fprintf(stderr, "cannot open %s\n", argv[1]); return 2; }
  fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET); char *txt = malloc((size_t)sz + 1); txt[fread(txt, 1, (size_t)sz, f)] = 0; fclose(f);
  cJSON *j = cJSON_Parse(txt); free(txt); if (!j) { fprintf(stderr, "bad json\n"); return 2; }
  const char *caps = argv[2]; double mbps = atof(argv[3]); int show = argc > 4 ? atoi(argv[4]) : 6;
  char cs[512]; snprintf(cs, sizeof cs, ",%s,", caps);
  TvCaps c; memset(&c, 0, sizeof c);
  c.maxRes = gi(cs, "maxRes"); c.hdr = gi(cs, "hdr"); c.dv = gi(cs, "dv"); c.av1 = gi(cs, "av1"); c.dts = gi(cs, "dts"); c.truehd = gi(cs, "truehd");
  c.vcodecs = gi(cs, "vcodecs"); c.acodecs = gi(cs, "acodecs"); c.ramMb = gi(cs, "ramMb"); c.lowRam = gi(cs, "lowRam"); c.cores = gi(cs, "cores");
  const cJSON *arr = cJSON_GetObjectItemCaseSensitive(j, "streams"), *s; int n = arr ? cJSON_GetArraySize(arr) : 0;
  Stream *all = calloc((size_t)n + 1, sizeof *all); int m = 0;
  cJSON_ArrayForEach(s, arr) {
    Stream *o = &all[m]; const char *url = jstr(s, "url"), *ih = jstr(s, "infoHash");
    if (url) snprintf(o->url, sizeof o->url, "%s", url); else if (ih) { snprintf(o->url, sizeof o->url, "p2p://%s/0?", ih); o->p2p = 1; } else continue;
    snprintf(o->addon, sizeof o->addon, "Torrentio"); snprintf(o->name, sizeof o->name, "%s", jstr(s, "name") ? jstr(s, "name") : "");
    const char *t = jstr(s, "title"); snprintf(o->title, sizeof o->title, "%s", t ? t : "");
    const cJSON *bh = cJSON_GetObjectItemCaseSensitive(s, "behaviorHints"); const char *fn = bh ? jstr(bh, "filename") : NULL;
    snprintf(o->filename, sizeof o->filename, "%s", fn ? fn : "");
    m++; }
  best_set_langs("eng", "");
  const Stream **l = malloc((size_t)m * sizeof *l); for (int i = 0; i < m; i++) l[i] = &all[i];
  BestRate br; const Stream *b = best_pick(l, m, 142, &c, mbps, &br);
  char info[2048] = ""; if (b) best_stream_info(b, info, sizeof info);
  printf("caps: maxRes=%d hdr=%d dv=%d lowRam=%d ramMb=%d vcodecs=%d acodecs=%d mbps=%.0f | %d streams\n", c.maxRes, c.hdr, c.dv, c.lowRam, c.ramMb, c.vcodecs, c.acodecs, mbps, m);
  printf("PICK: %s\n      %s\n", b ? br.sum : "(none)", info);
  BestRate *rs = malloc((size_t)(m + 1) * sizeof *rs); int k = 0; int *idx = malloc((size_t)(m + 1) * sizeof *idx);
  for (int i = 0; i < m; i++) { BestRate r; if (best_rate(&all[i], &c, mbps, 142, &r)) { rs[k] = r; idx[k] = i; k++; } }
  for (int i = 0; i < k; i++) for (int q = i + 1; q < k; q++) if (rs[q].sc > rs[i].sc) { BestRate tr = rs[i]; rs[i] = rs[q]; rs[q] = tr; int ti = idx[i]; idx[i] = idx[q]; idx[q] = ti; }
  for (int i = 0; i < k && i < show; i++) printf("%d. [%.1f] %s | %s\n", i + 1, rs[i].sc, rs[i].sum, rs[i].s->filename[0] ? rs[i].s->filename : rs[i].s->title);
  printf("(scored %d of %d: the rest are left out by the TV's rules)\n", k, m);
  cJSON_Delete(j); free(all); free(l); free(rs); free(idx); return 0;
}
