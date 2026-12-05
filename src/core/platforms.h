/* the streaming platforms (Netflix, Disney+, Max, Prime Video...): their icons in a row on Home, and a
   page for each with its own Top 10, news, best rated and genres, all asked of TMDB for this country. */
#ifndef SB_PLATFORMS_H
#define SB_PLATFORMS_H
#include "core/stremio.h"
#include <stdint.h>
typedef struct { int id; char name[96], logo[512]; } PlatformParams;
/* a platform's look: its page colour, the glow behind its titles, its accent, 16:9 cards or posters */
typedef struct { int id; uint32_t page, glow, acc; int wide; const char *name; } PlatTheme;
const PlatTheme *platform_theme(int id);   /* NULL: a platform with no look of its own */
int  platforms_row(CatalogDef *out);              /* Home's row of platforms (without a TMDB key: from the Streaming Catalogs addon) */
int  platforms_offline_json(char *out, size_t cap); /* that row as TMDB would answer it; how many */
int  platform_defs(CatalogDef *out, int max);
int  premieres_rows(CatalogDef *out, int max);     /* Home's premieres: films coming to streaming, new series */     /* the open platform's rows */
int  platform_open(const Item *it);               /* a "plat:" card: its page; 0 for any other */
int  platform_enter(const PlatformParams *p);     /* 1 when it is another platform than last time */
const PlatformParams *platform_current(void);
#endif
