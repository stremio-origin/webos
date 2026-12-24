/* Search uses catalog results and keeps IMDb autocomplete separate from loosely related titles. */
#include <SDL2/SDL.h>
#include "screens/search.h"
#include "core/keys.h"
#include "platform/plat.h"
#include "core/i18n.h"
#include "ui/gfx.h"
#include "ui/text.h"
#include "ui/img.h"
#include "ui/icon.h"
#include "ui/widgets.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "core/hit.h"
#include "core/httpd.h"
#include "core/tmdb.h"
#include "ui/qr.h"
#include "core/app.h"
#include "core/json.h"
#include "core/search_match.h"
#include "core/anime_index.h"
#include "core/net.h"
#include "platform/plat.h"
#include <pthread.h>
#include "core/stremio.h"
#include "core/kids.h"
#include "screens/player.h"
#include <strings.h>
#include <math.h>
#include <ctype.h>

#define SKEYS "abcdefghijklmnopqrstuvwxyz1234567890"
#define NK 36
#define SCOLS 6
#define BATCH 24
#define SMAX (40 * BATCH) /* about 3.4 MB of result cards, allocated one batch at a time */
#define NCAT 32
enum { MATCHES, MOVIES, SERIES, ANIME, RELATED, NTABS };
#define SGC 4
#define SPITCH 420.0f  /* a poster (354) and the space under it (66) */
#define LEFT_X 72.0f
#define TOP_Y 132.0f
#define RIGHT_X (72.0f + 620)
#define GRID_W (SB_W - 72 - RIGHT_X)
static struct {
  int zone; /* 0 kb (kr -1: the bar's keyboard button), 1 sug, 2 res, 3 tabs */ int typing; /* the system keyboard types into the field */ double kbdAskAt; /* > 0: asked for, opened once nothing is held (kbd_open_tick) */ int kr, kc, si, ri; char q[48], query[48]; unsigned tok; int built;
  ItemList items; char sug[6][128]; int nsug; int loading, final;
  AnimeResults *anime;
  int animeUsed, animePending;
  CatalogDef defs[NCAT];
  struct { int used, offset, more, pending, misses; } page[NCAT];
  int limit, nextCat, exhausted;
  int tab, visible, view[SMAX], count[NTABS];
  ItemList top, cat[NCAT]; int topDone, ncat, catDone[NCAT], topFail, catFail[NCAT], allFailed; double liveAt, catAt; int livePending, catPending;
  Tween kfx, kfy, kfw, caretX; double caretAt; int caretSeen; /* (the text cursor's glide and breath) */
  Tween sugX; Ring ring; Tween gridY; Timer1 in; Nudge nudge; int kfShown;
  int drawn;                                  /* a search ran once: the hint line speaks from then on */
  char qrUrl[300]; int qrOk; double qrAt, typedAt; int seq, seqKnown, phone; /* typing on the phone */
  char pu[SMAX][512];                         /* each result's poster address, resolved when the results change */
  double born[SMAX];                          /* when each result first showed: it fades in once, never again as more sources answer */
  int staged; double firstAt, swapAt; char shownQ[48];
  char link[2100];                              /* a link typed or pasted (http(s), magnet): played from its card, no search */
  ItemList coll; int collDone;                 /* TMDB's collections for the query (Harry Potter, Dune...) */
  double reveal[SMAX];
} S;
static int rows_of(void) { return (NK + SCOLS - 1) / SCOLS; }
static int key_at(int r, int c) { if (r < rows_of()) return r * SCOLS + c; return NK + (c / 2 < 2 ? c / 2 : 2); } /* the last row: Space, backspace, (clear) */
static void live(void);
/* a link instead of words: a stream address or a magnet link, played as it is */
static int is_link(const char *s) { while (*s == ' ') s++; return !strncasecmp(s, "http://", 7) || !strncasecmp(s, "https://", 8) || !strncasecmp(s, "magnet:", 7); }
static void link_label(char *out, size_t cap);
static void link_set(const char *u) { while (*u == ' ') u++; snprintf(S.link, sizeof S.link, "%s", u); char *e = S.link + strlen(S.link); while (e > S.link && (e[-1] == ' ' || e[-1] == '\n' || e[-1] == '\r')) *--e = 0;
  { char nm[200]; link_label(nm, sizeof nm); snprintf(S.q, sizeof S.q, "%.40s", nm); } S.livePending = 0; live(); } /* (the field says what it is, never a cut address) */
/* what a link is called: a magnet's name (dn=), else its file's name, else its site */
static void link_label(char *out, size_t cap) { const char *u = S.link; out[0] = 0; char t[300] = "";
  if (!strncasecmp(u, "magnet:", 7)) { const char *d = strstr(u, "dn="); if (d) { size_t l = strcspn(d + 3, "&"); snprintf(t, sizeof t, "%.*s", (int)(l < 290 ? l : 290), d + 3); } }
  else { const char *h = strstr(u, "://"); h = h ? h + 3 : u; size_t hl = strcspn(h, "/?#"); const char *q = h + strcspn(h, "?#"), *sl = NULL; for (const char *p = h + hl; p < q; p++) if (*p == '/') sl = p;
    if (sl && q - sl > 1) snprintf(t, sizeof t, "%.*s", (int)(q - sl - 1 < 290 ? q - sl - 1 : 290), sl + 1); else snprintf(t, sizeof t, "%.*s", (int)(hl < 290 ? hl : 290), h); }
  size_t o = 0; for (const char *p = t; *p && o + 1 < cap; p++) { /* %20 and + as spaces, other %xx as their byte */
    if (*p == '%' && isxdigit((unsigned char)p[1]) && isxdigit((unsigned char)p[2])) { char hx[3] = { p[1], p[2], 0 }; out[o++] = (char)strtol(hx, NULL, 16); p += 2; } else out[o++] = *p == '+' ? ' ' : *p; }
  out[o] = 0; if (!out[0]) snprintf(out, cap, "%s", T("Link")); }
static int linkPhone; /* the link came from the phone page (else typed or pasted here) */
static void play_link(void) {
  if (!S.link[0]) return; Stream st; memset(&st, 0, sizeof st); char nm[200]; link_label(nm, sizeof nm);
  if (!strncasecmp(S.link, "magnet:", 7)) { if (!sb_magnet_url(S.link, st.url, sizeof st.url)) { toast(T("This magnet link names no torrent"), 2600, NULL); return; } st.p2p = 1; }
  else snprintf(st.url, sizeof st.url, "%s", S.link);
  snprintf(st.name, sizeof st.name, "%s", nm); snprintf(st.title, sizeof st.title, "%s", nm);
  fprintf(stderr, "[search] a link played (%s)\n", st.p2p ? "torrent" : "address");
  { char host[96] = ""; if (!st.p2p) { const char *h = strstr(S.link, "://"); h = h ? h + 3 : S.link; size_t hl = strcspn(h, "/?#:"); snprintf(host, sizeof host, "%.*s", (int)(hl < 90 ? hl : 90), h); if (!strncmp(host, "www.", 4)) memmove(host, host + 4, strlen(host + 4) + 1); }
    char sl[140]; if (host[0]) snprintf(sl, sizeof sl, "%s \xc2\xb7 %s", T("Direct link"), host); else snprintf(sl, sizeof sl, "%s", T("Direct link")); if (!st.p2p) player_next_src(sl, 0); } /* (a magnet: the engine's peers say it, as any torrent) */
  player_link_from(linkPhone); player_next_art(T(linkPhone ? "Link from your phone" : "Your link"), "", "", ""); linkPhone = 0; player_play_at(&st, "movie", "link", "link", 0); } /* (its title: what it is; the file's own name stays the stream's, in its details) */
static void set_q(const char *q) { S.link[0] = 0; snprintf(S.q, sizeof S.q, "%.40s", q); S.tok++; S.catPending = S.staged = 0; S.zone = 0; S.nsug = 0; S.liveAt = app_now() + 0.26; S.livePending = 1; }
static void type_key(int ki) {
  char q[64]; snprintf(q, sizeof q, "%s", S.q); size_t n = strlen(q);
  if (ki < NK) { if (n < 40) { q[n] = SKEYS[ki]; q[n + 1] = 0; } }
  else if (ki == NK) { if (n && q[n - 1] != ' ') { q[n] = ' '; q[n + 1] = 0; } }  /* space */
  else if (ki == NK + 1) { if (n) { n--; while (n && ((unsigned char)q[n] & 0xc0) == 0x80) n--; q[n] = 0; } } /* backspace */
  else if (ki == NK + 2) q[0] = 0;                                                  /* clear */
  set_q(q);
}
static void slot_xy(int i, float *x, float *y) { *x = app_rtl() ? SB_W - RIGHT_X - 236 - (i % SGC) * 272 : RIGHT_X + (i % SGC) * 272; *y = (i / SGC) * SPITCH; }
static int is_coll(const Item *it) { return !strcmp(it->type, "collection"); }
static void franchise_query(char *q) {
  char *tail = strrchr(q, ' ');
  if (tail && tail - q >= 3 && (!strcasecmp(tail, " series") || !strcasecmp(tail, " anime") ||
                               !strcasecmp(tail, " franchise"))) {
    while (tail > q && tail[-1] == ' ') tail--;
    *tail = 0;
  }
}

static int title_matches(const Item *it) {
  if (it->aliasMatch || words_in(S.query, it->name)) return 1;
  size_t len = strlen(S.query);
  if (len >= 5 && !strchr(S.query, ' ') && (it->anime || !strncmp(it->id, "kitsu:", 6)))
    for (const char *p = it->name; *p; p++)
      if (!strncasecmp(p, S.query, len)) return 1;
  return 0;
}

static int category(const Item *it) {
  if (is_coll(it) || !strcmp(it->type, "link")) return MATCHES;
  if (!title_matches(it)) return RELATED;
  if (it->anime || !strcasecmp(it->type, "anime") || !strncmp(it->id, "kitsu:", 6) ||
      !strncmp(it->id, "mal:", 4) || !strncmp(it->id, "anilist:", 8) || !strncmp(it->id, "anidb:", 6)) return ANIME;
  if (!strcasecmp(it->type, "movie")) return MOVIES;
  if (!strcasecmp(it->type, "series")) return SERIES;
  return MATCHES;
}
static void index_title(int i) {
  int cat = category(&S.items.items[i]);
  S.count[cat]++;
  if (cat != MATCHES && cat != RELATED) S.count[MATCHES]++;
  if (cat == S.tab || (S.tab == MATCHES && cat != RELATED)) S.view[S.visible++] = i;
}
static void select_tab(int tab) {
  S.tab = tab; S.visible = S.ri = 0;
  memset(S.count, 0, sizeof S.count);
  for (int i = 0; i < S.items.n; i++) {
    index_title(i);
  }
  tween_set(&S.gridY, 0);
}
static void results_draw_state(void) {
  if (S.ri >= S.visible) S.ri = S.visible ? S.visible - 1 : 0; if (S.si >= S.nsug) S.si = S.nsug ? S.nsug - 1 : 0;
  if ((S.zone == 2 || S.zone == 3) && !S.visible) S.zone = S.items.n ? 3 : 0; if (S.zone == 1 && !S.nsug) S.zone = 0;
}
/* a notice an addon sends as a result (its search failing, a missing key): not a title. Its id says so, or a name
   saying so on an id that is no title's */
static int has_word(const char *s, const char *const *w, int n) { /* w lower-case */
  for (int i = 0; i < n; i++) { size_t L = strlen(w[i]); for (const char *p = s; *p; p++) if (!strncasecmp(p, w[i], L)) return 1; } return 0; }
static int notice_item(const Item *it) {
  static const char *const ID[] = { "error", "unavailable", "notice", "placeholder", "failed" }, *NM[] = { "unavailable", "error", "failed", "api key", "not configured", "try again" };
  static const char *const TP[] = { "tt", "tmdb:", "tvdb:", "kitsu:", "mal:", "anilist:", "anidb:", "imdb" };
  if (has_word(it->id, ID, 5)) return 1;
  for (int i = 0; i < 8; i++) if (!strncmp(it->id, TP[i], strlen(TP[i])) && (i || (it->id[2] >= '0' && it->id[2] <= '9'))) return 0;
  return has_word(it->name, NM, 6);
}
static int same_title(const Item *a, const Item *b) {
  return !strcmp(a->id, b->id) && !strcmp(a->type, b->type);
}
static int relevance(const Item *it, const char *query, int aliasPrefix) {
  char name[256];
  search_normalize(name, sizeof name, it->name);
  if (!strcmp(name, query)) return 4;
  if (aliasPrefix || !strncmp(name, query, strlen(query))) return 3;
  if (title_matches(it)) return 2;
  return 0;
}
/* Compare the first batch from each source in rounds, preserving the provider's order within a rank. */
static int build(Item *out) {
  int n = 0;
  char query[48];
  search_normalize(query, sizeof query, S.q);
  for (int rank = 4; rank >= 2; rank--) {
    for (int j = 0; j < SMAX; j++) {
      int any = 0;
      Item local;
      int indexed = S.anime && j < S.anime->n && j < BATCH;
      if (indexed) anime_item(S.anime, j, &local);
      for (int c = 0; c <= S.ncat + 1; c++) {
        const Item *it;
        if (c == S.ncat + 1) {
          if (!indexed) continue;
          it = &local;
        } else {
          ItemList *list = c == S.ncat ? &S.top : &S.cat[c];
          if (j >= list->n) continue;
          it = &list->items[j];
        }
        any = 1;
        if (!it->id[0] || notice_item(it) || relevance(it, query, it == &local && S.anime->hits[j].score >= 145) != rank) continue;
        int d = 0;
        while (d < n && !same_title(&out[d], it)) d++;
        if (d == n) out[n++] = *it;
        if (n == BATCH) return n;
      }
      if (!any) break;
    }
  }
  return n;
}
static void show(Item *out, int n) {
  itemlist_clear(&S.items); S.items.items = out; S.items.n = n;
  S.swapAt = app_now(); snprintf(S.shownQ, sizeof S.shownQ, "%s", S.q);
  for (int i = 0; i < n; i++) {
    sb_poster_of(&out[i], S.pu[i], sizeof S.pu[i]);
    S.reveal[i] = 0; S.born[i] = S.swapAt + 0.035 * i;
  }
  select_tab(MATCHES);
}
static int new_title(const Item *it) {
  if (!it->id[0] || notice_item(it)) return 0;
  for (int i = 0; i < S.items.n; i++) if (same_title(&S.items.items[i], it)) return 0;
  return 1;
}
static void append_title(const Item *it) {
  if (S.items.n >= S.limit || !new_title(it)) return;
  int i = S.items.n++;
  S.items.items[i] = *it; index_title(i);
  sb_poster_of(it, S.pu[i], sizeof S.pu[i]);
  S.reveal[i] = 0; S.born[i] = app_now();
}
static void fill_batch(void) {
  if (S.items.n >= S.limit) return;
  for (int i = 0; i < S.coll.n; i++) append_title(&S.coll.items[i]);
  for (int i = 0; i < S.top.n; i++) if (title_matches(&S.top.items[i])) append_title(&S.top.items[i]);
  int sources = S.ncat + (S.anime != NULL), empty = 0;
  while (S.items.n < S.limit && empty < sources) {
    int c = S.nextCat++ % sources;
    if (c == S.ncat) {
      if (S.animeUsed >= S.anime->n) { empty++; continue; }
      Item it;
      anime_item(S.anime, S.animeUsed++, &it);
      append_title(&it);
      empty = 0;
      continue;
    }
    if (S.page[c].used >= S.cat[c].n) { empty++; continue; }
    empty = 0; append_title(&S.cat[c].items[S.page[c].used++]);
  }
}
static void merge(void) {
  int all = !S.animePending && S.topDone && !S.catPending && S.collDone; for (int c = 0; c < S.ncat; c++) all = all && S.catDone[c];
  if (S.staged) {
    if (!all && (!S.firstAt || app_now() - S.firstAt < 0.9)) return;
    Item *out = calloc(BATCH, sizeof(Item));
    if (!out) {
      S.staged = S.loading = 0; S.allFailed = S.final = 1;
      show(NULL, 0); S.exhausted = 1; S.limit = 0;
      return;
    }
    int n = build(out); char pu[512]; for (int i = 0; i < n && i < 12; i++) { sb_poster_of(&out[i], pu, sizeof pu); if (pu[0]) img_prefetch(pu, 236, 354); } /* (the posters on their way in reading order, before they show) */
    S.staged = 0; show(out, n); fprintf(stderr, "[search] %d shown first, %d in view\n", n, S.visible);
  }
  fill_batch();
  int n = S.items.n; { static int lastN = -1; if (n != lastN) { lastN = n; fprintf(stderr, "[search] %d title(s), %d in view (tab %d)\n", n, S.visible, S.tab); } }
  S.final = all; S.loading = !S.final;
  int failed = all && S.topFail; for (int c = 0; c < S.ncat; c++) failed = failed && S.catFail[c]; S.allFailed = failed && !n; /* every source failed: said in the hint line, never as a card */
  if (S.phone && n && SCR == SCR_SEARCH) { S.phone = 0; S.zone = S.visible ? 2 : 3; S.ri = 0; topNav.active = 0; } /* typed on the phone: the results take the focus */
  results_draw_state();
}
static void on_coll(int status, const unsigned char *body, size_t len, void *ud) {
  if ((unsigned)(uintptr_t)ud != S.tok) return; S.collDone = 1; itemlist_clear(&S.coll);
  cJSON *j = status == 200 && body ? cJSON_ParseWithLength((const char *)body, len) : NULL; const cJSON *r; int n = 0; Item *it = calloc(2, sizeof(Item));
  if (it) cJSON_ArrayForEach(r, js_arr(j, "results")) { if (n >= 2) break; const char *nm = js_str(r, "name", ""), *pp = js_str(r, "poster_path", ""); int id = (int)js_num(r, "id", 0);
    if (!id || !*nm || !*pp || !words_in(S.q, nm)) continue; Item *x = &it[n++]; snprintf(x->type, sizeof x->type, "collection"); snprintf(x->id, sizeof x->id, "coll:t%d", id); snprintf(x->name, sizeof x->name, "%s", nm); snprintf(x->poster, sizeof x->poster, "https://image.tmdb.org/t/p/w342%s", pp); }
  cJSON_Delete(j); S.coll.items = it; S.coll.n = n; if (n) fprintf(stderr, "[search] %d collection(s) for the query\n", n); /* (never the words typed: the log may be shared) */ merge(); }
static void suggest_name(const char *name) {
  if (!*name || strlen(name) > 40 || S.nsug >= 6) return;
  for (int i = 0; i < S.nsug; i++) if (!strcasecmp(S.sug[i], name)) return;
  snprintf(S.sug[S.nsug++], sizeof S.sug[0], "%s", name);
}
static void suggestions(void) {
  if (S.zone == 1) return;
  S.nsug = 0;
  char query[48];
  search_normalize(query, sizeof query, S.q);
  for (int rank = 4; rank >= 2 && S.nsug < 6; rank--) {
    for (int i = 0; i < 12 && S.nsug < 6; i++) {
      if (i < S.top.n && relevance(&S.top.items[i], query, 0) == rank) suggest_name(S.top.items[i].name);
      if (S.anime && i < S.anime->n && S.anime->hits[i].score >= 135) {
        Item it;
        anime_item(S.anime, i, &it);
        if (relevance(&it, query, S.anime->hits[i].score >= 145) == rank) suggest_name(it.name);
      }
    }
  }
}
static void anime_done(int status, const unsigned char *body, size_t len, void *ud) {
  AnimeResults *r = ud;
  if (r->token != S.tok) { free(r); return; }
  S.animePending = 0; S.exhausted = 0; S.anime = r;
  if (!S.firstAt) S.firstAt = app_now();
  suggestions();
  merge();
}
static void *anime_worker(void *ud) {
  plat_thread_background(5);
  anime_lookup(ud, plat_asset_dir());
  net_file("", anime_done, ud);
  return NULL;
}
static void anime_start(void) {
  char query[48];
  search_normalize(query, sizeof query, S.query);
  if (strlen(query) < 3) return;
  int kitsu = 0;
  for (int i = 0; i < S.ncat; i++)
    if (strstr(S.defs[i].path, "/kitsu-anime-list")) kitsu = 1;
  if (!kitsu) return;
  AnimeResults *r = calloc(1, sizeof *r);
  if (!r) return;
  r->token = S.tok;
  strcpy(r->query, query);
  pthread_t worker;
  if (pthread_create(&worker, NULL, anime_worker, r)) { free(r); return; }
  pthread_detach(worker);
  S.animePending = 1;
}
static void on_sug(ItemList *l, char names[6][128], int nn, void *ud) {
  if ((unsigned)(uintptr_t)ud != S.tok) { if (l) itemlist_free(l); return; }
  itemlist_clear(&S.top); S.topFail = !l || l->total < 0; if (l) { S.top = *l; free(l); }
  suggestions();
  S.topDone = 1; if (!S.firstAt) S.firstAt = app_now(); merge();
}
/* a catalog's answer: the query's token above, the catalog's place in the low 5 bits */
static void mark_anime(int c, ItemList *l) {
  const char *labels[] = { "anime", "kitsu" };
  if (has_word(S.defs[c].title, labels, 2) || !strcasecmp(S.defs[c].type, "anime"))
    for (int i = 0; i < l->n; i++) l->items[i].anime = 1;
}
static void on_cat(ItemList *l, int more, void *ud) {
  uintptr_t t = (uintptr_t)ud; int c = (int)(t & 31);
  if ((unsigned)(t >> 5) != (S.tok & 0x7ffffff) || c >= S.ncat) { itemlist_free(l); return; }
  S.catFail[c] = !l || l->total < 0;
  fprintf(stderr, "[search] catalog %d answered %d title(s)%s\n", c, l ? l->n : -1, more ? ", more" : ""); /* (counts only, never the words) */
  if (l) {
    mark_anime(c, l);
    S.page[c].offset = l->n;
    S.page[c].more = !kids_on() && S.defs[c].skip && l->n && more != 0;
    S.cat[c] = *l; free(l);
  }
  S.exhausted = 0; S.catDone[c] = 1;
  if (!S.firstAt) S.firstAt = app_now();
  merge();
}
static void on_more(ItemList *l, int more, void *ud) {
  uintptr_t t = (uintptr_t)ud; int c = (int)(t & 31);
  if ((unsigned)(t >> 5) != (S.tok & 0x7ffffff) || c >= S.ncat) { itemlist_free(l); return; }
  S.page[c].pending = 0;
  int repeat = l && l->n == S.cat[c].n;
  for (int i = 0; repeat && i < l->n; i++) repeat = same_title(&l->items[i], &S.cat[c].items[i]);
  if (!l || !l->n || repeat) { itemlist_free(l); S.page[c].more = 0; return; }
  mark_anime(c, l);
  itemlist_clear(&S.cat[c]); S.cat[c] = *l; free(l);
  S.page[c].used = 0; S.page[c].offset += S.cat[c].n;
  int before = S.items.n;
  fill_batch();
  S.page[c].misses = S.items.n == before ? S.page[c].misses + 1 : 0;
  S.page[c].more = more != 0 && S.page[c].misses < 3;
}
static void load_more(void) {
  if (S.catPending || S.staged || S.livePending || S.link[0] || S.exhausted || !S.items.n ||
      (S.zone != 2 && !(S.zone == 3 && !S.visible)) || S.ri + 2 * SGC < S.visible || S.items.n >= SMAX) return;
  if (S.limit == S.items.n) {
    Item *items = realloc(S.items.items, (size_t)(S.limit + BATCH) * sizeof(Item));
    if (!items) { S.exhausted = 1; return; }
    S.items.items = items; S.limit += BATCH;
    fill_batch();
  }
  if (S.items.n == S.limit || S.ri + 2 * SGC < S.visible) return;
  /* One request in flight. A catalog ignoring skip must not cause an endless loop. */
  for (int c = 0; c < S.ncat; c++) if (S.page[c].pending) return;
  for (int i = 0; i < S.ncat; i++) {
    int c = S.nextCat++ % S.ncat;
    if (!S.page[c].more) continue;
    S.page[c].pending = 1;
    sb_catalog_page(&S.defs[c], S.page[c].offset, on_more,
                    (void *)(uintptr_t)(((S.tok & 0x7ffffffu) << 5) | (unsigned)c));
    return;
  }
  S.exhausted = 1;
}
static void urlenc(const char *s, char *out, size_t cap) { size_t o = 0; for (; *s && o + 4 < cap; s++) { unsigned char c = *s; if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.') out[o++] = c; else o += snprintf(out + o, cap - o, "%%%02X", c); } out[o] = 0; }
static void live(void) {
  free(S.anime); S.anime = NULL; S.animeUsed = S.animePending = 0;
  memset(S.page, 0, sizeof S.page);
  S.limit = BATCH; S.nextCat = S.exhausted = S.catPending = 0;
  char q[48]; snprintf(q, sizeof q, "%s", S.q); char *e = q + strlen(q); while (e > q && e[-1] == ' ') *--e = 0; const char *p = q; while (*p == ' ') p++;
  if (!S.link[0] && is_link(p)) snprintf(S.link, sizeof S.link, "%s", p); /* (one typed in: a short one fits the field) */
  if (S.link[0]) { S.tok++; for (int c = 0; c < S.ncat; c++) itemlist_clear(&S.cat[c]); S.ncat = 0; itemlist_clear(&S.top); itemlist_clear(&S.coll); S.drawn = 1; /* a link: one card, it plays; nothing searched */
    Item *o = calloc(1, sizeof(Item)); snprintf(o->type, sizeof o->type, "link"); snprintf(o->id, sizeof o->id, "link"); snprintf(o->name, sizeof o->name, "%s", T("Play link"));
    show(o, 1); S.nsug = 0; S.loading = 0; S.final = 1; S.staged = 0; results_draw_state(); return; }
  S.zone = 0; S.nsug = 0; S.tok++; S.topDone = 0; S.topFail = 0; S.allFailed = 0; for (int c = 0; c < S.ncat; c++) { S.catDone[c] = 0; S.catFail[c] = 0; itemlist_clear(&S.cat[c]); } S.ncat = 0; S.drawn = 1;
  itemlist_clear(&S.top); itemlist_clear(&S.coll); S.collDone = 1; S.firstAt = 0;
  if (!*p) { show(calloc(1, sizeof(Item)), 0); S.nsug = 0; S.loading = 0; S.final = 1; S.staged = 0; results_draw_state(); return; } /* (cleared: the titles fade out where they are) */
  snprintf(S.query, sizeof S.query, "%s", p);
  franchise_query(S.query);
  S.loading = 1; S.final = 0; S.staged = 1;
  S.ncat = sb_search_defs(p, S.defs, NCAT);
  if (strcmp(S.query, p) && S.ncat < NCAT)
    S.ncat += sb_search_defs(S.query, S.defs + S.ncat, NCAT - S.ncat);
  memset(S.catDone, 0, sizeof S.catDone);
  memset(S.catFail, 0, sizeof S.catFail);
  S.catAt = app_now() + 0.25; S.catPending = 1;
  anime_start();
  sb_suggest(p, on_sug, (void *)(uintptr_t)S.tok);
  if (strlen(p) >= 3 && !kids_on()) { /* (Stremio Claude: a child's profile, no collections: they are for everyone) */ char enc[200], path[400]; urlenc(p, enc, sizeof enc); snprintf(path, sizeof path, "/search/collection?query=%s&language=%s&page=1", enc, i18n_meta_lang()); if (tmdb_request(path, on_coll, (void *)(uintptr_t)S.tok)) S.collDone = 0; }
}
static void cat_go(void) {
  fprintf(stderr, "[search] a query of %d character(s) in %d catalog(s)\n", (int)strlen(S.q), S.ncat);
  for (int c = 0; c < S.ncat; c++) {
    void *ud = (void *)(uintptr_t)(((uintptr_t)(S.tok & 0x7ffffff) << 5) | (uintptr_t)c);
    /* (Stremio Claude) a child's profile searches its own catalogs whole, as before #179: they answer no pages (no more to load) */
    if (kids_on()) sb_catalog_url(S.defs[c].url, S.defs[c].type, 40, on_cat, ud);
    else sb_catalog_page(&S.defs[c], 0, on_cat, ud);
  }
  merge();
}
/* the QR for typing on the phone, and what arrives from it (asked only while Search is up) */
static void phone_ask(void) { if (S.qrOk) { httpd_start(); return; } S.qrAt = app_now(); S.qrOk = httpd_url("", S.qrUrl, sizeof S.qrUrl); }
static void phone_tick(void) {
  double now = app_now();
  if (!S.qrOk && now - S.qrAt >= 2.5) phone_ask(); /* no network address yet: again in a moment */
  { static double keepAt; if (S.qrOk && now - keepAt > 20) { keepAt = now; char u[300]; if (httpd_url("", u, sizeof u) && strcmp(u, S.qrUrl)) snprintf(S.qrUrl, sizeof S.qrUrl, "%s", u); } } /* while the code shows: the server kept up, the code following the TV's address and port */
  if (!S.qrOk || now - S.typedAt < 2) return; S.typedAt = now;
  char t[2100]; int sq = httpd_typed(S.seqKnown ? S.seq : 0, t, sizeof t);
  if (!S.seqKnown) { S.seqKnown = 1; S.seq = sq; return; } /* what was typed before this visit stays out */
  if (sq > S.seq) { S.seq = sq; S.phone = 1; app_glow_kick(); if (is_link(t)) { link_set(t); return; } S.link[0] = 0; snprintf(S.q, sizeof S.q, "%.40s", t); S.livePending = 0; live(); }
}
static void enter(const void *p) { (void)p; S.zone = (S.zone == 2 && S.items.n) ? 2 : 0; timer_start(&S.in, 0.42f); results_draw_state(); S.typedAt = app_now() - 0.8; phone_ask(); }
static void kbd_stop(void);
static void leave(void) { kbd_stop(); } /* Search keeps its query and results for when you come back (the system keyboard put away) */
static int is_lnk(const Item *it) { return !strcmp(it->type, "link"); }
static const Item *focused(void) { return S.zone == 2 && S.ri < S.visible && !is_coll(&S.items.items[S.view[S.ri]]) && !is_lnk(&S.items.items[S.view[S.ri]]) ? &S.items.items[S.view[S.ri]] : NULL; } /* (a collection: no title menu) */
static void ptr_off(void);
static void kbd_start(void) { S.typing = 1; S.zone = 0; S.kr = -1; S.caretAt = app_now(); S.kbdAskAt = app_now(); fprintf(stderr, "[search] the system keyboard asked for\n"); }
static void kbd_stop(void) { if (!S.typing) return; S.typing = 0; if (S.kbdAskAt > 0) { S.kbdAskAt = 0; return; } /* (not opened yet: nothing to put away) */ SDL_StopTextInput(); }
/* the system keyboard opens once the OK (or the pointer's click) that asked for it is let go: its release is then not
   on its way while the TV's SDL reads the compositor's answer (plat_text_input_start), 0.6 s at most */
static void kbd_open_tick(void) {
  if (S.kbdAskAt <= 0) return;
  int held = SDL_GetMouseState(NULL, NULL) != 0; { int n = 0; const Uint8 *ks = SDL_GetKeyboardState(&n); for (int i = 0; i < n && !held; i++) held = ks[i]; }
  if (held && app_now() - S.kbdAskAt < 0.6) return;
  S.kbdAskAt = 0; plat_text_input_start(); fprintf(stderr, "[search] the system keyboard opened%s\n", held ? " (a key still held)" : ""); }
static void typed_crumb(const char *u) { char w[48]; int n = 0; for (const unsigned char *p = (const unsigned char *)u; *p; p++) if ((*p & 0xc0) != 0x80) n++; snprintf(w, sizeof w, "typed %d character%s", n, n == 1 ? "" : "s"); app_breadcrumb(w); } /* (how much, never what) */
static void text_in(const char *u) { if (!S.typing || !u) return; if (!strcmp(u, "\b")) { type_key(NK + 1); return; } /* (the TV keyboard's delete key: #113) */ typed_crumb(u); if (is_link(u) && strlen(u) > 12) { link_set(u); return; } /* (a link pasted in whole) */ char q[64]; snprintf(q, sizeof q, "%s", S.q); size_t n = strlen(q); for (const char *p = u; *p && n < 40; p++) { unsigned char c = (unsigned char)*p; q[n++] = (c >= 'A' && c <= 'Z') ? (char)(c + 32) : (char)c; } q[n] = 0; set_q(q); } /* (letters as the on-screen keys type them) */
/* what a real keyboard types while the system keyboard is not up (a platform that gets it: Android TV's air mice and
   keyboards): straight into the field, as the on-screen letters do ("\b" a backspace, " " a space). Opening the system
   keyboard on the first letter lost or doubled the next ones while it came up */
void search_typed(const char *u) {
  if (!u || !*u || S.typing) return;
  typed_crumb(u);
  if (is_link(u) && strlen(u) > 12) { link_set(u); return; } /* (a link pasted in whole) */
  if (!strcmp(u, "\b")) { type_key(NK + 1); return; }
  if (!strcmp(u, " ")) { type_key(NK); return; }
  char q[64]; snprintf(q, sizeof q, "%s", S.q); size_t n = strlen(q);
  for (const char *p = u; *p && n < 40; p++) { unsigned char c = (unsigned char)*p; q[n++] = (c >= 'A' && c <= 'Z') ? (char)(c + 32) : (char)c; } q[n] = 0; set_q(q); }
static void kbd_tap(int i, int b) { (void)i; (void)b; ptr_off(); if (!S.typing) { S.zone = 0; S.kr = -1; } } /* the pointer on the bar's keyboard button: focused only; the click's OK opens the system keyboard as the remote's does (opened here, the pointer resting on it opened it, and a click opened it and its own OK closed it again) */
static int key(int k) {
  int rows = rows_of(), C = SGC; int z0 = S.zone, kr0 = S.kr, kc0 = S.kc, si0 = S.si, ri0 = S.ri;
  if (S.typing) { /* the system keyboard: Enter to the results, Backspace a letter (none left: done), an arrow done */
    if (k == K_OK) { kbd_stop(); if (S.items.n && !S.staged && !S.livePending) { S.zone = S.visible ? 2 : 3; S.ri = 0; } return 1; }
    if (k == K_BACK) { if (S.q[0]) { type_key(NK + 1); return 1; } kbd_stop(); return 1; }
    kbd_stop(); }
  if (S.zone == 0 && S.kr < 0) { /* the bar's keyboard button */
    if (k == K_OK) { kbd_start(); return 1; }
    if (k == K_DOWN) { S.kr = 0; return 1; }
    if (k == K_UP) { topnav_focus(); return 1; }
    if (k == K_BACK) return 0;
    nudge_start(&S.nudge, k); return 1; }
  if (S.zone == 0) {
    if (k == K_LEFT) { if (S.kr == rows) S.kc = S.kc >= 2 ? S.kc - 2 : 0; else S.kc = S.kc > 0 ? S.kc - 1 : 0; }
    else if (k == K_RIGHT) { int edge = S.kr == rows ? S.kc >= 4 : S.kc >= SCOLS - 1; if (edge) { if (S.items.n && !S.staged && !S.livePending) { S.zone = S.link[0] ? 2 : 3; S.ri = 0; } else if (S.nsug) { S.zone = 1; S.si = 0; } } else S.kc = S.kc + (S.kr == rows ? 2 : 1) < SCOLS ? S.kc + (S.kr == rows ? 2 : 1) : SCOLS - 1; }
    else if (k == K_UP) { if (S.kr > 0) S.kr--; else S.kr = -1; } /* (the top row: up to the bar's keyboard button) */
    else if (k == K_DOWN) { if (S.kr < rows) S.kr++; }
    else if (k == K_OK) type_key(key_at(S.kr, S.kc));
    else if (k == K_BACK) return 0;
    if (k != K_OK && z0 == S.zone && kr0 == S.kr && kc0 == S.kc) nudge_start(&S.nudge, k); /* the key with its ring */
  } else if (S.zone == 3) {
    if (k == K_BACK || (k == K_LEFT && !S.tab)) S.zone = 0;
    else if (k == K_LEFT || k == K_RIGHT) {
      int step = k == K_LEFT ? -1 : 1;
      for (int t = S.tab + step; t >= 0 && t < NTABS; t += step)
        if (S.count[t] || !t) { select_tab(t); break; }
    } else if (k == K_UP) topnav_focus();
    else if (k == K_DOWN && S.nsug) { S.zone = 1; S.si = 0; }
    else if ((k == K_DOWN || k == K_OK) && S.visible) { S.zone = 2; S.ri = 0; }
  } else if (S.zone == 1) {
    if (k == K_LEFT) { if (S.si > 0) S.si--; else S.zone = 0; }
    else if (k == K_RIGHT) { if (S.si < S.nsug - 1) S.si++; }
    else if (k == K_DOWN) { if (S.items.n && !S.staged && !S.livePending) { S.zone = S.visible ? 2 : 3; S.ri = 0; } }
    else if (k == K_UP) { if (S.items.n && !S.staged) S.zone = 3; else topnav_focus(); return 1; }
    else if (k == K_OK) { snprintf(S.q, sizeof S.q, "%.40s", S.sug[S.si]); S.livePending = 0; live(); }
    else if (k == K_BACK) { S.zone = 0; return 1; }
    if (k != K_OK && z0 == S.zone && si0 == S.si) nudge_start(&S.nudge, k);
  } else {
    int r = S.ri / C, c = S.ri % C;
    if (k == K_LEFT) { if (c > 0) S.ri--; else S.zone = 0; }
    else if (k == K_RIGHT) { if (c < C - 1 && S.ri < S.visible - 1) S.ri++; }
    else if (k == K_UP) { if (r > 0) S.ri -= C; else if (S.nsug) S.zone = 1; else if (!S.link[0]) S.zone = 3; }
    else if (k == K_DOWN) { if (S.ri + C < S.visible) S.ri += C; else if (r < (S.visible - 1) / C) S.ri = S.visible - 1; }
    else if (k == K_OK) { const Item *it = &S.items.items[S.view[S.ri]]; if (is_lnk(it)) { play_link(); return 1; } if (is_coll(it)) { DetailParams dp; memset(&dp, 0, sizeof dp); dp.it = *it; app_go(SCR_SIM, &dp, 0); } else app_open_item(it); return 1; }
    else if (k == K_BACK) { S.zone = 0; return 1; }
    if (z0 == S.zone && ri0 == S.ri) nudge_start(&S.nudge, k);
  }
  return 1;
}
static void key_rect(int ki, float *x, float *y, float *w) {
  float kx = LEFT_X, ky = TOP_Y + 76 + 18;
  if (ki < NK) { *x = kx + (ki % SCOLS) * 92; *y = ky + (ki / SCOLS) * 74; *w = 84; }
  else { *x = kx + (ki - NK) * 184; *y = ky + rows_of() * 74; *w = 176; }
  if (app_rtl()) *x = SB_W - *x - *w;
}
/* the text art of the results around the focus, for their pages (drawn there at 520x175): ready when one opens */
static void logos_ahead(void) { static double at0; double now = app_now(); if (now - at0 < 0.5 || S.zone != 2) return; at0 = now;
  for (int i = S.ri - SGC; i <= S.ri + SGC; i++) { if (i < 0 || i >= S.visible) continue; char lu[512]; sb_logo_of(&S.items.items[S.view[i]], lu, sizeof lu); if (lu[0]) img_prefetch_pri(lu, 520, 175); } }
static void tick(float dt) {
  { static unsigned seen; unsigned h = httpd_hits(); if (h != seen) { if (seen && SCR == SCR_SEARCH) app_glow_kick(); seen = h; } } /* the phone opened the page: the glows feel it */
  logos_ahead();
  timer_tick(&S.in, dt); nudge_tick(&S.nudge, dt); tween_tick(&S.kfx, dt); tween_tick(&S.caretX, dt); tween_tick(&S.kfy, dt); tween_tick(&S.kfw, dt); tween_tick(&S.sugX, dt); ring_tick(&S.ring, dt); tween_tick(&S.gridY, dt);
  if (S.livePending && app_now() >= S.liveAt) { S.livePending = 0; live(); }
  if (S.catPending && app_now() >= S.catAt) { S.catPending = 0; cat_go(); }
  if (S.staged && S.topDone && S.firstAt > 0 && app_now() - S.firstAt >= 0.9) merge(); /* (a slow catalog never holds the rest back) */
  load_more();
  phone_tick(); kbd_open_tick();
  int act = !topNav.active;
  float x, y, w; key_rect(key_at(S.kr, S.kc), &x, &y, &w);
  if (!S.kfShown) { tween_set(&S.kfx, x); tween_set(&S.kfy, y); tween_set(&S.kfw, w); S.kfShown = 1; } else { tween_to(&S.kfx, x, 0.14f, EASE_OUT); tween_to(&S.kfy, y, 0.14f, EASE_OUT); tween_to(&S.kfw, w, 0.14f, EASE_OUT); }
  int row = S.ri / SGC; tween_to(&S.gridY, -(row > 1 ? (row - 1) * SPITCH : 0), 0.3f, EASE_OUT);
  if (act && S.zone == 2 && S.ri < S.visible) { float gx = (app_rtl() ? SB_W - RIGHT_X - 236 - (S.ri % SGC) * 272 : RIGHT_X + (S.ri % SGC) * 272), gy = row * SPITCH; ring_to(&S.ring, gx, gy, 0); } else ring_hide(&S.ring);
}
static void ptr_off(void) { if (topNav.active) topNav.active = 0; }
static void key_focus(int ki, int b) { (void)b; int kr = ki < NK ? ki / SCOLS : rows_of(), kc = ki < NK ? ki % SCOLS : (ki - NK) * 2; ptr_off(); if (S.typing) kbd_stop(); if (S.zone != 0 || S.kr != kr || S.kc != kc) { S.zone = 0; S.kr = kr; S.kc = kc; } }
static void sug_focus(int i, int b) { (void)b; ptr_off(); if (S.zone != 1 || S.si != i) { S.zone = 1; S.si = i; } }
static void tab_focus(int i, int b) {
  (void)b; ptr_off(); S.zone = 3;
  if (S.tab != i) select_tab(i);
}
static void res_focus(int i, int b) { (void)b; ptr_off(); if (S.zone != 2 || S.ri != i) { S.zone = 2; S.ri = i; } }
static void draw(void) {
  int rtl = app_rtl(); float ia = ease_apply(EASE_CSS_EASE, timer_x(&S.in)), iy = 22 * (1 - ia); int act = !topNav.active;
  gfx_opacity_push(S.in.on ? ia : 1); gfx_offset_push(0, S.in.on ? iy : 0); /* the pieces rise in; the grid only fades (its own scroll stays) */
  /* the query box */
  const float QW = 552 - 76 - 12; /* the field, then its keyboard button */
  float qx = rtl ? SB_W - LEFT_X - QW : LEFT_X, qy = TOP_Y;
  gfx_rrect(qx, qy, QW, 76, 20, WHITE_A(S.typing ? 26 : 18)); gfx_ring(qx, qy, QW, 76, 20, S.typing ? 2 : 1, S.typing ? col_alpha(ACC2 | 0xff000000u, 0.85f) : WHITE_A(26)); /* (typed into: its edge lit) */
  hit_add(qx, qy, QW, 76, kbd_tap, NULL, 0, 0); /* (#87: clicking the search field also focuses/opens the keyboard) */
  icon_draw("search_box", rtl ? qx + QW - 24 - 32 : qx + 24, qy + 22, 32, WHITE_A(153));
  { float bx = rtl ? SB_W - LEFT_X - 552 : LEFT_X + QW + 12; int bf = act && S.zone == 0 && S.kr < 0 && !S.typing;
    if (bf) gfx_rrect(bx, qy, 76, 76, 20, ACC); else { gfx_rrect(bx, qy, 76, 76, 20, WHITE_A(S.typing ? 30 : 18)); gfx_ring(bx, qy, 76, 76, 20, 1, WHITE_A(26)); }
    icon_draw("kbd", bx + 76 / 2 - 18, qy + 76 / 2 - 18, 36, bf ? ACC_FG : WHITE_A(S.typing ? 255 : 200)); hit_add(bx, qy, 76, 76, kbd_tap, NULL, 0, 0); }
  float tx = rtl ? qx + QW - 24 - 32 - 16 : qx + 24 + 32 + 16, th = text_line_height(32);
  /* the text cursor: rounded, gliding to where the next letter goes, solid while typing, else a soft slow breath */
  float cw = 0;
  if (S.q[0]) cw = text_draw(S.q, tx, qy + (76 - th) / 2, 32, 600, WHITE_A(255), 0, QW - 120, rtl ? ALIGN_RIGHT : ALIGN_LEFT);
  else text_draw(T("Search films and series"), rtl ? tx - 14 : tx + 14, qy + (76 - th) / 2, 32, 500, WHITE_A(133), 0, QW - 120, rtl ? ALIGN_RIGHT : ALIGN_LEFT);
  { float want = S.q[0] ? cw + 4 : 0; if (S.caretX.to != want) { if (!S.caretSeen) tween_set(&S.caretX, want); else tween_to(&S.caretX, want, 0.12f, EASE_OUT); S.caretAt = app_now(); } S.caretSeen = 1;
    double since = app_now() - S.caretAt; float ca = S.typing || since < 0.6 ? 1 : 0.35f + 0.65f * (0.5f + 0.5f * cosf((float)((since - 0.6) * 6.2832 / 1.1)));
    float cx = rtl ? tx - S.caretX.v - 3 : tx + S.caretX.v; gfx_rrect(cx, qy + 20, 3, 36, 1.5f, col_alpha(ACC2 | 0xff000000u, ca)); }
  /* the keyboard: the accent block slides under the focused key */
  for (int i = 0; i < NK + 3; i++) { float x, y, w; key_rect(i, &x, &y, &w); hit_add(x, y, w, 66, key_focus, NULL, i, 0); gfx_rrect(x, y, w, 66, 14, WHITE_A(15)); } /* every key's plate, under the accent too: no hole where it glides to */
  if (act && S.zone == 0 && S.kr >= 0 && !S.typing) { gfx_offset_push(nudge_x(&S.nudge), nudge_y(&S.nudge)); gfx_rrect(S.kfx.v, S.kfy.v, S.kfw.v, 66, 14, ACC); gfx_offset_pop(); } /* (not while the bar's button or the system keyboard has it) */
  for (int i = 0; i < NK + 3; i++) { float x, y, w; key_rect(i, &x, &y, &w); int f = act && S.zone == 0 && key_at(S.kr, S.kc) == i;
    float nx = f ? nudge_x(&S.nudge) : 0, ny = f ? nudge_y(&S.nudge) : 0;
    uint32_t fg = f ? ACC_FG : WHITE_A(219);
    if (i < NK) { char s[2] = { (char)(SKEYS[i] >= 'a' ? SKEYS[i] - 32 : SKEYS[i]), 0 }; text_draw(s, x + w / 2 + nx, y + (66 - text_line_height(28)) / 2 + ny, 28, 700, fg, 0, 0, ALIGN_CENTER); }
    else if (i == NK + 2) text_draw(T("Clear"), x + w / 2 + nx, y + (66 - text_line_height(24)) / 2 + ny, 24, 700, fg, 0.4f, w - 16, ALIGN_CENTER);
    else if (i == NK) text_draw(T("Space"), x + w / 2 + nx, y + (66 - text_line_height(24)) / 2 + ny, 24, 700, fg, 0.4f, w - 16, ALIGN_CENTER);
    else icon_draw("backspace", x + w / 2 - 15 + nx, y + 18 + ny, 30, fg); }
  /* the QR for typing on the phone, under the keyboard (the code only where the TV has a network address) */
  if (S.qrOk) { float qy = TOP_Y + 76 + 18 + (rows_of() + 1) * 74 + 30, qx = rtl ? SB_W - LEFT_X - 150 : LEFT_X;
    if (!qr_draw(S.qrUrl, qx, qy, 150, 14, 8)) gfx_rrect(qx, qy, 150, 150, 14, WHITE_A(20));
    const char *t1 = T("Type on your phone"), *t2 = T("Scan with your phone's camera, then type there"); float tw = 552 - 150 - 22, lh2 = 31;
    static int n2; static unsigned n2Lg; if (n2Lg != i18n_gen()) { n2Lg = i18n_gen(); n2 = text_wrap_count(t2, tw, 3, 23, 400, 0); } /* once per language */
    float th = text_line_height(24) + 6 + n2 * lh2, ty = qy + 75 - th / 2, tx = rtl ? qx - 22 : qx + 150 + 22;
    text_draw(t1, tx, ty, 24, 700, WHITE_A(255), 0, tw, rtl ? ALIGN_RIGHT : ALIGN_LEFT);
    text_draw_wrapped(t2, tx, ty + text_line_height(24) + 6 + (lh2 - text_line_height(23)) / 2, tw, 3, 23, 400, WHITE_A(191), 0, rtl ? ALIGN_RIGHT : ALIGN_LEFT, lh2); }
  /* the right side: hint, suggestions, the grid */
  float rx = rtl ? SB_W - RIGHT_X : RIGHT_X, ry = TOP_Y; int al = rtl ? ALIGN_RIGHT : ALIGN_LEFT;
  if (S.q[0] && (S.livePending || S.staged || (!S.items.n && !S.final))) {
    float lx = rtl ? rx - 220 : rx, ly = ry + 14; gfx_rrect(lx, ly, 220, 3, 2, WHITE_A(31)); gfx_clip_push(lx, ly, 220, 3);
    float ph = fmodf((float)app_now() / 1.1f, 1), p = ease_apply(EASE_IN_OUT, ph), sx = lx + 220 * 0.4f * (-1 + 3.5f * p);
    gfx_rrect_h(sx, ly, 44, 3, 2, col_alpha(ACC2, 0), ACC2); gfx_rrect_h(sx + 44, ly, 44, 3, 2, ACC2, col_alpha(ACC2, 0)); gfx_clip_pop(); }
  else if (S.items.n && !S.link[0] && !S.livePending) {
    const char *labels[] = { T("All"), T("Movies"), T("Series"), T("Anime"), T("Related") };
    float width = GRID_W / NTABS, dx = 0;
    for (int t = 0; t < NTABS; t++) {
      if (t && !S.count[t]) continue;
      float x = rtl ? rx - dx - width : rx + dx;
      int focus = act && S.zone == 3 && S.tab == t;
      char label[128]; snprintf(label, sizeof label, "%s  %d", labels[t], S.count[t]);
      hit_add(x, ry - 6, width - 8, 42, tab_focus, NULL, t, 0);
      gfx_rrect(x, ry - 6, width - 8, 42, 21, focus ? WHITE_A(255) : WHITE_A(S.tab == t ? 65 : 18));
      text_draw(label, x + (width - 8) / 2, ry, 23, 600, focus ? RGB(17,17,17) : WHITE_A(240), 0, width - 24, ALIGN_CENTER);
      dx += width;
    }
  }
  else if (S.drawn) { static char h[160], hq[48]; static int hn = -1; static unsigned hLg; /* the hint line: made when the query, the results or the language change */
    int hs = S.items.n ? 1 : S.allFailed ? 2 : 0;
    if (hLg != i18n_gen() || hn != hs || strcmp(hq, S.shownQ)) { hLg = i18n_gen(); hn = hs; snprintf(hq, sizeof hq, "%s", S.shownQ);
      if (!S.q[0]) snprintf(h, sizeof h, "%s", T("Type to search films and series")); else if (hs == 2) snprintf(h, sizeof h, "%s", T("Search is unavailable right now. Try again in a moment"));
      else snprintf(h, sizeof h, "%s", T1(S.items.n ? "Results for “{q}”" : "No results for “{q}”", "q", S.shownQ)); }
    text_draw(h, rx, ry, 24, 600, WHITE_A(191), 0, GRID_W, al); }
  ry += text_line_height(24) + 18;
  if (S.nsug) { float cx = 0, xs[6], ws[6]; static char sw[6][128]; static float swW[6]; /* each suggestion measured once */
    for (int i = 0; i < S.nsug; i++) { if (strcmp(sw[i], S.sug[i])) { snprintf(sw[i], sizeof sw[i], "%s", S.sug[i]); swW[i] = text_width(S.sug[i], 24, 600, 0); } ws[i] = swW[i] + 40; if (ws[i] > 340) ws[i] = 340; xs[i] = cx; cx += ws[i] + 12; }
    float want = S.sugX.v; if (S.zone == 1) { float L = xs[S.si] + want; if (L < 0) want -= L; else if (L + ws[S.si] > GRID_W) want -= L + ws[S.si] - GRID_W; } tween_to(&S.sugX, want, 0.25f, EASE_OUT); /* the focused one whole */
    gfx_clip_push(rtl ? rx - GRID_W : rx, ry, GRID_W, 60);
    for (int i = 0; i < S.nsug; i++) { int f = act && S.zone == 1 && i == S.si; float x = rtl ? rx - xs[i] - S.sugX.v - ws[i] : rx + xs[i] + S.sugX.v, h = 20 + text_line_height(24);
      float nx = f ? nudge_x(&S.nudge) : 0; hit_add(x, ry, ws[i], h, sug_focus, NULL, i, 0); gfx_rrect(x + nx, ry, ws[i], h, 24, f ? WHITE_A(255) : WHITE_A(18)); text_draw(S.sug[i], x + 20 + nx, ry + 10, 24, 600, f ? RGB(17, 17, 17) : WHITE_A(209), 0, ws[i] - 40, ALIGN_LEFT); }
    gfx_clip_pop(); ry += 60; }
  gfx_offset_pop(); gfx_offset_push(0, 0); /* the grid: no rise, it only fades in with the screen */
  if (S.livePending || S.staged) { gfx_offset_pop(); gfx_opacity_pop(); return; }
  if (!S.visible && S.items.n && S.final)
    text_draw(T1("No results for “{q}”", "q", S.shownQ), rx, ry + 16, 24, 600, WHITE_A(191), 0, GRID_W, al);
  float gy = ry + 10; gfx_clip_push(rtl ? rx - GRID_W - 22 : rx - 22, gy - 8, GRID_W + 44, 828); /* (room for the focused poster to grow) */
  gfx_opacity_push(1); gfx_offset_push(nudge_x(&S.nudge) * (S.zone == 2), nudge_y(&S.nudge) * (S.zone == 2) + gy + 12 + S.gridY.v);
  int fi = act && S.zone == 2 && S.ri < S.visible ? S.ri : -1; float hp = app_hold_progress(); double now = app_now();
  /* the posters show in reading order: each once it is in and the one before it shows (1.2 s after the results came,
     whatever is in shows), 50 ms apart, so they never land scattered */
  int first = (int)(-S.gridY.v / SPITCH) - 1; if (first < 0) first = 0;
  first *= SGC;
  int end = first + 5 * SGC; if (end > S.visible) end = S.visible;
  GLuint tex[SMAX]; const char *srcs[SMAX];
  for (int i = first; i < end; i++) { const Item *it = &S.items.items[S.view[i]]; const TmdbLoc *L = is_coll(it) || is_lnk(it) ? NULL : tmdb_loc(it->type, it->id, 1); /* translated poster and name, in place when they land */
    srcs[i] = is_lnk(it) ? "" : L && L->poster && L->poster[0] ? L->poster : S.pu[S.view[i]]; tex[i] = srcs[i][0] ? img_get_shaped(srcs[i], 236, 354, 16, 0) : 0;
    int in = tex[i] || !srcs[i][0] || img_shaped_failed(srcs[i], 236, 354, 16, 0);
    if (!S.reveal[S.view[i]] && in) { double prev = i ? S.reveal[S.view[i - 1]] : 0; if (i == first || prev > 0 || now - S.swapAt > 1.2) S.reveal[S.view[i]] = fmax(fmax(now, S.born[S.view[i]]), prev + 0.05); } }
  for (int pass = 0; pass < 2; pass++) for (int i = first; i < end; i++) { if ((i == fi) != pass) continue; /* the focused poster last, over its neighbours as it grows */
    float x, y; slot_xy(i, &x, &y); const Item *it = &S.items.items[S.view[i]]; const TmdbLoc *L = is_coll(it) || is_lnk(it) ? NULL : tmdb_loc(it->type, it->id, 1);
    float ba = (float)((now - S.born[S.view[i]]) / 0.24); if (ba <= 0) continue; ba = ba >= 1 ? 1 : 1 - powf(1 - ba, 2); if (ba < 1) gfx_opacity_push(ba); /* (its own fade, once, after the one before) */
    if (pass) x += app_card_shake_dx(); /* (a collection held: it shakes softly) */
    unsigned long long lk = lift_key(&S, S.view[i]); lift_begin(lk, pass, pass && !is_coll(it) ? hp : 0, x, y, 236, 354, 16);
    float ra = S.reveal[S.view[i]] > 0 ? (float)((now - S.reveal[S.view[i]]) / 0.22) : 0; ra = ra <= 0 ? 0 : ra >= 1 ? 1 : ra * ra * (3 - 2 * ra);
    int gone = !srcs[i][0] || (tex[i] == 0 && img_shaped_failed(srcs[i], 236, 354, 16, 0)); /* (no poster to be had: its stand-in, never an empty card) */
    if (is_lnk(it)) { char nm[200]; link_label(nm, sizeof nm); /* a link: the play mark on the app's glass, what it is under it */
      gfx_rrect(x, y, 236, 354, 16, WHITE_A(pass ? 40 : 24)); gfx_ring(x, y, 236, 354, 16, 1.2f, WHITE_A(40));
      gfx_circle(x + 118, y + 140, 50, pass ? WHITE_A(245) : WHITE_A(60)); icon_draw("play", x + 118 - 22 + 4, y + 140 - 22, 44, pass ? RGBA(18, 17, 26, 255) : WHITE_A(240));
      text_draw_wrapped(nm, x + 118, y + 224, 196, 3, 22, 600, WHITE_A(220), 0, ALIGN_CENTER, 28); }
    else if (gone && ra > 0) card_standin(it, x, y, 236, 354, 16, 0, is_coll(it) ? 44 : 0); /* (a collection: its tag stays clear) */
    else if (ra < 1 && !is_lnk(it)) { if (gone) ph_surface(x, y, 236, 354, 16); else ph_picture(0, x, y, 236, 354, 16, WHITE_A(255)); } /* (its turn not come: the waiting surface) */
    if (ra > 0 && tex[i]) { if (ra < 1) gfx_opacity_push(ra); ph_picture(tex[i], x, y, 236, 354, 16, WHITE_A(255)); if (ra < 1) gfx_opacity_pop(); }
    if (is_coll(it)) { const char *tg = T("Collection"); float fs = 18, tw = text_width(tg, fs, 700, 0.2f), h = 32, w = 12 + 8 + 8 + tw + 12, px = rtl ? x + 236 - 12 - w : x + 12, py = y + 354 - 12 - h; /* a collection: the app's glass tag on its poster */
      gfx_rrect(px, py, w, h, h / 2, BLACK_A(165)); gfx_ring(px, py, w, h, h / 2, 1.2f, WHITE_A(44)); gfx_circle(px + 12 + 4, py + h / 2, 4, ACC2 | 0xff000000u); text_draw(tg, px + 12 + 8 + 8, py + (h - text_line_height(fs)) / 2, fs, 700, WHITE_A(240), 0.2f, 0, ALIGN_LEFT); }
    if (pass && hp > 0 && !is_coll(it)) hold_trace_draw(x, y, 236, 354, 16, ease_apply(EASE_IN_OUT, hp));
    lift_end(lk, x, y, 236, 354, 16);
    hit_add(x, y, 236, 354 + 12 + 32, res_focus, NULL, i, 0); text_draw(L && L->name && L->name[0] ? L->name : it->name, rtl ? x + 236 - 2 : x + 2, y + 354 + 12, 25, 600, pass ? WHITE_A(255) : WHITE_A(217), 0, 232, al); if (ba < 1) gfx_opacity_pop(); }

  gfx_offset_pop(); gfx_opacity_pop(); gfx_clip_pop();
  gfx_offset_pop(); gfx_opacity_pop();
}
/* another person now (Who's watching): what the one before searched goes, never shown to the next (a child's profile
   was shown the grown-up's results, kept for when Search opens again) */
void search_forget(void) { if (!S.q[0] && !S.link[0] && !S.items.n) return; S.q[0] = 0; S.link[0] = 0; S.livePending = 0; live(); }
void search_dev_query(const char *q) { snprintf(S.q, sizeof S.q, "%.40s", q); S.livePending = 0; live(); } /* (development: SB_OPEN="search:dune") */
Screen searchScreen = { enter, leave, key, tick, draw, focused, NULL, text_in };
/* "Play on TV" on the phone's page: the link plays at once, wherever the app is (only links sent after the page's
   server started on this run; one a second at most is looked at) */
void search_link_tick(void) {
  static int seen = -1; static double at; double now = app_now(); if (now - at < 0.5) return; at = now;
  char u[2100]; int sq = httpd_play_link(seen < 0 ? 0 : seen, u, sizeof u); if (seen < 0) { seen = sq; return; }
  if (sq <= seen) return; seen = sq; snprintf(S.link, sizeof S.link, "%s", u); app_glow_kick();
  fprintf(stderr, "[search] a playback link from the phone: played\n"); linkPhone = 1; play_link(); }

