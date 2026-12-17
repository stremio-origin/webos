#include "core/anime_index.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>

static char *data;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;

/* Split once, on the search worker. Each hit points into this immutable buffer. */
static const char *load_index(const char *directory) {
  pthread_mutex_lock(&lock);
  if (!data) {
    char path[1200];
    snprintf(path, sizeof path, "%s/anime.tsv", directory);
    FILE *f = fopen(path, "rb");
    if (f) {
      fseek(f, 0, SEEK_END);
      long n = ftell(f);
      rewind(f);
      char *buf = n > 0 && n <= 16 * 1024 * 1024 ? malloc(n + 2) : NULL;
      if (buf && fread(buf, 1, n, f) == (size_t)n && !memchr(buf, 0, n)) {
        buf[n] = buf[n + 1] = 0;
        for (long i = 0; i < n; i++) if (buf[i] == '\n') buf[i] = 0;
        data = buf;
      } else free(buf);
      fclose(f);
    }
  }
  const char *rows = data;
  pthread_mutex_unlock(&lock);
  return rows;
}

static int compare(const void *a, const void *b) {
  const struct AnimeHit *x = a, *y = b;
  return x->score != y->score ? y->score - x->score : (x->row > y->row) - (x->row < y->row);
}

void anime_lookup(AnimeResults *r, const char *directory) {
  r->n = 0;
  size_t len = strlen(r->query);
  if (len < 3) return;
  const char *rows = load_index(directory);
  if (!rows) return;
  int lowest = 0;
  for (const char *row = rows; *row; row += strlen(row) + 1) {
    if (*row == '#') continue;
    const char *last = strrchr(row, '\t');
    if (!last) continue;
    const char *keys = last + 1, *p = keys;
    int best = 0;
    while ((p = strstr(p, r->query))) {
      int start = p == keys || p[-1] == '|';
      int word = start || p[-1] == ' ';
      int exact = start && (!p[len] || p[len] == '|');
      int rank = exact ? 200 : start ? 60 : word ? 24 : len >= 5 ? 12 : 0;
      if (p == keys) rank += 16;
      if (start) {
        size_t length = strcspn(p, "|");
        if (length < 24) rank += (int)(24 - length);
      }
      if (rank > best) best = rank;
      p += len;
    }
    if (!best) continue;
    const char *field = row;
    for (int i = 0; i < 3 && field; i++) {
      field = strchr(field, '\t');
      if (field) field++;
    }
    if (!field) continue;
    long quality = strtol(field, NULL, 10);
    if (quality < 0 || quality > 150) continue;
    const char *title = last;
    while (title > row && title[-1] != '\t') title--;
    int score = best + (int)quality - (int)((last - title) > 60 ? 20 : (last - title) / 3);
    if (r->n == ANIME_MAX && score <= r->hits[lowest].score) continue;
    int slot = r->n < ANIME_MAX ? r->n++ : lowest;
    r->hits[slot] = (struct AnimeHit){ row, score };
    if (r->n == ANIME_MAX) {
      lowest = 0;
      for (int i = 1; i < r->n; i++) if (r->hits[i].score < r->hits[lowest].score) lowest = i;
    }
  }
  qsort(r->hits, r->n, sizeof r->hits[0], compare);
}

void anime_item(const AnimeResults *r, int i, Item *it) {
  memset(it, 0, sizeof *it);
  if (!r || i < 0 || i >= r->n) return;
  const char *row = r->hits[i].row;
  char id[12], kind, poster[384], year[8];
  if (sscanf(row, "%11[0-9]\t%c\t%7[0-9]\t%*[0-9]\t%383[^\t]\t%255[^\t]", id, &kind, year, poster, it->name) != 5) return;
  snprintf(it->id, sizeof it->id, "kitsu:%s", id);
  strcpy(it->type, kind == 'm' ? "movie" : "series");
  if (strcmp(year, "0")) strcpy(it->metaLine, year);
  snprintf(it->poster, sizeof it->poster, "https://%s%s", poster[0] == 'm' ? "cdn.myanimelist.net" : "media.kitsu.app", poster + 1);
  it->anime = it->aliasMatch = 1;
}
