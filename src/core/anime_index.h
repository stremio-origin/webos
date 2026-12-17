#ifndef SB_ANIME_INDEX_H
#define SB_ANIME_INDEX_H

#include "core/stremio.h"

#define ANIME_MAX 960
typedef struct {
  unsigned token;
  char query[48];
  int n;
  struct AnimeHit { const char *row; int score; } hits[ANIME_MAX];
} AnimeResults;

void anime_lookup(AnimeResults *results, const char *directory);
void anime_item(const AnimeResults *results, int index, Item *item);

#endif
