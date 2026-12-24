/* Stremio Claude: the streaming platforms (Netflix, Disney+, Max, Prime Video...): their icons in a row on Home, and a
   page for each with its own Top 10, news, best rated and genres, all asked of TMDB for this country. */
#ifndef SB_PLATFORMS_H
#define SB_PLATFORMS_H
#include "core/stremio.h"
#include <stdint.h>
typedef struct { int id; char name[96], logo[512]; } PlatformParams;
/* (Stremio Claude) a platform's look: its page colour, the glow behind its titles, its accent, 16:9 cards or posters */
enum { RANK_OUTLINE, RANK_SOLID, RANK_ACCENT };   /* a Top 10's figures: Netflix's dark ones outlined, solid white, the platform's colour */
enum { LOOK_OTHER, LOOK_NETFLIX, LOOK_PRIME, LOOK_DISNEY, LOOK_MAX, LOOK_APPLE, LOOK_ANIME }; /* whose rows and names a page takes */
typedef struct { int id; uint32_t page, glow, acc; int wide; const char *name; int rank, look; } PlatTheme;
int  platform_rank_style(const char *rowKey);      /* the rank style of a row of a platform's page (RANK_OUTLINE elsewhere) */
int  platform_top10_poster(const char *rowKey);    /* 1: a platform's Top 10 drawn with posters, as its app does */
const char *platform_top10_line(const char *rowKey, int rank); /* the hero's line for a Top 10 title ("No. 2 in series in Spain today"), "" for another row */
const PlatTheme *platform_theme(int id);   /* NULL: a platform with no look of its own */
int  platforms_row(CatalogDef *out);              /* Home's row of platforms (without a TMDB key: from the Streaming Catalogs addon) */
int  platforms_offline_json(char *out, size_t cap); /* that row as TMDB would answer it; how many */
int  platform_defs(CatalogDef *out, int max);
int  premieres_rows(CatalogDef *out, int max);     /* Home's premieres: films coming to streaming, new series */     /* the open platform's rows */
int  platform_open(const Item *it);               /* a "plat:" card: its page; 0 for any other */
int  platform_enter(const PlatformParams *p);     /* 1 when it is another platform than last time */
const PlatformParams *platform_current(void);
#endif
