/* Which source a list points out: made-up releases, what they gave here before, and the words each row gets */
#include "core/best.h"
#include "core/p2pseen.h"
#include "core/p2p.h"
#include "core/place.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
static int bad, all; static char seen[4096]; static double line = 210;
#define OK(c, ...) do { all++; if (!(c)) { bad++; printf("FAIL %d: ", __LINE__); printf(__VA_ARGS__); puts(""); } } while (0)
static char tb[4][256]; static int tn;
const char *T(const char *en) { return en; }
const char *T1(const char *en, const char *k, const char *v) { char *o = tb[tn++ & 3], key[40]; snprintf(key, sizeof key, "{%s}", k); const char *p = strstr(en, key);
  if (!p) snprintf(o, 256, "%s", en); else snprintf(o, 256, "%.*s%s%s", (int)(p - en), en, v, p + strlen(key)); return o; }
const TvCaps *best_caps(void) { return NULL; }
double best_net_mbps(void) { return line; }
int p2p_seen(const char *u, double *m, int *s) { return p2pseen_get(seen, u + 6, 100, m, s); }
double p2p_expect(double g) { return p2pseen_expect(seen, 100, g); }
static Stream mk(char h, const char *name, const char *gb, int seeds) { Stream s; memset(&s, 0, sizeof s); s.p2p = 1; snprintf(s.url, sizeof s.url, "p2p://"); for (int i = 0; i < 40; i++) s.url[6 + i] = h; s.url[46] = '/'; s.url[47] = '0';
  snprintf(s.filename, sizeof s.filename, "%s", name); snprintf(s.title, sizeof s.title, "%s\n\xf0\x9f\x91\xa4 %d \xf0\x9f\x92\xbe %s GB", name, seeds, gb); return s; }
static void remember(const Stream *s, double mbps, int slow) { char o[4096]; p2pseen_put(seen, s->url + 6, 100, mbps, slow, o, sizeof o); strcpy(seen, o); }
int main(void) {
  TvCaps c = { 2160, 1, 1, 0, 0, 0 }; BestRate f, q, b; char v[160];
  Stream big = mk('a', "Open.Movie.2026.1080p.BluRay.x264.AC3.mkv", "14", 30), small = mk('b', "Open.Movie.2026.1080p.WEB-DL.x264.AAC.mkv", "2.5", 300),
    uhd = mk('c', "Open.Movie.2026.2160p.WEB-DL.HDR.x265.EAC3.mkv", "24", 20), thin = mk('d', "Open.Movie.2026.1080p.WEB-DL.x264.AAC.mkv", "3", 3), old = mk('e', "Open.Movie.2026.480p.WEBRip.x264.AAC.mkv", "0.7", 900);
  const Stream *l[] = { &big, &small, &uhd, &thin, &old };
  best_extremes(l, 5, 150, &c, 210, &f, &q);
  OK(f.s == &small, "the light one with many seeds is the surest"); OK(q.s == &uhd, "the 4K HDR one looks best");
  OK(f.s != &old, "never a 480p one"); OK(f.sum[0] && q.sum[0], "both with their summary");
  /* the words */
  OK(best_verdict(&small, 150, v, sizeof v) == 1, "small: %s", v); OK(best_verdict(&uhd, 150, v, sizeof v) == 3, "uhd: %s", v); OK(strstr(v, "MB/s") != NULL, "says what it needs: %s", v);
  OK(best_verdict(&thin, 150, v, sizeof v) == 3 && strstr(v, "few seeds"), "thin: %s", v); OK(best_verdict(&big, 150, v, sizeof v) == 2, "big: %s", v);
  /* many seeds on paper, slow here: no longer the surest, nor the pick */
  const Stream *two[] = { &small, &big }; Stream lie = mk('f', "Open.Movie.2026.1080p.WEB-DL.x264.EAC3.mkv", "10", 800); const Stream *tr[] = { &lie, &small };
  const Stream *p0 = best_pick(tr, 2, 150, &c, 210, &b); OK(p0 == &lie, "before: its 800 seeds win"); remember(&lie, 4, 1);
  OK(best_pick(tr, 2, 150, &c, 210, &b) == &small, "after it stopped here: the other"); best_extremes(tr, 2, 150, &c, 210, &f, &q); OK(f.s == &small, "nor the surest"); OK(q.s == &lie, "still the best looking");
  OK(best_verdict(&lie, 150, v, sizeof v) == 3 && strstr(v, "last time"), "lie: %s", v);
  remember(&big, 55, 0); OK(best_verdict(&big, 150, v, sizeof v) == 1 && strstr(v, "played well"), "big played: %s", v); best_extremes(two, 2, 150, &c, 210, &f, &q); OK(f.s == &big, "both 4 times over or near: the better looking, known good one");
  /* the picture, not its label */
  seen[0] = 0; TvCaps tv = { 2160, 1, 1, 0, 0, 0 };
  Stream good = mk('1', "Open.Movie.2026.1080p.BluRay.x264.AC3.mkv", "14", 84), tiny = mk('2', "Open.Movie.2026.2160p.WEB-DL.x265.AAC.mkv", "5", 400), ups = mk('3', "Open.Movie.2026.2160p.Upscaled.WEB-DL.x265.AAC.mkv", "12", 400),
    lite = mk('4', "Open.Movie.2026.1080p.WEB-DL.x264.EAC3.Atmos.mkv", "3", 400), real4 = mk('5', "Open.Movie.2026.2160p.WEB-DL.HDR.x265.EAC3.mkv", "20", 200), h1080 = mk('6', "Open.Movie.2026.1080p.BluRay.x265.EAC3.mkv", "8", 200);
  const Stream *o4[4][2] = { { &tiny, &good }, { &ups, &good }, { &lite, &good }, { &good, &real4 } }; const Stream *w[4] = { &good, &good, &good, &real4 };
  for (int i = 0; i < 4; i++) { const Stream *p = best_pick(o4[i], 2, 150, &tv, 210, &b); OK(p == w[i], "picture %d: %s", i, p ? p->filename : "-"); best_extremes(o4[i], 2, 150, &tv, 210, &f, &q); OK(q.s == w[i], "best quality %d: %s", i, q.s ? q.s->filename : "-"); }
  OK(best_rate(&h1080, &tv, 210, 150, &b) && best_rate(&good, &tv, 210, 150, &f) && fabs(b.q - f.q) < 12, "8 GB of HEVC is about 14 GB of H.264: %.0f %.0f", b.q, f.q);
  /* beside the one playing: the 13 GB 1080p that stops, and a 30 GB 4K, an HEVC of half its size, a small one, a worse 4K */
  { Stream own = mk('7', "Open.Movie.2026.1080p.BluRay.x264.AC3.mkv", "13.2", 3321), huge = mk('8', "Open.Movie.2026.2160p.WEB-DL.HDR.x265.AC3.mkv", "30.3", 122), half = mk('9', "Open.Movie.2026.1080p.BluRay.x265.EAC3.mkv", "6", 300), poor = mk('a', "Open.Movie.2026.2160p.WEB-DL.x265.AAC.mkv", "4", 500);
    const Stream *k[3], *a4[] = { &own, &huge, &half, &poor, &small }, *few[] = { &own, &huge }; seen[0] = 0;
    best_beside(a4, 5, 150, &tv, 210, &own, 0, k); OK(k[0] != &own && k[1] != &own && k[2] != &own, "never the one playing"); OK(k[0] != &poor && k[2] != &poor && k[0] != &small, "no worse picture over it"); OK(k[0] == &huge || k[2] == &huge, "playing well: the real 4K is offered");
    OK((!k[0] || (k[0] != k[1] && k[0] != k[2])) && (!k[1] || k[1] != k[2]), "each once");
    best_beside(a4, 5, 150, &tv, 210, &own, 1, k); OK(k[0] != &huge && k[1] != &huge && k[2] != &huge, "stopping: nothing heavier"); OK(k[1] != NULL && k[1] != &own, "but a lighter one"); OK(k[0] != &poor && k[0] != &small && k[2] != &poor, "never called better");
    best_beside(few, 2, 150, &tv, 210, &own, 1, k); OK(!k[0] && !k[1] && !k[2], "nothing lighter: nothing offered"); best_beside(few, 2, 150, &tv, 210, NULL, 0, k); OK(k[0] != NULL, "nothing playing: as Play's"); best_beside(few, 0, 150, &tv, 210, &own, 1, k); OK(!k[0] && !k[1] && !k[2], "no list");
    Stream dir = own; dir.p2p = 0; snprintf(dir.url, sizeof dir.url, "https://example.org/a.mkv"); const Stream *wd[] = { &own, &huge, &dir }; best_beside(wd, 3, 150, &tv, 210, &own, 1, k); OK(k[0] == &dir || k[1] == &dir, "a direct copy is offered while the torrent stops"); }
  /* never played here: what the last ones gave counts, not its seeds alone */
  { seen[0] = 0; Stream x = mk('b', "Open.Movie.2026.2160p.WEB-DL.x265.AAC.mkv", "9.6", 110), lt = mk('c', "Open.Movie.2026.1080p.WEB-DL.x264.AAC.mkv", "2.5", 110), hv = mk('d', "Open.Movie.2026.2160p.WEB-DL.HDR.x265.AC3.mkv", "30.3", 122), s1 = mk('e', "x", "13", 3000), s2 = mk('f', "x", "9", 200), dead = mk('0', "x", "9", 200);
    OK(best_verdict(&x, 152, v, sizeof v) == 1, "its listing alone: %s", v); remember(&dead, 0.3, 1); OK(best_verdict(&x, 152, v, sizeof v) == 1, "a dead one says nothing of it: %s", v);
    remember(&s1, 9, 1); remember(&s2, 6.6, 1); OK(best_verdict(&x, 152, v, sizeof v) > 1, "two that stopped: %s", v); OK(best_verdict(&hv, 152, v, sizeof v) == 3, "the heavy one: %s", v); OK(best_verdict(&lt, 152, v, sizeof v) == 1, "the light one still: %s", v);
    const Stream *g3[] = { &hv, &x, &lt }; OK(best_pick(g3, 3, 152, &tv, 210, &b) != &hv, "the heavy one is not the best for this TV: %s", b.sum); best_extremes(g3, 3, 152, &tv, 210, &f, &q); OK(f.s == &lt, "the light one is the surest: %s", f.sum);
    for (int i = 0; i < 4; i++) { Stream ok = mk((char)('1' + i), "x", "9", 200); remember(&ok, 60, 0); } OK(best_verdict(&x, 152, v, sizeof v) == 1, "good evenings again: %s", v);
    OK(p2pseen_expect("", 100, 30) == 30 && p2pseen_expect(NULL, 100, 30) == 30 && p2pseen_expect("rubbish;:", 100, 30) == 30 && p2pseen_expect(seen, 100, 3) == 3, "nothing known, or a smaller guess: the guess");
    OK(p2pseen_expect(seen, 100 + P2PSEEN_DAYS + 1, 30) == 30, "old ones forgotten"); seen[0] = 0; }
  /* 13.5 GB and 90 seeds, never played, after two that stopped: on a 210 Mbps line it is not "too heavy for your internet speed" */
  { seen[0] = 0; Stream mid = mk('b', "Open.Movie.2026.1080p.BluRay.x264.AC3.mkv", "13.5", 90), s1 = mk('1', "x", "9", 200), s2 = mk('2', "y", "9", 200), s3 = mk('3', "z", "3", 200), huge = mk('c', "Open.Movie.2026.2160p.WEB-DL.x265.AC3.mkv", "60", 900); BestFacts w;
    remember(&s1, 7.3, 1); remember(&s2, 9.5, 1); remember(&s3, 45.9, 0); memset(&w, 0, sizeof w); best_facts(&mid, &tv, 210, 151, &w); OK(!w.warn[0], "no blame on the line: %s", w.warn); OK(best_verdict(&mid, 151, v, sizeof v) == 2, "just enough, not red: %s", v);
    memset(&w, 0, sizeof w); best_facts(&mid, &tv, 15, 151, &w); OK(strstr(w.warn, "Too heavy") != NULL, "a slow line is still said: %s", w.warn);
    memset(&w, 0, sizeof w); best_facts(&huge, &tv, 210, 151, &w); OK(!w.warn[0] && best_verdict(&huge, 151, v, sizeof v) == 3, "60 GB: its people's fault, in its own words: %s", v); seen[0] = 0; }
  /* two 4Ks alike: the one with people is the best quality; a clearly better picture still wins with few */
  { Stream few8 = mk('a', "Open.Movie.2026.2160p.WEB-DL.x265.Hindi.English.mkv", "30.9", 8), many = mk('b', "Open.Movie.2026.2160p.HEVC.AC3.mkv", "30.3", 989), low = mk('c', "Open.Movie.2026.1080p.WEB-DL.x264.AC3.mkv", "3", 900);
    const Stream *o[3][3] = { { &few8, &many, &low }, { &many, &low, &few8 }, { &low, &few8, &many } };
    for (int i = 0; i < 3; i++) { best_extremes(o[i], 3, 151, &tv, 210, &f, &q); OK(q.s == &many, "alike, order %d: %s", i, q.s ? q.s->filename : "-"); }
    const Stream *t2[] = { &low, &few8 }; best_extremes(t2, 2, 151, &tv, 210, &f, &q); OK(q.s == &few8, "the 4K over a small 1080p"); }
  /* a debrid file has no verdict; nothing at all: nothing */
  Stream d = mk('0', "Open.Movie.2026.1080p.mkv", "14", 30); d.p2p = 0; snprintf(d.url, sizeof d.url, "https://example.org/a.mkv"); OK(best_verdict(&d, 150, v, sizeof v) == 0 && !v[0], "direct");
  best_extremes(l, 0, 150, &c, 210, &f, &q); OK(!f.s && !q.s, "empty list");
  /* the place a film is owed: asked for 32:12, refused, running from its start */
  OK(place_owed_at(1932, 1932, 29) == 1932, "29 s in: 32:12 still"); OK(place_owed_at(1932, 1957, 54) == 1932, "a second try by hand refused too: the same place"); OK(place_owed_at(1932, 0, 29) == 0, "not refused"); OK(place_owed_at(1932, 1932, 1932) == 0 && place_owed_at(1932, 1932, 1910) == 0, "it is there");
  OK(place_owed_at(1932, 1932, 601) == 0, "ten minutes seen from the start: that is the place"); OK(place_owed_at(0, 500, 20) == 0 && place_owed_at(12, 12, 1) == 0, "nothing was owed");
  /* the kept list */
  char a[4096], o[4096]; double m = 0; int s = 0; a[0] = 0;
  p2pseen_put("", "AAAAAAAAAAAAbbbb", 100, 12.34, 1, a, sizeof a); OK(!strcmp(a, "aaaaaaaaaaaa:100:12.3:s"), "%s", a);
  p2pseen_put(a, "bbbbbbbbbbbbcccc", 101, 50, 0, o, sizeof o); OK(p2pseen_get(o, "aaaaaaaaaaaaffff", 101, &m, &s) && m > 12.2 && m < 12.4 && s == 1, "kept"); OK(p2pseen_get(o, "bbbbbbbbbbbb", 101, &m, &s) && !s, "new");
  p2pseen_put(o, "aaaaaaaaaaaa", 102, 30, 0, a, sizeof a); OK(p2pseen_get(a, "aaaaaaaaaaaa", 102, &m, &s) && m == 30 && !s, "replaced"); OK(strstr(strstr(a, "aaaaaaaaaaaa") + 1, "aaaaaaaaaaaa") == NULL, "once");
  OK(!p2pseen_get(a, "aaaaaaaaaaaa", 102 + P2PSEEN_DAYS + 1, &m, &s), "forgotten after a while"); OK(!p2pseen_get(a, "zz", 102, &m, &s) && !p2pseen_get("rubbish;;:::;", "aaaaaaaaaaaa", 1, &m, &s) && !p2pseen_get(NULL, "aaaaaaaaaaaa", 1, &m, &s), "bad input");
  a[0] = 0; for (int i = 0; i < 200; i++) { char h[16]; snprintf(h, sizeof h, "%012x", i); p2pseen_put(a, h, 100, 10, 0, o, sizeof o); strcpy(a, o); } int n = 1; for (char *p = a; *p; p++) n += *p == ';'; OK(n == P2PSEEN_MAX, "%d kept", n); OK(p2pseen_get(a, "0000000000c7", 100, &m, &s), "the newest stays");
  char t[40]; p2pseen_put(a, "0000000000c8", 100, 10, 0, t, sizeof t); OK(strlen(t) < sizeof t && p2pseen_get(t, "0000000000c8", 100, &m, &s), "a short buffer: whole entries only: %s", t);
  printf("%d checks, %d failed\n", all, bad); return bad != 0; }
