/* Stremio Claude: the streaming platforms. A row of round badges on Home (each platform's own icon, as TMDB lists the
   ones of this country) and a page for each, as if the platform's own app were open: its Top 10 films and series of
   the moment, what is new, the best rated and its genres, every list asked of TMDB for that platform in this country.
   The titles open as any other (their IMDb id first), and the addons play them. */
#include "core/platforms.h"
#include "core/kids.h"
#include "core/tmdb.h"
#include "core/jwrank.h"
#include "core/i18n.h"
#include "core/app.h"
#include "platform/plat.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static PlatformParams cur;

/* ---- each platform's look (Stremio Claude): its page in its own colours, as its app shows them: the page, the light
   behind the title, the accent the focus takes, and its cards' shape (16:9 where the app shows wide art) ---- */
static const PlatTheme THEMES[] = { /* rank: how its Top 10 draws its figures (RANK_*); look: whose rows and names (LOOK_*) */
  { 8,    0x141414, 0x000000, 0xE50914, 1, "Netflix",        RANK_OUTLINE, LOOK_NETFLIX },  /* black, Netflix red */
  { 1796, 0x141414, 0x000000, 0xE50914, 1, "Netflix",        RANK_OUTLINE, LOOK_NETFLIX },
  { 337,  0x1A1D29, 0x0E0F17, 0x0063E5, 1, "Disney+",        RANK_SOLID,   LOOK_DISNEY },   /* deep navy, Disney blue */
  { 1899, 0x0B0B14, 0x1B1046, 0x2F5BFF, 1, "HBO Max",        RANK_ACCENT,  LOOK_MAX },      /* near black under a blue-violet glow */
  { 384,  0x0B0B14, 0x1B1046, 0x2F5BFF, 1, "HBO Max",        RANK_ACCENT,  LOOK_MAX },
  { 119,  0x0F171E, 0x0B1216, 0x1A98FF, 1, "Prime Video",    RANK_SOLID,   LOOK_PRIME },    /* dark slate, Prime blue */
  { 9,    0x0F171E, 0x0B1216, 0x1A98FF, 1, "Prime Video",    RANK_SOLID,   LOOK_PRIME },
  { 350,  0x000000, 0x111114, 0xF2F2F7, 1, "Apple TV+",      RANK_SOLID,   LOOK_APPLE },    /* black and white */
  { 149,  0x07162A, 0x020A16, 0x019DF4, 1, "Movistar Plus+", RANK_ACCENT,  LOOK_OTHER },    /* night blue, Movistar blue */
  { 2241, 0x07162A, 0x020A16, 0x019DF4, 1, "Movistar Plus+", RANK_ACCENT,  LOOK_OTHER },
  { 283,  0x141519, 0x000000, 0xF47521, 0, "Crunchyroll",    RANK_ACCENT,  LOOK_ANIME },    /* black, Crunchyroll orange, posters */
  { 531,  0x0A1A3D, 0x040B1C, 0x0064FF, 1, "Paramount+",     RANK_SOLID,   LOOK_OTHER },    /* Paramount blue */
  { 15,   0x0B0C0F, 0x000000, 0x1CE783, 1, "Hulu",           RANK_SOLID,   LOOK_OTHER },    /* black, Hulu green */
  { 386,  0x000000, 0x0E0E0E, 0xF5C518, 1, "Peacock",        RANK_SOLID,   LOOK_OTHER },    /* black, gold */
  { 1773, 0x0B0B2A, 0x05051A, 0x6B4BFF, 1, "SkyShowtime",    RANK_ACCENT,  LOOK_OTHER },    /* indigo */
  { 63,   0x101010, 0x000000, 0xE30613, 0, "Filmin",         RANK_ACCENT,  LOOK_OTHER },    /* black, red, posters */
};
const PlatTheme *platform_theme(int id) { for (size_t i = 0; i < sizeof THEMES / sizeof THEMES[0]; i++) if (THEMES[i].id == id) return &THEMES[i]; return NULL; }

const PlatformParams *platform_current(void) { return &cur; }

static void place(char *lang, size_t lc, char *reg, size_t rc) {
  const char *l = plat_ui_locale(); if (!l || !*l) l = "en-US";
  snprintf(lang, lc, "%s", l); char *u = strchr(lang, '_'); if (u) *u = '-';
  const char *d = strchr(lang, '-'); snprintf(reg, rc, "%s", d && strlen(d + 1) == 2 ? d + 1 : "US");
  const char *g = jw_region(); if (g && g[0]) snprintf(reg, rc, "%s", g); /* (Stremio Claude: the country of this connection, as the platforms' own apps go by it) */
}
static void ago(char *out, size_t cap, int days) { time_t t = time(NULL) - (time_t)days * 86400; struct tm tm; gmtime_r(&t, &tm); strftime(out, cap, "%Y-%m-%d", &tm); }

static void def(CatalogDef *d, const char *title, const char *type, const char *path, const char *key, int skip, int top10) {
  memset(d, 0, sizeof *d); snprintf(d->title, sizeof d->title, "%s", title); snprintf(d->type, sizeof d->type, "%s", type);
  snprintf(d->url, sizeof d->url, "tmdbk:%s", path); snprintf(d->path, sizeof d->path, "%s", d->url); snprintf(d->key, sizeof d->key, "%s", key); d->skip = skip; d->top10 = top10;
  { const PlatTheme *t = key[0] == 'p' && key[1] >= '0' && key[1] <= '9' && cur.id ? platform_theme(cur.id) : NULL; if (t && t->wide && !top10) d->wide = 1; } } /* (a platform's page, p<id>_: its own card shape; never Home's row of badges, plat_row) */


/* ---- without a TMDB key: the same platforms from the free Streaming Catalogs addon (no key, by country) ---- */
/* each platform: its TMDB provider id (the same "plat:<id>" cards and page as with TMDB), the addon's code and TMDB's
   logo (TMDB's pictures need no key) */
static const struct { int id; const char *code, *name, *logo; } OFFP[] = {
  { 8, "nfx", "Netflix", "/pbpMk2JmcoNnQwx5JGpXngfoWtp.jpg" }, { 337, "dnp", "Disney Plus", "/7rwgEs15tFwyR9NPQ5vpzxTj19Q.jpg" },
  { 1899, "hbm", "HBO Max", "/jbe4gVSfRlbPTdESXhEKpornsfu.jpg" }, { 119, "amp", "Amazon Prime Video", "/pvske1MyAoymrs5bguRfVqYiM9a.jpg" },
  { 350, "atp", "Apple TV+", "/2E03IAZsX4ZaUqM7tXlctEPMGWS.jpg" }, { 149, "mp9", "Movistar Plus+", "/jse4MOi92Jgetym7nbXFZZBI6LK.jpg" },
  { 283, "cru", "Crunchyroll", "/fzN5Jok5Ig1eJ7gyNGoMhnLSCfh.jpg" }, { 531, "pmp", "Paramount Plus", "/xbhHHa1YgtpwhC8lb1NQ3ACVcLd.jpg" },
  { 15, "hlu", "Hulu", "/zxrVdFjIjLqkfnwyghnfywTn3Lh.jpg" }, { 386, "pcp", "Peacock", "/8VCV78prwd9QzZnEm0ReO6bERDa.jpg" } };
#define NOFFP (int)(sizeof OFFP / sizeof OFFP[0])
/* which of them each country has (the addon's own lists); any other country: the ones nearly everywhere */
static const char *off_codes(const char *reg) {
  static const struct { const char *reg, *codes; } C[] = { { "ES", "nfx,dnp,hbm,amp,atp,mp9,cru" }, { "US", "nfx,dnp,hbm,amp,atp,cru,pmp,hlu,pcp" },
    { "GB", "nfx,dnp,hbm,amp,atp,cru" }, { "BR", "nfx,dnp,hbm,amp,atp,cru,pmp" }, { "IN", "nfx,amp,atp,cru" }, { "TR", "nfx,dnp,hbm,amp,cru" },
    { "NL", "nfx,dnp,hbm,amp,atp,cru" }, { "DE", "nfx,dnp,hbm,amp,atp,cru" }, { "FR", "nfx,dnp,hbm,amp,atp" } };
  for (size_t i = 0; i < sizeof C / sizeof C[0]; i++) if (!strcmp(C[i].reg, reg)) return C[i].codes;
  return "nfx,dnp,hbm,amp,atp,cru"; }
static int off_has(const char *codes, const char *code) { size_t n = strlen(code); for (const char *p = codes; (p = strstr(p, code)); p += n) if ((p == codes || p[-1] == ',') && (p[n] == ',' || !p[n])) return 1; return 0; }
/* the addon's address for this country: its setup ("codes::REG:time:0:0:") in base64 */
static void off_base(char *out, size_t cap) {
  char lang[24], reg[8]; place(lang, sizeof lang, reg, sizeof reg); char cfg[160]; snprintf(cfg, sizeof cfg, "%s::%s:1764160000000:0:0:", off_codes(reg), reg);
  static const char *A = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/"; char b[256]; size_t n = strlen(cfg), o = 0;
  for (size_t i = 0; i < n && o + 5 < sizeof b; i += 3) { unsigned v = (unsigned char)cfg[i] << 16 | (i + 1 < n ? (unsigned char)cfg[i + 1] << 8 : 0) | (i + 2 < n ? (unsigned char)cfg[i + 2] : 0);
    b[o++] = A[v >> 18 & 63]; b[o++] = A[v >> 12 & 63]; b[o++] = i + 1 < n ? A[v >> 6 & 63] : '='; b[o++] = i + 2 < n ? A[v & 63] : '='; }
  b[o] = 0; char e[300]; size_t k = 0; for (size_t i = 0; b[i] && k + 4 < sizeof e; i++) { if (b[i] == '=') { memcpy(e + k, "%3D", 3); k += 3; } else if (b[i] == '+') { memcpy(e + k, "%2B", 3); k += 3; } else if (b[i] == '/') { memcpy(e + k, "%2F", 3); k += 3; } else e[k++] = b[i]; } e[k] = 0;
  snprintf(out, cap, "https://7a82163c306e-stremio-netflix-catalog-addon.baby-beamup.club/%s", e); }
/* the row of icons: written as TMDB would answer (provider_id, provider_name, logo_path), read back as any other */
int platforms_offline_json(char *out, size_t cap) {
  char lang[24], reg[8]; place(lang, sizeof lang, reg, sizeof reg); const char *codes = off_codes(reg); size_t o = 0; int n = 0;
  o += snprintf(out + o, cap - o, "{\"results\":[");
  for (int i = 0; i < NOFFP && o + 200 < cap; i++) if (off_has(codes, OFFP[i].code))
    o += snprintf(out + o, cap - o, "%s{\"provider_id\":%d,\"provider_name\":\"%s\",\"logo_path\":\"%s\",\"display_priority\":%d}", n++ ? "," : "", OFFP[i].id, OFFP[i].name, OFFP[i].logo, i);
  o += snprintf(out + o, cap - o, "]}"); return n; }
static int off_page(CatalogDef *out, int max) {
  int k = -1; for (int i = 0; i < NOFFP; i++) if (OFFP[i].id == cur.id) k = i; if (k < 0 || max < 2) return 0;
  char base[400], path[600], key[48]; off_base(base, sizeof base); const char *P = cur.name; int n = 0;
  const char *types[2] = { "movie", "series" };
  for (int t = 0; t < 2 && n < max; t++) { CatalogDef *d = &out[n++]; memset(d, 0, sizeof *d);
    snprintf(d->title, sizeof d->title, "%s", t ? T1("Series on {p}", "p", P) : T1("Films on {p}", "p", P)); snprintf(d->type, sizeof d->type, "%s", types[t]);
    snprintf(path, sizeof path, "%s/catalog/%s/%s", base, types[t], OFFP[k].code); snprintf(d->path, sizeof d->path, "%s", path); snprintf(d->url, sizeof d->url, "%s.json", path);
    snprintf(key, sizeof key, "po%d_%c", cur.id, t ? 's' : 'm'); snprintf(d->key, sizeof d->key, "%s", key); d->skip = 1; { const PlatTheme *th = platform_theme(cur.id); d->wide = th && th->wide; } }
  return n; }
int platforms_row(CatalogDef *out) {
  jw_geo_start(); /* (Stremio Claude: this connection's country, asked once, for the platforms' lists) */
  if (!tmdb_has_key()) { def(out, T("Platforms"), "platform", "o/", "plat_row", 0, 0); out->round = 1; return 1; } /* (no key: the addon's platforms) */
  char lang[24], reg[8], path[200]; place(lang, sizeof lang, reg, sizeof reg);
  snprintf(path, sizeof path, "p/watch/providers/movie?watch_region=%s&language=%s", reg, lang);
  def(out, T("Platforms"), "platform", path, "plat_row", 0, 0); out->round = 1; return 1;
}

/* the premieres: films reaching streaming in this country in the next weeks, and new series (their day on each card) */
int premieres_rows(CatalogDef *out, int max) {
  if (!tmdb_has_key() || max < 2) return 0;
  char lang[24], reg[8], a[16], b[16], c[16], path[480]; place(lang, sizeof lang, reg, sizeof reg); ago(a, sizeof a, 2); ago(b, sizeof b, -40); ago(c, sizeof c, 60);
  snprintf(path, sizeof path, "u/discover/movie?region=%s&with_release_type=4&release_date.gte=%s&release_date.lte=%s&sort_by=popularity.desc&language=%s", reg, a, b, lang);
  def(&out[0], T("Coming to streaming"), "movie", path, "prem_m", 0, 0); out[0].wide = 1;
  snprintf(path, sizeof path, "u/discover/tv?first_air_date.gte=%s&first_air_date.lte=%s&sort_by=popularity.desc&without_genres=10763,10767,10764&language=%s", a, b, lang);
  def(&out[1], T("New series premieres"), "series", path, "prem_s", 0, 0); out[1].wide = 1;
  (void)c; return 2;
}

/* ---- each platform's page as its own app lays it out (Stremio Claude, 1.7.0): its Top 10 of this country first, then what
   is new, trending, popular, acclaimed and its genres, with the names its app gives its rows. Every list is the real one
   of this country (core/jwrank.c): Netflix's official Top 10 from netflix.com, the others from JustWatch, no key needed.
   {p}: the platform, {c}: the country. kind: nf (Netflix's own Top 10), top, new, trd, pop, rat, gen; obj m films, s series */
typedef struct { const char *title, *kind; char obj; const char *genres; } LookRow;
static const LookRow L_NETFLIX[] = {
  { "Top 10 series in {c} this week", "nf", 's', "-" }, { "Top 10 films in {c} this week", "nf", 'm', "-" },
  { "New on {p}", "new", 's', "-" }, { "Trending Now", "trd", 's', "-" }, { "Popular on {p}", "pop", 'm', "-" }, { "Recently added films", "new", 'm', "-" },
  { "Binge-worthy series", "pop", 's', "-" }, { "Critically acclaimed films", "rat", 'm', "-" }, { "Crime TV shows", "gen", 's', "crm" }, { "Comedies", "gen", 'm', "cmy" },
  { "Action & adventure", "gen", 'm', "act" }, { "TV dramas", "gen", 's', "drm" }, { "Thrillers", "gen", 'm', "trl" }, { "Sci-fi & fantasy", "gen", 'm', "scf,fnt" },
  { "Critically acclaimed series", "rat", 's', "-" }, { "Horror films", "gen", 'm', "hrr" }, { "Romantic films", "gen", 'm', "rma" }, { "Anime", "gen", 's', "ani" },
  { "Comedy series", "gen", 's', "cmy" }, { "Documentaries", "gen", 'm', "doc" }, { "Docuseries", "gen", 's', "doc" }, { "Reality TV", "gen", 's', "rly" },
  { "Family films", "gen", 'm', "fml" }, { 0, 0, 0, 0 } };
static const LookRow L_PRIME[] = {
  { "Top 10 films in {c}", "top", 'm', "-" }, { "Top 10 series in {c}", "top", 's', "-" }, { "Recently added films", "new", 'm', "-" }, { "Recently added series", "new", 's', "-" },
  { "Popular films", "pop", 'm', "-" }, { "Popular series", "pop", 's', "-" }, { "Trending now", "trd", 'm', "-" }, { "Top rated on IMDb", "rat", 'm', "-" },
  { "Action and adventure films", "gen", 'm', "act" }, { "Comedy films", "gen", 'm', "cmy" }, { "Drama series", "gen", 's', "drm" }, { "Suspense films", "gen", 'm', "trl" },
  { "Science fiction films", "gen", 'm', "scf" }, { "Crime series", "gen", 's', "crm" }, { "Horror films", "gen", 'm', "hrr" }, { "Comedy series", "gen", 's', "cmy" },
  { "Romance films", "gen", 'm', "rma" }, { "Kids and family films", "gen", 'm', "fml,ani" }, { "Documentaries", "gen", 'm', "doc" }, { "Anime series", "gen", 's', "ani" },
  { 0, 0, 0, 0 } };
static const LookRow L_DISNEY[] = {
  { "Top 10 films in {c} today", "top", 'm', "-" }, { "Top 10 series in {c} today", "top", 's', "-" }, { "New to {p}", "new", 'm', "-" }, { "New series to {p}", "new", 's', "-" },
  { "Trending", "trd", 'm', "-" }, { "Popular films", "pop", 'm', "-" }, { "Popular series", "pop", 's', "-" }, { "Animation", "gen", 'm', "ani" },
  { "Family films", "gen", 'm', "fml" }, { "Action and adventure", "gen", 'm', "act" }, { "Sci-fi and fantasy", "gen", 'm', "scf,fnt" }, { "Comedy", "gen", 'm', "cmy" },
  { "Animated series", "gen", 's', "ani" }, { "Drama series", "gen", 's', "drm" }, { "Documentaries", "gen", 'm', "doc" }, { "Docuseries", "gen", 's', "doc" },
  { "Best rated", "rat", 'm', "-" }, { 0, 0, 0, 0 } };
static const LookRow L_MAX[] = {
  { "Today's top 10 series", "top", 's', "-" }, { "Today's top 10 films", "top", 'm', "-" }, { "Just added", "new", 's', "-" }, { "New films", "new", 'm', "-" },
  { "Trending", "trd", 's', "-" }, { "Popular series", "pop", 's', "-" }, { "Popular films", "pop", 'm', "-" }, { "Critically acclaimed series", "rat", 's', "-" },
  { "Critically acclaimed films", "rat", 'm', "-" }, { "Drama series", "gen", 's', "drm" }, { "Crime and mystery", "gen", 's', "crm,trl" }, { "Comedy series", "gen", 's', "cmy" },
  { "Action films", "gen", 'm', "act" }, { "Sci-fi and fantasy", "gen", 's', "scf,fnt" }, { "Horror films", "gen", 'm', "hrr" }, { "Animated series", "gen", 's', "ani" },
  { "Documentaries", "gen", 'm', "doc" }, { "Docuseries", "gen", 's', "doc" }, { "Family films", "gen", 'm', "fml" }, { "Reality TV", "gen", 's', "rly" }, { 0, 0, 0, 0 } };
static const LookRow L_APPLE[] = {
  { "Top chart: series", "top", 's', "-" }, { "Top chart: films", "top", 'm', "-" }, { "New releases", "new", 's', "-" }, { "New films", "new", 'm', "-" },
  { "Popular series", "pop", 's', "-" }, { "Popular films", "pop", 'm', "-" }, { "Acclaimed series", "rat", 's', "-" }, { "Drama series", "gen", 's', "drm" },
  { "Comedy series", "gen", 's', "cmy" }, { "Thrillers", "gen", 's', "trl,crm" }, { "Sci-fi series", "gen", 's', "scf" }, { "Documentaries", "gen", 'm', "doc" },
  { "Family films", "gen", 'm', "fml,ani" }, { 0, 0, 0, 0 } };
static const LookRow L_ANIME[] = {
  { "Top 10 anime in {c} today", "top", 's', "-" }, { "New episodes", "new", 's', "-" }, { "Most popular", "pop", 's', "-" }, { "Trending", "trd", 's', "-" },
  { "Best rated", "rat", 's', "-" }, { "Action", "gen", 's', "act" }, { "Comedy", "gen", 's', "cmy" }, { "Fantasy", "gen", 's', "fnt" }, { "Romance", "gen", 's', "rma" },
  { "Sci-fi", "gen", 's', "scf" }, { "Drama", "gen", 's', "drm" }, { "Anime films", "pop", 'm', "-" }, { 0, 0, 0, 0 } };
static const LookRow L_OTHER[] = {
  { "Top 10 films in {c} today", "top", 'm', "-" }, { "Top 10 series in {c} today", "top", 's', "-" }, { "New on {p}", "new", 'm', "-" }, { "New series on {p}", "new", 's', "-" },
  { "Trending on {p}", "trd", 'm', "-" }, { "Popular films", "pop", 'm', "-" }, { "Popular series", "pop", 's', "-" }, { "Best-rated films", "rat", 'm', "-" },
  { "Best-rated series", "rat", 's', "-" }, { "Action and adventure", "gen", 'm', "act" }, { "Comedy", "gen", 'm', "cmy" }, { "Drama series", "gen", 's', "drm" },
  { "Thrillers", "gen", 'm', "trl" }, { "Crime series", "gen", 's', "crm" }, { "Sci-fi and fantasy", "gen", 'm', "scf,fnt" }, { "Horror", "gen", 'm', "hrr" },
  { "Romance", "gen", 'm', "rma" }, { "Family films", "gen", 'm', "fml,ani" }, { "Documentaries", "gen", 'm', "doc" }, { 0, 0, 0, 0 } };
static const LookRow *look_rows(int look) { switch (look) { case LOOK_NETFLIX: return L_NETFLIX; case LOOK_PRIME: return L_PRIME; case LOOK_DISNEY: return L_DISNEY;
  case LOOK_MAX: return L_MAX; case LOOK_APPLE: return L_APPLE; case LOOK_ANIME: return L_ANIME; default: return L_OTHER; } }
static int key_platform(const char *key) { return key && key[0] == 'p' && key[1] >= '0' && key[1] <= '9' ? atoi(key + 1) : 0; }
int platform_rank_style(const char *key) { int id = key_platform(key); const PlatTheme *t = id ? platform_theme(id) : NULL; return t ? t->rank : RANK_OUTLINE; }
int platform_top10_poster(const char *key) { int id = key_platform(key); if (!id) return 0; const PlatTheme *t = platform_theme(id); return !t || t->look != LOOK_PRIME; } /* (Prime Video draws its Top 10 wide, the others with posters) */
const char *platform_top10_line(const char *key, int rank) {
  static char out[160]; out[0] = 0; int id = key_platform(key); if (!id || rank < 1 || !strchr(key, '_')) return out; const char *k = strchr(key, '_') + 1; if (k[0] != 't' && k[0] != 'n') return out;
  char reg[8], lang[24], nb[8]; place(lang, sizeof lang, reg, sizeof reg); snprintf(nb, sizeof nb, "%d", rank); const char *c = jw_country_name(reg); int series = k[strlen(k) - 1] == 's';
  if (k[0] == 'n') snprintf(out, sizeof out, "%s", T2(series ? "No. {n} in series in {c} this week" : "No. {n} in films in {c} this week", "n", nb, "c", c));
  else snprintf(out, sizeof out, "%s", T2(series ? "No. {n} in series in {c} today" : "No. {n} in films in {c} today", "n", nb, "c", c));
  return out; }
static int look_page(CatalogDef *out, int max, const char *pkg, int look) {
  const LookRow *L = look_rows(look); char reg[8], lang[24]; place(lang, sizeof lang, reg, sizeof reg); const char *c = jw_country_name(reg); int n = 0;
  for (int i = 0; L[i].title && n < max; i++) { const LookRow *w = &L[i]; char raw[80], key[48], title[96];
    if (!strcmp(w->kind, "nf")) { if (!jw_netflix_country(reg)) continue; snprintf(raw, sizeof raw, "n/%c", w->obj); snprintf(key, sizeof key, "p%d_n%c", cur.id, w->obj); }
    else { snprintf(raw, sizeof raw, "j/%s/%s/%c/%s", w->kind, pkg, w->obj, w->genres); snprintf(key, sizeof key, "p%d_%c%s%c%s", cur.id, w->kind[0] == 't' && w->kind[1] == 'o' ? 't' : 'j', w->kind, w->obj, strcmp(w->genres, "-") ? w->genres : ""); }
    snprintf(title, sizeof title, "%s", T2(w->title, "p", cur.name, "c", c));
    int top = !strcmp(w->kind, "nf") || !strcmp(w->kind, "top");
    def(&out[n++], title, w->obj == 's' ? "series" : "movie", raw, key, 0, top); }
  return n; }

int platform_defs(CatalogDef *out, int max) {
  if (!cur.id) return 0;
  { const char *pkg = jw_package(cur.id); const PlatTheme *t = platform_theme(cur.id); if (pkg) return look_page(out, max, pkg, t ? t->look : LOOK_OTHER); } /* (Stremio Claude 1.7.0: the real lists of this country) */
  if (!tmdb_has_key()) return off_page(out, max); /* (no key: its films and series from the addon) */
  char lang[24], reg[8], now[16], d90[16], d30[16]; place(lang, sizeof lang, reg, sizeof reg); ago(now, sizeof now, 0); ago(d90, sizeof d90, 120); ago(d30, sizeof d30, 30);
  char base[96]; snprintf(base, sizeof base, "with_watch_providers=%d&watch_region=%s&language=%s", cur.id, reg, lang);
  const char *P = cur.name; int n = 0; char path[480], key[48];
#define ROW(title, type, k, skip, top) do { if (n < max) { snprintf(key, sizeof key, "p%d_%s", cur.id, k); def(&out[n++], title, type, path, key, skip, top); } } while (0)
  snprintf(path, sizeof path, "/discover/movie?%s&sort_by=popularity.desc&vote_count.gte=20", base); ROW(T1("Top 10 films on {p}", "p", P), "movie", "tm", 0, 1);
  snprintf(path, sizeof path, "/discover/tv?%s&sort_by=popularity.desc&vote_count.gte=20&without_genres=10763,10767", base); ROW(T1("Top 10 series on {p}", "p", P), "series", "ts", 0, 1);
  snprintf(path, sizeof path, "/discover/movie?%s&sort_by=popularity.desc&primary_release_date.gte=%s&primary_release_date.lte=%s", base, d90, now); ROW(T("New films"), "movie", "nm", 1, 0);
  snprintf(path, sizeof path, "/discover/tv?%s&sort_by=popularity.desc&air_date.gte=%s&air_date.lte=%s&without_genres=10763,10767", base, d30, now); ROW(T("New episodes"), "series", "ns", 1, 0);
  snprintf(path, sizeof path, "/discover/movie?%s&sort_by=vote_average.desc&vote_count.gte=500", base); ROW(T("Best-rated films"), "movie", "rm", 1, 0);
  snprintf(path, sizeof path, "/discover/tv?%s&sort_by=vote_average.desc&vote_count.gte=300", base); ROW(T("Best-rated series"), "series", "rs", 1, 0);
  static const struct { const char *name; int id; } MG[] = { { "Action", 28 }, { "Comedy", 35 }, { "Drama", 18 }, { "Thriller", 53 }, { "Sci-Fi", 878 }, { "Horror", 27 },
    { "Romance", 10749 }, { "Animation", 16 }, { "Family", 10751 }, { "Documentary", 99 } };
  static const struct { const char *name; int id; } SG[] = { { "Crime", 80 }, { "Comedy", 35 }, { "Drama", 18 }, { "Sci-Fi", 10765 }, { "Action", 10759 }, { "Animation", 16 }, { "Documentary", 99 } };
  for (size_t i = 0; i < sizeof MG / sizeof MG[0] && n < max; i++) { char t[96]; snprintf(t, sizeof t, "%s · %s", T(MG[i].name), T("Movies"));
    snprintf(path, sizeof path, "/discover/movie?%s&with_genres=%d&sort_by=popularity.desc&vote_count.gte=30", base, MG[i].id); snprintf(key, sizeof key, "p%d_gm%d", cur.id, MG[i].id); def(&out[n++], t, "movie", path, key, 1, 0); }
  for (size_t i = 0; i < sizeof SG / sizeof SG[0] && n < max; i++) { char t[96]; snprintf(t, sizeof t, "%s · %s", T(SG[i].name), T("Series"));
    snprintf(path, sizeof path, "/discover/tv?%s&with_genres=%d&sort_by=popularity.desc&vote_count.gte=20", base, SG[i].id); snprintf(key, sizeof key, "p%d_gs%d", cur.id, SG[i].id); def(&out[n++], t, "series", path, key, 1, 0); }
  return n;
#undef ROW
}

int platform_open(const Item *it) {
  if (strncmp(it->id, "plat:", 5)) return 0;
  PlatformParams p; memset(&p, 0, sizeof p); p.id = atoi(it->id + 5); snprintf(p.name, sizeof p.name, "%s", it->name); snprintf(p.logo, sizeof p.logo, "%s", it->logo[0] ? it->logo : it->poster);
  app_go(SCR_PLATFORM, &p, 0); return 1;
}
int platform_enter(const PlatformParams *p) { /* 1 when it is another platform than last time (its rows made anew) */
  if (!p) return 0; int other = p->id != cur.id; cur = *p; return other; }
