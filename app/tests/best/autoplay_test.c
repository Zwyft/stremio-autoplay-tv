/* The autoplay rules, on made-up streams:
   - camera copies, telesyncs, fakes and junk are never picked;
   - copies with subtitles burned into the picture (hardcoded, HC, ESub...) are never picked;
   - a 1080p SDR low-RAM TV gets the best 1080p SDR copy: HDR is scored down, 4K skipped, heavy remuxes skipped,
     formats the box cannot decode skipped;
   - a 4K HDR TV gets the best 4K HDR copy (Dolby Vision when it has DV, HDR10+ base allowed);
   - healthy sources (seeds) beat thin ones of the same picture.
   Build: gcc -std=c11 -D_GNU_SOURCE -DSB_BEST_PURE -I src -I third_party/cjson tests/best/autoplay_test.c src/core/best.c third_party/cjson/cJSON.c -lm */
#include "core/best.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const char *T(const char *en) { return en; }
const char *T1(const char *en, const char *k, const char *v) { (void)k; (void)v; return en; }
const TvCaps *best_caps(void) { return NULL; }
double best_net_mbps(void) { return 0; }

static int fails, checks;
static void ok(int cond, const char *what) { checks++; if (!cond) { fails++; printf("FAIL: %s\n", what); } else printf("ok: %s\n", what); }

/* Torrentio's shape: name "Torrentio\n1080p", title = file line, then seeds and size with emoji */
static Stream mk(const char *tag, const char *file, int seeds, double gb, int p2p, double mbps_hint) {
  Stream s; memset(&s, 0, sizeof s);
  snprintf(s.addon, sizeof s.addon, "Torrentio");
  snprintf(s.name, sizeof s.name, "Torrentio\n%s", tag ? tag : "");
  snprintf(s.filename, sizeof s.filename, "%s", file ? file : "");
  snprintf(s.title, sizeof s.title, "%s\n\xf0\x9f\x91\xa4 %d \xf0\x9f\x92\xbe %.2f GB \xe2\x9a\x99\xc3\xaf\xb8\x8f", file, seeds, gb);
  snprintf(s.url, sizeof s.url, "%s", p2p ? "p2p://0123456789abcdef/0?" : "https://example.invalid/f.mkv");
  s.p2p = p2p; s.size = gb * 1073741824.0; (void)mbps_hint;
  return s;
}

static double g_mbps; /* the line speed the pick sees (0 = not measured yet) */
static const Stream *pick(Stream *arr, int n, const TvCaps *c, BestRate *out) {
  const Stream **l = malloc((size_t)n * sizeof *l); for (int i = 0; i < n; i++) l[i] = &arr[i];
  BestRate tmp; const Stream *b = best_pick(l, n, 110, c, g_mbps, out ? out : &tmp);
  free(l); return b;
}
static int is(const Stream *b, const Stream *arr, int i) { return b && b == &arr[i]; }
static int kb(const Stream *b, const Stream *arr) { return b ? (int)(b - arr) : -1; }

/* the TCL G10: 32-bit, 1.8 GB RAM, 1080p SDR panel (its 4K panel mode is capped: lowRam) */
static TvCaps tv1080(void) {
  TvCaps c; memset(&c, 0, sizeof c);
  c.maxRes = 1080; c.hdr = 0; c.dv = 0; c.av1 = 0; c.dts = 1; c.truehd = 1;
  c.vcodecs = SB_VC_H264 | SB_VC_HEVC | SB_VC_HEVC10 | SB_VC_VP9; c.acodecs = SB_AC_AAC | SB_AC_AC3 | SB_AC_EAC3 | SB_AC_DTS | SB_AC_TRUEHD;
  c.ramMb = 1864; c.lowRam = 1; c.cores = 4; c.activeRes = 1080; c.panelRes = 2160;
  return c;
}
/* the newer TV at the other house: 64-bit, 4 GB RAM, 4K HDR + Dolby Vision + Atmos */
static TvCaps tv4k(void) {
  TvCaps c; memset(&c, 0, sizeof c);
  c.maxRes = 2160; c.hdr = 1; c.dv = 1; c.av1 = 1; c.dts = 1; c.truehd = 1;
  c.vcodecs = SB_VC_H264 | SB_VC_HEVC | SB_VC_HEVC10 | SB_VC_VP9 | SB_VC_AV1; c.acodecs = SB_AC_AAC | SB_AC_AC3 | SB_AC_EAC3 | SB_AC_ATMOS | SB_AC_DTS | SB_AC_TRUEHD;
  c.ramMb = 4096; c.lowRam = 0; c.cores = 8; c.activeRes = 2160; c.panelRes = 2160;
  return c;
}

int main(void) {
  best_set_langs("eng", "");
  TvCaps a = tv1080(), b = tv4k();
  BestRate r;

  /* ---- 1. 1080p SDR TV ---- */
  {
    Stream s[16]; int n = 0;
    s[n++] = mk("1080p", "Movie.2024.1080p.WEB-DL.x264.AAC-RELEASE", 300, 5.0, 1, 0);        /* 0: the SDR 1080p copy: expect this */
    s[n++] = mk("1080p HDR", "Movie.2024.1080p.WEB-DL.HDR10.x265.10bit-RELEASE", 500, 4.0, 1, 0); /* 1: HDR on an SDR TV: scored down */
    s[n++] = mk("1080p DV", "Movie.2024.1080p.WEB-DL.DV.x265.10bit-RELEASE", 500, 4.0, 1, 0);   /* 2: DV with no HDR base: skipped */
    s[n++] = mk("1080p", "Movie.2024.1080p.BluRay.REMUX.AVC.DTS-HD.MA.5.1-REMUX", 200, 22.0, 1, 0); /* 3: ~26 Mbps: too heavy for 1.8 GB */
    s[n++] = mk("4k HDR", "Movie.2024.2160p.WEB-DL.HDR10.x265-RELEASE", 500, 15.0, 1, 0);       /* 4: above the TV's panel */
    s[n++] = mk("1080p CAM", "Movie.2024.1080p.HDCAM.x264-BAD", 500, 2.0, 1, 0);                 /* 5: camera */
    s[n++] = mk("1080p", "Movie.2024.1080p.HDTS.x264-BAD", 500, 2.0, 1, 0);                      /* 6: telesync */
    s[n++] = mk("1080p", "Movie.2024.1080p.TeleSync.x264-BAD", 500, 2.0, 1, 0);                  /* 7: telesync */
    s[n++] = mk("1080p", "Movie.2024.1080p.WEB-DL.x264.HC-RELEASE", 500, 4.0, 1, 0);             /* 8: hardcoded subs */
    s[n++] = mk("1080p", "Movie.2024.1080p.WEB-DL.x264.Hardcoded-RELEASE", 500, 4.0, 1, 0);      /* 9: hardcoded subs */
    s[n++] = mk("1080p", "Movie.2024.1080p.WEB-DL.x264.ESub-RELEASE", 500, 4.0, 1, 0);           /* 10: hardcoded subs */
    s[n++] = mk("1080p", "Movie.2024.1080p.WEB-DL.x264.KORSUB-RELEASE", 500, 4.0, 1, 0);         /* 11: hardcoded subs */
    s[n++] = mk("1080p", "Movie.2024.1080p.WEB-DL.AV1-RELEASE", 400, 5.0, 1, 0);                 /* 12: AV1: no decoder on this box */
    s[n++] = mk("720p", "Movie.2024.720p.WEB-DL.x264-RELEASE", 600, 2.0, 1, 0);                  /* 13: lower picture */
    s[n++] = mk("1080p", "Movie.2024.1080p.WEB-DL.x264.1xbet.fake-RELEASE", 600, 4.0, 1, 0);     /* 14: junk */
    s[n++] = mk("1080p", "Movie.2024.1080p.WEB-DL.x264.AAC-OTHER", 250, 4.5, 1, 0);              /* 15: another good SDR copy */
    const Stream *w = pick(s, n, &a, &r);
    double sc0 = r.sc;
    ok(is(w, s, 0), "1080p SDR TV: picks the healthy 1080p SDR x264 copy");
    ok(kb(pick(s, n, &a, NULL), s) == 0, "1080p SDR TV: the same pick again");
    /* each bad stream is left out on its own */
    Stream t[2];
    t[0] = s[5]; ok(0 == best_rate(&t[0], &a, 0, 110, &r), "CAM is left out");
    t[0] = s[6]; ok(0 == best_rate(&t[0], &a, 0, 110, &r), "HDTS is left out");
    t[0] = s[7]; ok(0 == best_rate(&t[0], &a, 0, 110, &r), "TeleSync is left out");
    t[0] = s[8]; ok(0 == best_rate(&t[0], &a, 0, 110, &r), "HC (hardcoded) is left out");
    t[0] = s[9]; ok(0 == best_rate(&t[0], &a, 0, 110, &r), "Hardcoded is left out");
    t[0] = s[10]; ok(0 == best_rate(&t[0], &a, 0, 110, &r), "ESub is left out");
    t[0] = s[11]; ok(0 == best_rate(&t[0], &a, 0, 110, &r), "KORSUB is left out");
    t[0] = s[12]; ok(0 == best_rate(&t[0], &a, 0, 110, &r), "AV1 is left out (no AV1 decoder)");
    t[0] = s[3]; ok(0 == best_rate(&t[0], &a, 0, 110, &r), "22 GB 1080p remux is left out (too heavy for 1.8 GB)");
    t[0] = s[4]; ok(0 == best_rate(&t[0], &a, 0, 110, &r), "2160p is left out on a 1080p TV");
    t[0] = s[2]; ok(0 == best_rate(&t[0], &a, 0, 110, &r), "DV-only copy is left out on a non-DV TV");
    t[0] = s[14]; ok(0 == best_rate(&t[0], &a, 0, 110, &r), "junk (1xbet/fake) is left out");
    /* HDR copy is allowed but scored below the SDR one: with only the HDR copy it is still picked */
    t[0] = s[1]; BestRate rh; int okr = best_rate(&t[0], &a, 0, 110, &rh); ok(okr && rh.sc < sc0, "HDR copy on an SDR TV scores below the SDR copy");
    /* soft-subtitle copies are fine */
    t[0] = mk("1080p", "Movie.2024.1080p.WEB-DL.x264.ENG.SRT-RELEASE", 300, 5.0, 1, 0); ok(best_rate(&t[0], &a, 0, 110, &r) != 0, "soft English subtitles are fine");
    t[0] = mk("1080p", "Movie.2024.1080p.WEB-DL.x265.10bit-RELEASE", 300, 3.0, 1, 0); ok(best_rate(&t[0], &a, 0, 110, &r) != 0, "HEVC 10-bit is fine when the box decodes it");
  }

  /* ---- 2. 32-bit TV with no HEVC decoder at all ---- */
  {
    TvCaps c = a; c.vcodecs = SB_VC_H264 | SB_VC_VP9; c.av1 = 0;
    Stream s[4]; int n = 0;
    s[n++] = mk("1080p", "Movie.2024.1080p.WEB-DL.x265.10bit-RELEASE", 500, 4.0, 1, 0);
    s[n++] = mk("1080p", "Movie.2024.1080p.WEB-DL.x265-RELEASE", 500, 4.0, 1, 0);
    s[n++] = mk("1080p", "Movie.2024.1080p.WEB-DL.x264-RELEASE", 200, 5.0, 1, 0);
    BestRate r2; ok(best_rate(&s[0], &c, 0, 110, &r2) == 0, "HEVC 10-bit is skipped when the box has no HEVC 10-bit decoder");
    ok(best_rate(&s[1], &c, 0, 110, &r2) == 0, "HEVC 8-bit is skipped when the box has no HEVC decoder");
    ok(is(pick(s, n, &c, NULL), s, 2), "the H.264 copy is picked");
  }

  /* ---- 3. 4K HDR / Dolby Vision TV (fast line: 300 Mbps) ---- */
  {
    g_mbps = 300;
    Stream s[8]; int n = 0;
    s[n++] = mk("4k DV HDR", "Movie.2024.2160p.BluRay.REMUX.DV.HDR10.HEVC.TrueHD.7.1.Atmos-REMUX", 150, 60.0, 1, 0); /* 0: expect this */
    s[n++] = mk("4k HDR", "Movie.2024.2160p.WEB-DL.HDR10.x265.10bit-RELEASE", 800, 15.0, 1, 0);   /* 1 */
    s[n++] = mk("4k HDR", "Movie.2024.2160p.WEB-DL.HDR10.AV1-RELEASE", 500, 18.0, 1, 0);         /* 2: AV1: supported */
    s[n++] = mk("4k HDR", "Movie.2024.2160p.BluRay.REMUX.HDR10.HEVC-REMUX", 300, 95.0, 1, 0);    /* 3: ~118 Mbps: too heavy */
    s[n++] = mk("1080p", "Movie.2024.1080p.WEB-DL.x264-RELEASE", 900, 5.0, 1, 0);                /* 4: lower picture */
    s[n++] = mk("4k DV", "Movie.2024.2160p.WEB-DL.DV.x265.10bit-RELEASE", 300, 16.0, 1, 0);      /* 5: DV-only: fine on a DV TV */
    s[n++] = mk("4k HDR", "Movie.2024.2160p.WEB-DL.HDR10.x265.10bit.HC-RELEASE", 800, 15.0, 1, 0); /* 6: hardcoded: skipped */
    const Stream *w = pick(s, n, &b, &r);
    printf("(4K pick: index %d, %s)\n", kb(w, s), w ? r.sum : "-");
    ok(is(w, s, 0), "4K HDR/DV TV: picks the 4K DV HDR10 remux");
    BestRate rr;
    ok(0 == best_rate(&s[3], &b, 0, 110, &rr), "4K 95 GB remux is left out (too heavy)");
    ok(0 == best_rate(&s[6], &b, 0, 110, &rr), "4K hardcoded copy is left out");
    ok(best_rate(&s[2], &b, 0, 110, &rr) != 0, "AV1 is fine on a TV with an AV1 decoder");
    ok(best_rate(&s[5], &b, 0, 110, &rr) != 0, "DV-only copy is fine on a DV TV");
    /* a 4K TV with no Dolby Vision */
    TvCaps nodv = b; nodv.dv = 0;
    ok(0 == best_rate(&s[5], &nodv, 0, 110, &rr), "DV-only copy is skipped on a TV without Dolby Vision");
    /* 1080p SDR vs 4K HDR: the 4K copy is higher in its tier, whatever the score gap */
    Stream t[2]; t[0] = mk("1080p", "Movie.2024.1080p.BluRay.REMUX.AVC-REMUX", 900, 8.0, 1, 0); t[1] = mk("4k HDR", "Movie.2024.2160p.WEB-DL.HDR10.x265.10bit-RELEASE", 100, 12.0, 1, 0);
    ok(is(pick(t, 2, &b, NULL), t, 1), "4K HDR copy is taken over a 1080p SDR one on a 4K HDR TV");
    ok(is(pick(t, 2, &a, NULL), t, 0), "on the 1080p TV the same list gives the 1080p copy");
    g_mbps = 0;
  }

  /* ---- 4. healthy sources first, same picture ---- */
  {
    Stream s[3]; int n = 0;
    s[n++] = mk("1080p", "Movie.2024.1080p.WEB-DL.x264-RELEASE", 10, 5.0, 1, 0);   /* 0: thin swarm */
    s[n++] = mk("1080p", "Movie.2024.1080p.WEB-DL.x264-RELEASE", 500, 5.0, 1, 0);  /* 1: healthy: expect this */
    s[n++] = mk("1080p", "Movie.2024.1080p.WEB-DL.x264-RELEASE", 2, 5.0, 1, 0);    /* 2: under 8 seeds: left out */
    BestRate rr; ok(best_rate(&s[2], &a, 0, 110, &rr) == 0, "torrent with under 8 seeds is left out");
    ok(is(pick(s, n, &a, NULL), s, 1), "the healthy swarm wins for the same picture");
  }

  /* ---- 5. heaviest that fits: 1080p TV takes the 8 GB copy, not the 14 GB one ---- */
  {
    Stream s[2];
    s[0] = mk("1080p", "Movie.2024.1080p.BluRay.x264-RELEASE", 400, 14.0, 1, 0);  /* ~17.4 Mbps: too heavy */
    s[1] = mk("1080p", "Movie.2024.1080p.WEB-DL.x264-RELEASE", 400, 8.0, 1, 0);   /* ~9.9 Mbps: fits */
    ok(is(pick(s, 2, &a, NULL), s, 1), "1080p TV: 8 GB copy picked, 14 GB copy left out");
    BestRate rr; ok(best_rate(&s[0], &a, 0, 110, &rr) == 0, "14 GB 1080p copy is left out on the 1.8 GB TV");
  }

  /* ---- 6. English only: a release that names English alone beats a multi-audio one at the same picture ---- */
  {
    Stream s[3]; int n = 0;
    s[n++] = mk("1080p", "Movie.2024.1080p.WEB-DL.x264.ITA.ENG.AC3-RELEASE", 300, 5.0, 1, 0);   /* 0: Italian + English */
    s[n++] = mk("1080p", "Movie.2024.1080p.WEB-DL.x264.ENG.AC3-RELEASE", 300, 5.0, 1, 0);       /* 1: English only: expect this */
    s[n++] = mk("1080p", "Movie.2024.1080p.WEB-DL.x264.ITA.AC3-RELEASE", 900, 5.0, 1, 0);       /* 2: Italian only */
    BestRate rr; ok(best_rate(&s[2], &a, 0, 110, &rr) != 0, "Italian-only copy is still listed (soft preference)");
    ok(is(pick(s, n, &a, NULL), s, 1), "English-only release wins over a multi-audio one for the same picture");
  }

  printf("\n%d checks, %d failed\n", checks, fails);
  return fails ? 1 : 0;
}
