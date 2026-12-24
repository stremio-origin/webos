#include <assert.h>
#include "screens/streams.c"

double app_now(void) { return 1; }
const char *T(const char *s) { return s; }
const char *T1(const char *s, const char *k, const char *v) { (void)k; (void)v; return s; }
const TvCaps *best_caps(void) { static const TvCaps c = { 2160, 1, 1, 1, 0, 0 }; return &c; }
double best_net_mbps(void) { return 100; }
int best_on(void) { return 0; }
const char *store_get(const char *k, const char *def) { (void)k; return def; }
void best_caps_probe(void (*cb)(const TvCaps *, void *), void *ud) { (void)cb; (void)ud; }
int best_dur(const cJSON *meta, const char *type) { return 0; }
cJSON *sb_meta_cached(const char *type, const char *id) { return NULL; }
void sb_stream_info(const Stream *s, char *out, size_t cap) {
  snprintf(out, cap, "%s %s %s", s->name, s->title, s->filename);
}

int main(void) {
  Stream *rows = calloc(1600, sizeof *rows);
  assert(rows);
  for (int i = 0; i < 1600; i++) {
    strcpy(rows[i].name, i < 1400 ? "Torrentio 4K" : "1080p");
    rows[i].size = i;
  }
  strcpy(rows[1598].name, "720p");
  strcpy(rows[1599].name, "Other");
  S.asked = 2; S.filter = -1; S.open = 1;
  add(rows, 1600, 1, "Torrentio", 0);
  /* a stream suggested without the automatic pick: first of all, under the focus */
  assert(S.n == STORE_MAX - PER_ALL + (S.best != NULL) && S.choices == 4);
  add(rows, 50, 2, "Other", 0);
  assert(S.total == STORE_MAX && S.n == STORE_MAX + (S.best != NULL) && S.itemGroup[40 + (S.best != NULL)] == 2);
  chip_act(1, 0);
  assert(S.n == 960);
  assert(next_quality(1) == Q_4K);
  quality_act(Q_4K, 0);
  assert(next_quality(1) == Q_1080 && next_quality(-1) == Q_ALL);
  quality_act(Q_1080, 0);
  assert(S.n == 198 && S.idx == 0);
  for (int i = 0; i < S.n; i++) assert(S.items[i]->size == 1400 + i);
  quality_act(Q_720, 0);
  assert(S.n == 1 && S.items[0]->size == 1598);
  quality_act(Q_UNKNOWN, 0);
  assert(S.n == 1 && S.items[0]->size == 1599);
  groups_clear(); assert(!S.best); free(rows);

  /* the suggestion with "Play the best stream automatically" off: row 0, before the last one used, and the focus on it */
  memset(&S, 0, sizeof S); S.open = 1; S.filter = -1; S.asked = 2; strcpy(S.type, "movie");
  Stream last = { 0 }, a[2] = { 0 }, b[1] = { 0 };
  strcpy(last.name, "Resume last stream"); strcpy(last.url, "https://x/last"); add(&last, 1, 0, "Last used", 1);
  assert(S.n == 1 && S.kind[0] == R_RESUME && S.idx == 0);
  strcpy(a[0].name, "Addon 720p"); strcpy(a[0].url, "https://x/a0"); strcpy(a[0].title, "Film 2020 720p WEB-DL x264 1.5 GB");
  strcpy(a[1].name, "Addon 480p"); strcpy(a[1].url, "https://x/a1"); strcpy(a[1].title, "Film 2020 480p WEB x264 700 MB");
  add(a, 2, 1, "A", 0);
  assert(S.kind[0] == R_BEST && S.items[0]->url[10] == 'a' && !strcmp(S.items[0]->url, "https://x/a0") && S.kind[1] == R_RESUME && S.idx == 0);
  strcpy(b[0].name, "Addon 1080p"); strcpy(b[0].url, "https://x/b0"); strcpy(b[0].title, "Film 2020 1080p WEB-DL x264 4 GB");
  add(b, 1, 2, "B", 0); /* a better one later: it takes the first row, the focus still there */
  assert(S.kind[0] == R_BEST && !strcmp(S.items[0]->url, "https://x/b0") && S.idx == 0 && S.n == 5);
  S.idx = 2; S.moved = 1; const Stream *sel = S.items[2]; rebuild(); assert(S.items[S.idx] == sel); /* a row chosen by hand: kept */
  groups_clear(); strcpy(S.type, "tv"); add(a, 2, 1, "A", 0); assert(!S.best && S.kind[0] == R_PLAIN); groups_clear(); /* channels: as before */
  puts("Streams OK");
}
