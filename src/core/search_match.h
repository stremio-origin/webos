#ifndef SB_SEARCH_MATCH_H
#define SB_SEARCH_MATCH_H
#include <ctype.h>
#include <string.h>
#include <strings.h>
#include "core/json.h"

static void search_normalize(char *out, size_t cap, const char *in) {
  size_t n = 0;
  for (; *in && n + 1 < cap; in++) {
    unsigned char ch = *in;
    if (ch >= 128 || isalnum(ch)) out[n++] = (char)tolower(ch);
    else if (ch != 39 && n && out[n - 1] != ' ') out[n++] = ' ';
  }
  if (n && out[n - 1] == ' ') n--;
  out[n] = 0;
}
static int words_in(const char *q, const char *name) {
  char query[48], title[256];
  search_normalize(query, sizeof query, q); search_normalize(title, sizeof title, name);
  if (strlen(query) >= 6 && !strchr(query, ' ')) {
    const char *hit = strstr(title, query);
    while (hit) {
      char end = hit[strlen(query)];
      if (!end || end == ' ') return 1;
      hit = strstr(hit + 1, query);
    }
  }
  for (char *word = query; *word;) {
    char *next = strchr(word, ' ');
    if (next) *next++ = 0;
    const char *hit = title;
    while ((hit = strstr(hit, word))) {
      if ((hit == title || hit[-1] == ' ' || (unsigned char)*word >= 128) &&
          (!next || !hit[strlen(word)] || hit[strlen(word)] == ' ')) break;
      hit++;
    }
    if (!hit) return 0;
    if (!next) break;
    word = next;
  }
  return 1;
}

static inline int search_alias(const char *query, const cJSON *meta) {
  static const char *fields[] = { "originalTitle", "originalName", "original_title", "original_name",
                                  "aliases", "synonyms", "alternativeTitles", "titles" };
  for (size_t i = 0; i < sizeof fields / sizeof fields[0]; i++) {
    const cJSON *value = cJSON_GetObjectItemCaseSensitive(meta, fields[i]);
    if (cJSON_IsString(value) && words_in(query, value->valuestring)) return 1;
    const cJSON *alias;
    cJSON_ArrayForEach(alias, value)
      if (cJSON_IsString(alias) && words_in(query, alias->valuestring)) return 1;
  }
  return 0;
}
#endif
