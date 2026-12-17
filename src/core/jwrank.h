/* Stremio Claude: each platform's real lists for this country, asked by the TV itself (no key, no server of ours):
   Netflix's own Top 10 (netflix.com/tudum/top10, its official weekly list for the country) and, for every platform,
   JustWatch's daily Top 10, what is new, trending, popular, acclaimed and each genre. The country comes from this
   connection's address (Cloudflare's trace), else from the TV's language. */
#ifndef SB_JWRANK_H
#define SB_JWRANK_H
#include "core/stremio.h"

/* the raw part of a "tmdbk:" address this module answers: "j/..." (JustWatch) or "n/..." (Netflix's Top 10) */
int  jw_handles(const char *raw);
void jw_fetch(const char *raw, const char *type, int n, void (*cb)(ItemList *, int, void *), void *ud);
/* JustWatch's code for a TMDB provider id (8 -> "nfx"); NULL when it has none here */
const char *jw_package(int providerId);
/* the country of this connection ("ES"), "" until known; asked once per launch (kept for the next one) */
const char *jw_region(void);
void jw_geo_start(void);
/* Netflix's page name of a country ("spain"), NULL when Netflix publishes no Top 10 for it */
const char *jw_netflix_country(const char *reg);
/* a country's name in the app's language ("España") */
const char *jw_country_name(const char *reg);
/* (tests) the Top 10 cards of a page of netflix.com/tudum/top10: names, pictures and logos, at most max */
typedef struct { char name[256], img[512], logo[512]; } NfCard;
int  jw_netflix_parse(const char *html, int series, NfCard *out, int max);
#endif
