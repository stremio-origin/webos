#include <assert.h>
#include "screens/streams.c"

double app_now(void) { return 1; }
const char *T(const char *s) { return s; }
int best_on(void) { return 0; }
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
  assert(S.n == STORE_MAX - PER_ALL && S.choices == 4);
  add(rows, 50, 2, "Other", 0);
  assert(S.total == STORE_MAX && S.n == STORE_MAX && S.itemGroup[40] == 2);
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
  groups_clear(); free(rows);
  puts("Streams OK");
}
