#include <assert.h>
#include "screens/search.c"

static int requests, offset;
static void *token;
double app_now(void) { return 1; }
const char *sb_poster_of(const Item *it, char *buf, size_t cap) { return ""; }
void itemlist_clear(ItemList *l) { free(l->items); *l = (ItemList){0}; }
void itemlist_free(ItemList *l) { if (l) { itemlist_clear(l); free(l); } }
void sb_catalog_page(const CatalogDef *d, int skip, void (*cb)(ItemList *, int, void *), void *ud) {
  requests++; offset = skip; token = ud;
}
static ItemList *titles(int start, int n) {
  ItemList *l = calloc(1, sizeof *l);
  l->n = n; l->items = calloc(n, sizeof(Item));
  for (int i = 0; i < n; i++) {
    sprintf(l->items[i].id, "tt%d", start + i);
    sprintf(l->items[i].name, "Anime %d", start + i);
  }
  return l;
}
int main(int argc, char **argv) {
  assert(argc == 2);
  S.tok = 7; S.zone = 2; S.ncat = 1; S.limit = BATCH;
  ItemList *l = titles(0, 60); S.cat[0] = *l; free(l);
  S.page[0].offset = 60; S.page[0].more = 1;
  S.items.items = calloc(BATCH, sizeof(Item)); S.items.n = build(S.items.items); select_tab(MATCHES);
  load_more(); assert(S.items.n == 24 && !requests);
  S.ri = 16; load_more(); assert(S.items.n == 48 && !requests);
  S.ri = 44; load_more(); assert(S.items.n == 60 && !requests);
  S.ri = 56; load_more(); load_more(); assert(requests == 1 && offset == 60);
  on_more(titles(55, 25), -1, token);
  assert(S.items.n == 72 && S.ri == 56);
  S.ri = 68; load_more(); assert(S.items.n == 80);
  S.ri = 76; load_more(); assert(requests == 2 && offset == 85);
  on_more(titles(55, 25), -1, token);
  load_more(); assert(S.exhausted && requests == 2);
  S.tok++; on_more(titles(100, 30), 1, token);
  assert(S.items.n == 80);
  for (int i = 0; i < 80; i++) assert(atoi(S.items.items[i].id + 2) == i);
  itemlist_clear(&S.items); itemlist_clear(&S.cat[0]);
  memset(&S, 0, sizeof S);
  S.zone = 2; S.ncat = 1; S.limit = BATCH;
  l = titles(0, 200); S.cat[0] = *l; free(l);
  S.items.items = calloc(BATCH, sizeof(Item)); S.items.n = build(S.items.items); select_tab(MATCHES);
  for (int i = 0; i < 10; i++) { S.ri = S.items.n - 1; load_more(); }
  assert(S.items.n == 200 && S.exhausted && requests == 2);
  itemlist_clear(&S.items); itemlist_clear(&S.cat[0]);
  memset(&S, 0, sizeof S);
  assert(words_in("Spider man", "Spider-Man: Homecoming"));
  assert(words_in("ONE PIE", "One Piece"));
  assert(words_in("هجوم", "هجوم العمالقة"));
  assert(!words_in("it", "Titanic"));
  assert(!words_in("the bat", "They Battle"));
  assert(words_in("monogatari", "Bakemonogatari"));
  assert(words_in("monogatari", "Kizumonogatari: Koyomi Vamp"));
  assert(!words_in("monogatari", "Mononoke"));
  char q[] = "Fate series";
  franchise_query(q); assert(!strcmp(q, "Fate"));
  char full[] = "A Series of Unfortunate Events";
  franchise_query(full); assert(!strcmp(full, "A Series of Unfortunate Events"));
  cJSON *meta = cJSON_Parse("{\"originalTitle\":\"Shingeki no Kyojin\",\"aliases\":[\"Attack on Titan\"]}");
  assert(meta && search_alias("shingeki no kyojin", meta));
  assert(search_alias("attack on titan", meta) && !search_alias("dune", meta));
  cJSON_Delete(meta);
  AnimeResults index = {0};
  const char *queries[][2] = {
    {"narut", "kitsu:11"}, {"one pi", "kitsu:12"}, {"monog", "kitsu:3919"},
    {"shing", "kitsu:7442"}, {"attack on tit", "kitsu:7442"}, {"demon sl", "kitsu:41370"},
    {"frier", "kitsu:46474"}, {"jujut", "kitsu:42765"}
  };
  for (int i = 0; i < sizeof queries / sizeof queries[0]; i++) {
    strcpy(index.query, queries[i][0]); anime_lookup(&index, argv[1]);
    strcpy(S.q, index.query); strcpy(S.query, index.query); S.anime = &index;
    S.limit = BATCH; S.zone = 2;
    suggestions(); assert(S.nsug > 0);
    Item *cards = calloc(BATCH, sizeof(Item));
    show(cards, build(cards)); fill_batch(); select_tab(ANIME);
    int found = 0;
    for (S.ri = 0; S.ri < S.visible; S.ri++)
      if (!strcmp(focused()->id, queries[i][1]) && focused()->poster[0]) found = 1;
    assert(found);
    itemlist_clear(&S.items); memset(&S, 0, sizeof S);
  }
  strcpy(index.query, "batman"); anime_lookup(&index, argv[1]);
  strcpy(S.q, "Batman"); strcpy(S.query, "Batman"); S.anime = &index;
  l = titles(9, 1); S.top = *l; free(l);
  strcpy(S.top.items[0].name, "Batman");
  Item *mixed = calloc(BATCH, sizeof(Item));
  assert(build(mixed) > 1 && !strcmp(mixed[0].id, "tt9"));
  suggestions(); assert(!strcmp(S.sug[0], "Batman"));
  free(mixed); itemlist_clear(&S.top); memset(&S, 0, sizeof S);
  strcpy(S.query, "Dune");
  strcpy(S.q, "Dune");
  S.zone = 2; S.limit = BATCH; S.ncat = 1;
  l = titles(0, 6); S.cat[0] = *l; free(l);
  Item *a = S.cat[0].items;
  for (int i = 0; i < 6; i++) {
    strcpy(a[i].type, "movie");
    strcpy(a[i].name, "Dune Part Two");
  }
  strcpy(a[1].name, "Dune");
  strcpy(a[2].type, "series");
  strcpy(a[3].id, "kitsu:42");
  strcpy(a[4].name, "Sand");
  a[5] = a[1];
  l = titles(20, 1); S.top = *l; free(l);
  Item *out = calloc(BATCH, sizeof(Item));
  show(out, build(out)); fill_batch();
  assert(S.items.n == 5 && S.visible == 4 && !strcmp(focused()->id, "tt1"));
  select_tab(MOVIES); assert(S.visible == 2);
  select_tab(SERIES); assert(S.visible == 1 && !strcmp(focused()->id, "tt2"));
  select_tab(ANIME); assert(S.visible == 1 && !strcmp(focused()->id, "kitsu:42"));
  select_tab(RELATED); assert(S.visible == 1 && !strcmp(focused()->id, "tt4"));
  select_tab(MATCHES);
  S.page[0].offset = 6;
  l = titles(0, 2); memcpy(l->items, a, 2 * sizeof(Item)); on_more(l, 1, NULL);
  assert(S.page[0].more && S.page[0].offset == 8);
  l = titles(42, 1); strcpy(l->items[0].name, "Dune 3");
  on_more(l, 0, NULL);
  assert(!S.page[0].more && S.visible == 5);
  itemlist_clear(&S.items); itemlist_clear(&S.cat[0]); itemlist_clear(&S.top);
  puts("Search OK");
}
