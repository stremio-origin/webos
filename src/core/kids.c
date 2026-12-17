/* Stremio Claude: kids profiles. A profile marked for a child sees only children's films and series, in every tab:
   rows asked of TMDB (Disney+ news, the big animation studios, children's films and series), with an age limit (US
   rating G or PG for films, TMDB's Kids genre for series) and no horror, thriller, crime or war. Discover and Search
   take the same rule. Titles come as "tmdb:<id>": opening one asks TMDB for its IMDb id first, so the addons find its
   streams. Without a TMDB key, Cinemeta's Family and Animation lists. */
#include "core/kids.h"
#include "core/profiles.h"
#include "core/tmdb.h"
#include "core/net.h"
#include "core/json.h"
#include "core/i18n.h"
#include "core/app.h"
#include "core/store.h"
#include "core/jwrank.h"
#include "screens/surprise.h"
#include "platform/plat.h"
#include "screens/detail.h"
#include "ui/widgets.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <time.h>

#define PFX "tmdbk:"
#define MOVIE_SAFE "&include_adult=false&certification_country=US&certification.lte=PG&without_genres=27,53,80,10752"
#define TV_SAFE "&include_adult=false&without_genres=80,99,10764,10766,10767,10768"

int kids_on(void) { return profiles_kids(profiles_active()); } /* (the person in use is a child's profile) */
int kids_url(const char *url) { return url && !strncmp(url, PFX, sizeof PFX - 1); }

/* the TV's language and country for TMDB ("es-ES", "ES"); English and the US when it says nothing */
static void place(char *lang, size_t lc, char *reg, size_t rc) {
  const char *l = plat_ui_locale(); if (!l || !*l) l = "en-US";
  snprintf(lang, lc, "%s", l); char *u = strchr(lang, '_'); if (u) *u = '-';
  const char *d = strchr(lang, '-'); snprintf(reg, rc, "%s", d && strlen(d + 1) == 2 ? d + 1 : "US");
}
static void ago(char *out, size_t cap, int days) { time_t t = time(NULL) - (time_t)days * 86400; struct tm tm; gmtime_r(&t, &tm); strftime(out, cap, "%Y-%m-%d", &tm); }

static void def(CatalogDef *d, const char *title, const char *type, const char *path, const char *key) {
  memset(d, 0, sizeof *d); snprintf(d->title, sizeof d->title, "%s", title); snprintf(d->type, sizeof d->type, "%s", type);
  snprintf(d->url, sizeof d->url, PFX "%s", path); snprintf(d->path, sizeof d->path, "%s", d->url); snprintf(d->key, sizeof d->key, "k_%s", key); d->skip = 1; }

typedef struct { const char *title, *type, *query, *key; } KRow;

/* each tab's rows: %R is the country, %L the language, %D the date a year and a half ago */
static const KRow HOME[] = {
  { "New on Disney+", "movie", "/discover/movie?with_watch_providers=337&watch_region=%R&sort_by=popularity.desc&primary_release_date.gte=%D" MOVIE_SAFE, "dnew" },
  { "Disney+ series", "series", "/discover/tv?with_watch_providers=337&watch_region=%R&with_genres=10762&sort_by=popularity.desc" TV_SAFE, "dser" },
  { "Popular children's films", "movie", "/discover/movie?with_genres=10751&sort_by=popularity.desc&vote_count.gte=50" MOVIE_SAFE, "mpop" },
  { "Children's series", "series", "/discover/tv?with_genres=10762&sort_by=popularity.desc&vote_count.gte=10" TV_SAFE, "spop" },
  { "Pixar", "movie", "/discover/movie?with_companies=3&sort_by=popularity.desc" MOVIE_SAFE, "pixar" },
  { "Walt Disney Animation", "movie", "/discover/movie?with_companies=6125&sort_by=popularity.desc" MOVIE_SAFE, "wdas" },
  { "DreamWorks Animation", "movie", "/discover/movie?with_companies=521&sort_by=popularity.desc" MOVIE_SAFE, "dwa" },
  { "Illumination", "movie", "/discover/movie?with_companies=6704&sort_by=popularity.desc" MOVIE_SAFE, "illu" },
  { "New children's films", "movie", "/discover/movie?with_genres=10751&sort_by=popularity.desc&primary_release_date.gte=%D" MOVIE_SAFE, "mnew" },
  { "Best-rated animated films", "movie", "/discover/movie?with_genres=16&sort_by=vote_average.desc&vote_count.gte=1500" MOVIE_SAFE, "anitop" },
  { "Disney classics", "movie", "/discover/movie?with_companies=2&with_genres=16&primary_release_date.lte=2005-12-31&sort_by=vote_count.desc" MOVIE_SAFE, "dclas" },
  { "Studio Ghibli", "movie", "/discover/movie?with_companies=10342&sort_by=popularity.desc" MOVIE_SAFE, "ghibli" },
};
static const KRow FILMS[] = {
  { "New on Disney+", "movie", "/discover/movie?with_watch_providers=337&watch_region=%R&sort_by=popularity.desc&primary_release_date.gte=%D" MOVIE_SAFE, "dnew" },
  { "Popular on Disney+", "movie", "/discover/movie?with_watch_providers=337&watch_region=%R&sort_by=popularity.desc" MOVIE_SAFE, "dpop" },
  { "Popular children's films", "movie", "/discover/movie?with_genres=10751&sort_by=popularity.desc&vote_count.gte=50" MOVIE_SAFE, "mpop" },
  { "New children's films", "movie", "/discover/movie?with_genres=10751&sort_by=popularity.desc&primary_release_date.gte=%D" MOVIE_SAFE, "mnew" },
  { "Best-rated animated films", "movie", "/discover/movie?with_genres=16&sort_by=vote_average.desc&vote_count.gte=1500" MOVIE_SAFE, "anitop" },
  { "Pixar", "movie", "/discover/movie?with_companies=3&sort_by=popularity.desc" MOVIE_SAFE, "pixar" },
  { "Walt Disney Animation", "movie", "/discover/movie?with_companies=6125&sort_by=popularity.desc" MOVIE_SAFE, "wdas" },
  { "DreamWorks Animation", "movie", "/discover/movie?with_companies=521&sort_by=popularity.desc" MOVIE_SAFE, "dwa" },
  { "Illumination", "movie", "/discover/movie?with_companies=6704&sort_by=popularity.desc" MOVIE_SAFE, "illu" },
  { "Disney classics", "movie", "/discover/movie?with_companies=2&with_genres=16&primary_release_date.lte=2005-12-31&sort_by=vote_count.desc" MOVIE_SAFE, "dclas" },
  { "Adventures", "movie", "/discover/movie?with_genres=10751,12&sort_by=popularity.desc&vote_count.gte=50" MOVIE_SAFE, "madv" },
  { "Comedies", "movie", "/discover/movie?with_genres=10751,35&sort_by=popularity.desc&vote_count.gte=50" MOVIE_SAFE, "mcom" },
  { "Fantasy", "movie", "/discover/movie?with_genres=10751,14&sort_by=popularity.desc&vote_count.gte=50" MOVIE_SAFE, "mfan" },
};
static const KRow SERIES[] = {
  { "Disney+ series", "series", "/discover/tv?with_watch_providers=337&watch_region=%R&with_genres=10762&sort_by=popularity.desc" TV_SAFE, "dser" },
  { "Children's series", "series", "/discover/tv?with_genres=10762&sort_by=popularity.desc&vote_count.gte=10" TV_SAFE, "spop" },
  { "New children's series", "series", "/discover/tv?with_genres=10762&sort_by=popularity.desc&first_air_date.gte=%D" TV_SAFE, "snew" },
  { "Best-rated children's series", "series", "/discover/tv?with_genres=10762&sort_by=vote_average.desc&vote_count.gte=150" TV_SAFE, "stop" },
  { "Animated series for children", "series", "/discover/tv?with_genres=16,10762&sort_by=popularity.desc" TV_SAFE, "sani" },
  { "Children's series on Netflix", "series", "/discover/tv?with_watch_providers=8&watch_region=%R&with_genres=10762&sort_by=popularity.desc" TV_SAFE, "snfx" },
  { "Children's series on Prime Video", "series", "/discover/tv?with_watch_providers=119&watch_region=%R&with_genres=10762&sort_by=popularity.desc" TV_SAFE, "sprime" },
};
static const KRow ANIME[] = {
  { "Studio Ghibli", "movie", "/discover/movie?with_companies=10342&sort_by=popularity.desc" MOVIE_SAFE, "ghibli" },
  { "Japanese animated films", "movie", "/discover/movie?with_origin_country=JP&with_genres=16&sort_by=popularity.desc" MOVIE_SAFE, "jpmov" },
  { "Japanese series for children", "series", "/discover/tv?with_origin_country=JP&with_genres=16,10762&sort_by=popularity.desc" TV_SAFE, "jpser" },
};

static void expand(const char *q, char *out, size_t cap) {
  char lang[24], reg[8], d18[16]; place(lang, sizeof lang, reg, sizeof reg); ago(d18, sizeof d18, 540);
  size_t n = 0; for (const char *p = q; *p && n + 24 < cap; p++) {
    if (p[0] == '%' && (p[1] == 'R' || p[1] == 'D')) { n += (size_t)snprintf(out + n, cap - n, "%s", p[1] == 'R' ? reg : d18); p++; }
    else out[n++] = *p; }
  out[n] = 0; snprintf(out + n, cap - n, "&language=%s", lang);
}
static int rows(const KRow *r, int nr, CatalogDef *out, int max, const char *only) {
  int n = 0; for (int i = 0; i < nr && n < max; i++) { if (only && strcmp(r[i].type, only)) continue; char path[480]; expand(r[i].query, path, sizeof path); def(&out[n++], T(r[i].title), r[i].type, path, r[i].key); }
  return n; }

/* ---- (Stremio Claude) no TMDB key: Cinemeta's family and animation lists, each title kept only when it is for children
   (its genres say Family, a series' also Animation or Documentary, and none of horror, thriller, crime, war or romance;
   Cinemeta's lists hold many titles for grown-ups: The Simpsons, Rick and Morty, Frasier...), and the children's titles
   known here, always kept. Search: Cinemeta's answers, each one's genres asked of its page, the same rule */
typedef struct { const char *id; int series; const char *name, *year; } KidTitle;
static const KidTitle KT[] = {
  { "tt0114709", 0, "Toy Story", "1995" },
  { "tt0120363", 0, "Toy Story 2", "1999" },
  { "tt0435761", 0, "Toy Story 3", "2010" },
  { "tt1979376", 0, "Toy Story 4", "2019" },
  { "tt0266543", 0, "Finding Nemo", "2003" },
  { "tt2277860", 0, "Finding Dory", "2016" },
  { "tt0198781", 0, "Monsters, Inc.", "2001" },
  { "tt1453405", 0, "Monsters University", "2013" },
  { "tt0317705", 0, "The Incredibles", "2004" },
  { "tt3606756", 0, "Incredibles 2", "2018" },
  { "tt0317219", 0, "Cars", "2006" },
  { "tt1216475", 0, "Cars 2", "2011" },
  { "tt3606752", 0, "Cars 3", "2017" },
  { "tt0382932", 0, "Ratatouille", "2007" },
  { "tt0910970", 0, "WALL\302\267E", "2008" },
  { "tt1049413", 0, "Up", "2009" },
  { "tt1217209", 0, "Brave", "2012" },
  { "tt2096673", 0, "Inside Out", "2015" },
  { "tt22022452", 0, "Inside Out 2", "2024" },
  { "tt2380307", 0, "Coco", "2017" },
  { "tt7146812", 0, "Onward", "2020" },
  { "tt2948372", 0, "Soul", "2020" },
  { "tt12801262", 0, "Luca", "2021" },
  { "tt8097030", 0, "Turning Red", "2022" },
  { "tt15789038", 0, "Elemental", "2023" },
  { "tt0120623", 0, "A Bug's Life", "1998" },
  { "tt2294629", 0, "Frozen", "2013" },
  { "tt4520988", 0, "Frozen II", "2019" },
  { "tt3521164", 0, "Moana", "2016" },
  { "tt13622970", 0, "Moana 2", "2024" },
  { "tt2953050", 0, "Encanto", "2021" },
  { "tt2948356", 0, "Zootopia", "2016" },
  { "tt26443597", 0, "Zootopia 2", "2025" },
  { "tt0398286", 0, "Tangled", "2010" },
  { "tt2245084", 0, "Big Hero 6", "2014" },
  { "tt1772341", 0, "Wreck-It Ralph", "2012" },
  { "tt5848272", 0, "Ralph Breaks the Internet", "2018" },
  { "tt5109280", 0, "Raya and the Last Dragon", "2021" },
  { "tt11304740", 0, "Wish", "2023" },
  { "tt0110357", 0, "The Lion King", "1994" },
  { "tt0103639", 0, "Aladdin", "1992" },
  { "tt0101414", 0, "Beauty and the Beast", "1991" },
  { "tt0097757", 0, "The Little Mermaid", "1989" },
  { "tt0120762", 0, "Mulan", "1998" },
  { "tt0114148", 0, "Pocahontas", "1995" },
  { "tt0119282", 0, "Hercules", "1997" },
  { "tt0120855", 0, "Tarzan", "1999" },
  { "tt0275847", 0, "Lilo & Stitch", "2002" },
  { "tt11655566", 0, "Lilo & Stitch", "2025" },
  { "tt0061852", 0, "The Jungle Book", "1967" },
  { "tt0029583", 0, "Snow White and the Seven Dwarfs", "1937" },
  { "tt0042332", 0, "Cinderella", "1950" },
  { "tt0046183", 0, "Peter Pan", "1953" },
  { "tt0034492", 0, "Bambi", "1942" },
  { "tt0033563", 0, "Dumbo", "1941" },
  { "tt0032910", 0, "Pinocchio", "1940" },
  { "tt0048280", 0, "Lady and the Tramp", "1955" },
  { "tt0053285", 0, "Sleeping Beauty", "1959" },
  { "tt0065421", 0, "The Aristocats", "1970" },
  { "tt0070608", 0, "Robin Hood", "1973" },
  { "tt0780521", 0, "The Princess and the Frog", "2009" },
  { "tt0397892", 0, "Bolt", "2008" },
  { "tt1449283", 0, "Winnie the Pooh", "2011" },
  { "tt0058331", 0, "Mary Poppins", "1964" },
  { "tt0126029", 0, "Shrek", "2001" },
  { "tt0298148", 0, "Shrek 2", "2004" },
  { "tt0413267", 0, "Shrek the Third", "2007" },
  { "tt0351283", 0, "Madagascar", "2005" },
  { "tt0441773", 0, "Kung Fu Panda", "2008" },
  { "tt1302011", 0, "Kung Fu Panda 2", "2011" },
  { "tt21692408", 0, "Kung Fu Panda 4", "2024" },
  { "tt0892769", 0, "How to Train Your Dragon", "2010" },
  { "tt1646971", 0, "How to Train Your Dragon 2", "2014" },
  { "tt3915174", 0, "Puss in Boots: The Last Wish", "2022" },
  { "tt0481499", 0, "The Croods", "2013" },
  { "tt1679335", 0, "Trolls", "2016" },
  { "tt3874544", 0, "The Boss Baby", "2017" },
  { "tt8115900", 0, "The Bad Guys", "2022" },
  { "tt29623480", 0, "The Wild Robot", "2024" },
  { "tt1323594", 0, "Despicable Me", "2010" },
  { "tt1690953", 0, "Despicable Me 2", "2013" },
  { "tt3469046", 0, "Despicable Me 3", "2017" },
  { "tt7510222", 0, "Despicable Me 4", "2024" },
  { "tt2293640", 0, "Minions", "2015" },
  { "tt5113044", 0, "Minions: The Rise of Gru", "2022" },
  { "tt2709768", 0, "The Secret Life of Pets", "2016" },
  { "tt3470600", 0, "Sing", "2016" },
  { "tt6467266", 0, "Sing 2", "2021" },
  { "tt6718170", 0, "The Super Mario Bros. Movie", "2023" },
  { "tt1482459", 0, "The Lorax", "2012" },
  { "tt2709692", 0, "The Grinch", "2018" },
  { "tt0268380", 0, "Ice Age", "2002" },
  { "tt1436562", 0, "Rio", "2011" },
  { "tt0245429", 0, "Spirited Away", "2001" },
  { "tt0096283", 0, "My Neighbor Totoro", "1988" },
  { "tt0097814", 0, "Kiki's Delivery Service", "1989" },
  { "tt0876563", 0, "Ponyo", "2008" },
  { "tt0347149", 0, "Howl's Moving Castle", "2004" },
  { "tt0092067", 0, "Castle in the Sky", "1986" },
  { "tt1109624", 0, "Paddington", "2014" },
  { "tt4468740", 0, "Paddington 2", "2017" },
  { "tt0844471", 0, "Cloudy with a Chance of Meatballs", "2009" },
  { "tt0837562", 0, "Hotel Transylvania", "2012" },
  { "tt4633694", 0, "Spider-Man: Into the Spider-Verse", "2018" },
  { "tt1490017", 0, "The Lego Movie", "2014" },
  { "tt4729430", 0, "Klaus", "2019" },
  { "tt1430607", 0, "Arthur Christmas", "2011" },
  { "tt0338348", 0, "The Polar Express", "2004" },
  { "tt0366548", 0, "Happy Feet", "2006" },
  { "tt0120630", 0, "Chicken Run", "2000" },
  { "tt0312004", 0, "Wallace & Gromit: The Curse of the Were-Rabbit", "2005" },
  { "tt2872750", 0, "Shaun the Sheep Movie", "2015" },
  { "tt3794354", 0, "Sonic the Hedgehog", "2020" },
  { "tt0472181", 0, "The Smurfs", "2011" },
  { "tt0164912", 0, "Stuart Little", "1999" },
  { "tt0112431", 0, "Babe", "1995" },
  { "tt0117008", 0, "Matilda", "1996" },
  { "tt0319343", 0, "Elf", "2003" },
  { "tt0099785", 0, "Home Alone", "1990" },
  { "tt0367594", 0, "Charlie and the Chocolate Factory", "2005" },
  { "tt5117670", 0, "Peter Rabbit", "2018" },
  { "tt6166392", 0, "Wonka", "2023" },
  { "tt4900148", 0, "Elio", "2025" },
  { "tt15654328", 0, "Leo", "2023" },
  { "tt6495056", 0, "Migration", "2023" },
  { "tt2267968", 0, "Kung Fu Panda 3", "2016" },
  { "tt3411444", 0, "Ferdinand", "2017" },
  { "tt7214954", 0, "Luck", "2022" },
  { "tt19500164", 0, "Nimona", "2023" },
  { "tt0055254", 0, "One Hundred and One Dalmatians", "1961" },
  { "tt1568921", 0, "The Secret World of Arrietty", "2010" },
  { "tt7678620", 1, "Bluey", "2018" },
  { "tt0426769", 1, "Peppa Pig", "2004" },
  { "tt3121722", 1, "PAW Patrol", "2013" },
  { "tt0206512", 1, "SpongeBob SquarePants", "1999" },
  { "tt0852863", 1, "Phineas and Ferb", "2007" },
  { "tt1865718", 1, "Gravity Falls", "2012" },
  { "tt1942683", 1, "The Amazing World of Gumball", "2011" },
  { "tt1305826", 1, "Adventure Time", "2010" },
  { "tt0417299", 1, "Avatar: The Last Airbender", "2005" },
  { "tt2580046", 1, "Miraculous: Tales of Ladybug & Cat Noir", "2015" },
  { "tt3061046", 1, "Steven Universe", "2013" },
  { "tt3718778", 1, "Over the Garden Wall", "2014" },
  { "tt0168366", 1, "Pok\303\251mon", "1997" },
  { "tt4083422", 1, "Doraemon", "2005" },
  { "tt0063951", 1, "Sesame Street", "1969" },
  { "tt0784896", 1, "Mickey Mouse Clubhouse", "2006" },
  { "tt13262134", 1, "Mickey Mouse Funhouse", "2021" },
  { "tt1710295", 1, "Doc McStuffins", "2012" },
  { "tt4148744", 1, "PJ Masks", "2015" },
  { "tt0760437", 1, "Ben 10", "2005" },
  { "tt1545214", 1, "Kung Fu Panda: Legends of Awesomeness", "2011" },
  { "tt5531466", 1, "DuckTales", "2017" },
  { "tt8050756", 1, "The Owl House", "2020" },
  { "tt8050740", 1, "Amphibia", "2019" },
  { "tt2758770", 1, "Star vs. the Forces of Evil", "2015" },
  { "tt2771780", 1, "Teen Titans Go!", "2013" },
  { "tt1877889", 1, "Teenage Mutant Ninja Turtles", "2012" },
  { "tt0108847", 1, "The Magic School Bus", "1994" },
  { "tt0169414", 1, "Arthur", "1996" },
  { "tt0235917", 1, "Dora the Explorer", "2000" },
  { "tt0086815", 1, "Thomas & Friends", "1983" },
  { "tt0329829", 1, "Fireman Sam", "1987" },
  { "tt0262151", 1, "Bob the Builder", "1997" },
  { "tt4291050", 1, "Hey Duggee", "2014" },
  { "tt12427840", 1, "Cocomelon", "2018" },
  { "tt6594882", 1, "Blippi", "2014" },
  { "tt0756522", 1, "Little Einsteins", "2005" },
  { "tt0449545", 1, "Curious George", "2006" },
  { "tt2014553", 1, "Daniel Tiger's Neighborhood", "2012" },
  { "tt1807859", 1, "Wild Kratts", "2011" },
  { "tt3590338", 1, "Puffin Rock", "2015" },
  { "tt0983983", 1, "Shaun the Sheep", "2007" },
  { "tt0487849", 1, "Pocoyo", "2005" },
  { "tt0081933", 1, "The Smurfs", "1981" },
  { "tt0243061", 1, "Dragon Tales", "1999" },
  { "tt2136138", 1, "Sofia the First", "2012" },
  { "tt4549142", 1, "Elena of Avalor", "2016" },
  { "tt3793630", 1, "The Lion Guard", "2015" },
  { "tt7165904", 1, "Big City Greens", "2018" },
  { "tt0278866", 1, "Kim Possible", "2002" },
  { "tt0364774", 1, "Lilo & Stitch: The Series", "2003" },
  { "tt4816058", 1, "Dragons: Race to the Edge", "2015" },
  { "tt7745956", 1, "She-Ra and the Princesses of Power", "2018" },
  { "tt8688814", 1, "The Dragon Prince", "2018" },
  { "tt6385540", 1, "Hilda", "2018" },
  { "tt10482560", 1, "Kipo and the Age of Wonderbeasts", "2020" },
  { "tt9165438", 1, "Gabby's Dollhouse", "2021" },
  { "tt10862280", 1, "Spidey and His Amazing Friends", "2021" },
  { "tt1871731", 1, "Ninjago", "2011" },
  { "tt0085033", 1, "Inspector Gadget", "1983" },
  { "tt0112123", 1, "Pinky and the Brain", "1995" },
  { "tt0105941", 1, "Animaniacs", "1993" },
  { "tt0094469", 1, "Garfield and Friends", "1988" },
  { "tt0175058", 1, "The Powerpuff Girls", "1998" },
  { "tt0115157", 1, "Dexter's Laboratory", "1996" },
  { "tt0220880", 1, "Courage the Cowardly Dog", "1999" },
  { "tt4458594", 1, "Blaze and the Monster Machines", "2014" },
  { "tt3600266", 1, "Super Wings", "2015" },
  { "tt1884856", 1, "Masha and the Bear", "2007" },
  { "tt1710177", 1, "The Octonauts", "2010" },
  { "tt0100366", 1, "Pingu", "1980" },
  { "tt1726839", 1, "The Looney Tunes Show", "2011" },
  { "tt4902964", 1, "Rapunzel's Tangled Adventure", "2017" },
};
#define NKT ((int)(sizeof KT / sizeof KT[0]))
static int listed(const char *id) { for (int i = 0; i < NKT; i++) if (!strcmp(KT[i].id, id)) return 1; return 0; }
static int has_genre(const cJSON *m, const char *g) { const cJSON *a = js_arr(m, "genres"), *x; if (!a) a = js_arr(m, "genre");
  if (a) cJSON_ArrayForEach(x, a) if (cJSON_IsString(x) && !strcasecmp(x->valuestring, g)) return 1; return 0; }
static const char *cm_id(const cJSON *m) { const char *id = js_str(m, "id", ""); return *id ? id : js_str(m, "imdb_id", ""); }
static int cm_safe(const cJSON *m, int series) {
  if (listed(cm_id(m))) return 1;
  static const char *const NO[] = { "Horror", "Thriller", "Crime", "War", "Romance" };
  for (size_t i = 0; i < sizeof NO / sizeof NO[0]; i++) if (has_genre(m, NO[i])) return 0;
  if (!has_genre(m, "Family")) return 0;
  return !series || has_genre(m, "Animation") || has_genre(m, "Documentary"); }
static void cm_item(Item *it, const cJSON *m, const char *type) {
  memset(it, 0, sizeof *it); snprintf(it->id, sizeof it->id, "%s", cm_id(m)); snprintf(it->type, sizeof it->type, "%s", type);
  snprintf(it->name, sizeof it->name, "%s", js_str(m, "name", "")); snprintf(it->poster, sizeof it->poster, "%s", js_str(m, "poster", ""));
  snprintf(it->background, sizeof it->background, "%s", js_str(m, "background", "")); snprintf(it->logo, sizeof it->logo, "%s", js_str(m, "logo", ""));
  snprintf(it->description, sizeof it->description, "%s", js_str(m, "description", "")); const char *ri = js_str(m, "releaseInfo", js_str(m, "year", ""));
  if (strlen(ri) >= 4) snprintf(it->metaLine, sizeof it->metaLine, "%.4s", ri); }
static void kt_item(Item *it, const KidTitle *k) {
  memset(it, 0, sizeof *it); snprintf(it->id, sizeof it->id, "%s", k->id); snprintf(it->type, sizeof it->type, "%s", k->series ? "series" : "movie"); snprintf(it->name, sizeof it->name, "%s", k->name);
  snprintf(it->poster, sizeof it->poster, "https://images.metahub.space/poster/small/%s/img", k->id); snprintf(it->background, sizeof it->background, "https://images.metahub.space/background/medium/%s/img", k->id);
  snprintf(it->logo, sizeof it->logo, "https://images.metahub.space/logo/medium/%s/img", k->id); snprintf(it->metaLine, sizeof it->metaLine, "%s", k->year); }
/* the known titles of a type, from a place that moves on each day (the row is not the same every day), skip..skip+n */
static ItemList *kt_list(int series, int skip, int n, int *more) {
  int all[NKT], na = 0; for (int i = 0; i < NKT; i++) if (KT[i].series == series) all[na++] = i;
  ItemList *l = calloc(1, sizeof *l); l->items = calloc((size_t)(n > 0 ? n : 1), sizeof(Item)); int start = na ? (int)((time(NULL) / 86400) % na) : 0;
  for (int k = skip; k < na && l->n < n; k++) kt_item(&l->items[l->n++], &KT[all[(start + k) % na]]);
  if (more) *more = skip + l->n < na; l->total = l->n; return l; }

static void cdef(CatalogDef *d, const char *title, const char *type, const char *path, const char *key, int skip) {
  def(d, title, type, path, key); d->skip = skip; }
/* each tab's rows without a TMDB key: c/<type>/<genre> Cinemeta's list kept to children's titles, l/m and l/s the known ones */
static int cinemeta(int kind, CatalogDef *out, int max) {
  static const struct { const char *title, *type, *path, *key; int kinds; } C[] = { /* kinds: 1 Home, 2 Films, 4 Series, 8 Anime */
    { "Children's films", "movie", "c/movie/Family", "kcmf", 1 | 2 }, { "Popular children's films", "movie", "l/m", "klm", 1 | 2 },
    { "Children's series", "series", "l/s", "kls", 1 | 4 }, { "Animated films", "movie", "c/movie/Animation", "kcma", 1 | 2 | 8 },
    { "Animated series", "series", "c/series/Animation", "kcsa", 1 | 4 | 8 } };
  int bit = kind == 2 ? 2 : kind == 3 ? 4 : kind == 4 ? 8 : 1, n = 0;
  for (size_t i = 0; i < sizeof C / sizeof C[0] && n < max; i++) if (C[i].kinds & bit) cdef(&out[n++], T(C[i].title), C[i].type, C[i].path, C[i].key, 1);
  return n; }

int foryou_defs(int kind, CatalogDef *out, int max);
int kids_defs(int kind, CatalogDef *out, int max) {
  if (!tmdb_has_key()) return cinemeta(kind, out, max);
  if (kind == 2) return rows(FILMS, sizeof FILMS / sizeof FILMS[0], out, max, NULL);
  if (kind == 3) return rows(SERIES, sizeof SERIES / sizeof SERIES[0], out, max, NULL);
  if (kind == 4) return rows(ANIME, sizeof ANIME / sizeof ANIME[0], out, max, NULL);
  if (max < 2) return rows(HOME, sizeof HOME / sizeof HOME[0], out, max, NULL);
  CatalogDef *s0 = &out[0]; memset(s0, 0, sizeof *s0); snprintf(s0->title, sizeof s0->title, "%s", T("Surprise me")); snprintf(s0->type, sizeof s0->type, "platform");
  snprintf(s0->url, sizeof s0->url, PFX "s/"); snprintf(s0->path, sizeof s0->path, "%s", s0->url); snprintf(s0->key, sizeof s0->key, "k_surp"); s0->round = 1;
  int f = foryou_defs(0, out + 1, max - 1); /* (what she watched: more of it, children's titles only) */
  return 1 + f + rows(HOME, sizeof HOME / sizeof HOME[0], out + 1 + f, max - 1 - f, NULL);
}
int kids_disc_cats(const char *type, CatalogDef *out, int max) {
  if (!tmdb_has_key()) { CatalogDef all[8]; int n = cinemeta(0, all, 8), k = 0; /* (Home's: every one of them) */ for (int i = 0; i < n && k < max; i++) if (!strcmp(all[i].type, type)) out[k++] = all[i]; return k; }
  return !strcmp(type, "series") ? rows(SERIES, sizeof SERIES / sizeof SERIES[0], out, max, NULL) : rows(FILMS, sizeof FILMS / sizeof FILMS[0], out, max, "movie");
}
int kids_search_defs(const char *q, CatalogDef *out, int max) {
  if (max < 2) return 0; char enc[300]; size_t n = 0;
  for (const unsigned char *p = (const unsigned char *)q; *p && n + 4 < sizeof enc; p++) { if ((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9') || *p == '-' || *p == '.') enc[n++] = (char)*p; else n += (size_t)snprintf(enc + n, sizeof enc - n, "%%%02X", *p); }
  enc[n] = 0; char lang[24], reg[8], path[480]; place(lang, sizeof lang, reg, sizeof reg);
  if (!tmdb_has_key()) { /* (Stremio Claude: no TMDB key, Cinemeta's search kept to children's titles; it was none, and Search asked Cinemeta's own, for everyone) */
    snprintf(path, sizeof path, "q/movie/%s", enc); cdef(&out[0], T("Films"), "movie", path, "qm", 0);
    snprintf(path, sizeof path, "q/series/%s", enc); cdef(&out[1], T("Series"), "series", path, "qs", 0); return 2; }
  snprintf(path, sizeof path, "f/search/movie?query=%s&include_adult=false&language=%s", enc, lang); def(&out[0], T("Films"), "movie", path, "qm");
  snprintf(path, sizeof path, "f/search/tv?query=%s&include_adult=false&language=%s", enc, lang); def(&out[1], T("Series"), "series", path, "qs");
  out[0].skip = out[1].skip = 0; return 2;
}
void kids_feat(char *movieUrl, size_t mc, char *seriesUrl, size_t sc) {
  CatalogDef d; char path[480];
  if (!tmdb_has_key()) { snprintf(movieUrl, mc, PFX "c/movie/Family"); snprintf(seriesUrl, sc, PFX "l/s"); return; } /* (Stremio Claude: no TMDB key, the spotlight of children's titles too; it asked TMDB, which could not answer) */
  expand(HOME[0].query, path, sizeof path); def(&d, "", "movie", path, "f1"); snprintf(movieUrl, mc, "%s", d.url);
  expand(HOME[3].query, path, sizeof path); def(&d, "", "series", path, "f2"); snprintf(seriesUrl, sc, "%s", d.url);
}

/* a search answer keeps only what is for children: Family, Animation or Kids, and none of horror, thriller, crime, war */
static int child_safe(const cJSON *r) {
  const cJSON *g = js_arr(r, "genre_ids"), *x; int ok = 0; if (cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(r, "adult"))) return 0;
  if (g) cJSON_ArrayForEach(x, g) { int v = x->valueint; if (v == 27 || v == 53 || v == 80 || v == 10752) return 0; if (v == 16 || v == 10751 || v == 10762) ok = 1; }
  return ok; }

typedef struct { char type[16]; int filter, max; void (*cb)(ItemList *, int, void *); void (*pcb)(ItemList *, int, void *); void *ud; } KReq;

/* the platforms of this country (TMDB's watch providers): the best known first, in this order, then the country's own most
   watched ones (never an add-on channel of another one, nor an "with ads" twin), fourteen at most */
static const int FAMOUS[] = { 8, 337, 1899, 119, 350, 149, 1773, 531, 63, 283, 35, 11, 300, 15, 386 };
static int channel_twin(const char *nm) { return strstr(nm, "Channel") || strstr(nm, "with Ads") || strstr(nm, "Standard with") || strstr(nm, "Basic with") || strstr(nm, "Store") || strstr(nm, "Play Movies") || !strcmp(nm, "Amazon Video"); } /* (rental shops: nothing to watch with a subscription) */
static void surprise_item(Item *it);
static ItemList *parse_providers(cJSON *j) {
  const cJSON *res = js_arr(j, "results"), *x; ItemList *l = calloc(1, sizeof *l); l->items = calloc(16, sizeof(Item)); l->total = j ? 0 : -1;
  if (!res) return l; if (tmdb_has_key()) surprise_item(&l->items[l->n++]); /* (Surprise me, first among the platforms: it needs TMDB) */ char reg[8], lang[24]; place(lang, sizeof lang, reg, sizeof reg);
  for (int pass = 0; pass < 2; pass++) for (size_t f = 0; f < (pass ? 999 : sizeof FAMOUS / sizeof FAMOUS[0]) && l->n < 15; f++) {
    const cJSON *pick = NULL; int best = 1 << 30;
    cJSON_ArrayForEach(x, res) { int id = (int)js_num(x, "provider_id", 0); const char *nm = js_str(x, "provider_name", ""), *lp = js_str(x, "logo_path", ""); if (!id || !*nm || !*lp) continue;
      int have = 0; for (int i = 0; i < l->n && !have; i++) have = atoi(l->items[i].id + 5) == id; if (have) continue;
      if (!pass) { if (id == FAMOUS[f]) { pick = x; break; } continue; }
      if (channel_twin(nm)) continue; int pr = (int)js_num(js_obj(x, "display_priorities"), reg, js_num(x, "display_priority", 999)); if (pr < best) { best = pr; pick = x; } }
    if (!pick) { if (pass) break; continue; }
    if (pass && best > 25) break;
    Item *it = &l->items[l->n++]; snprintf(it->id, sizeof it->id, "plat:%d", (int)js_num(pick, "provider_id", 0)); snprintf(it->type, sizeof it->type, "platform");
    snprintf(it->name, sizeof it->name, "%s", js_str(pick, "provider_name", "")); snprintf(it->logo, sizeof it->logo, "https://image.tmdb.org/t/p/w300%s", js_str(pick, "logo_path", ""));
    snprintf(it->poster, sizeof it->poster, "%s", it->logo); snprintf(it->description, sizeof it->description, "%s", T1("Films and series on {p}", "p", it->name)); }
  l->total = l->n; return l; }

static ItemList *parse(const unsigned char *body, const KReq *r, int *more) {
  if (!strcmp(r->type, "platform")) { cJSON *pj = body ? net_json(body) : NULL; ItemList *pl = parse_providers(pj); net_json_free(pj); if (more) *more = 0; return pl; }
  cJSON *j = body ? net_json(body) : NULL; const cJSON *res = js_arr(j, "results"), *x; ItemList *l = calloc(1, sizeof *l);
  int n = res ? cJSON_GetArraySize(res) : 0; l->items = calloc(n ? (size_t)n : 1, sizeof(Item)); l->total = j ? n : -1;
  if (more) { int pg = (int)js_num(j, "page", 1), tp = (int)js_num(j, "total_pages", 1); *more = pg < tp && pg < 25; }
  if (res) cJSON_ArrayForEach(x, res) { if (l->n >= r->max) break; if (r->filter && !child_safe(x)) continue;
    int id = (int)js_num(x, "id", 0); const char *pp = js_str(x, "poster_path", ""), *bp = js_str(x, "backdrop_path", "");
    const char *nm = js_str(x, "title", js_str(x, "name", "")), *dt = js_str(x, "release_date", js_str(x, "first_air_date", ""));
    if (id <= 0 || !*nm || !*pp) continue;
    Item *it = &l->items[l->n++]; snprintf(it->id, sizeof it->id, "tmdb:%d", id); snprintf(it->type, sizeof it->type, "%s", r->type);
    snprintf(it->name, sizeof it->name, "%s", nm); snprintf(it->poster, sizeof it->poster, "https://image.tmdb.org/t/p/w342%s", pp);
    if (*bp) snprintf(it->background, sizeof it->background, "https://image.tmdb.org/t/p/w1280%s", bp);
    snprintf(it->description, sizeof it->description, "%s", js_str(x, "overview", "")); if (strlen(dt) >= 4) snprintf(it->metaLine, sizeof it->metaLine, "%.4s", dt); }
  net_json_free(j); return l; }
/* ---- the premieres (Stremio Claude): what comes out on the platforms in the next weeks, each with its day. A series' day is
   its first air date; a film's is its digital release in this country (asked of each film), the one streaming services use.
   The day one comes out, a notice on Home (once a day). */
static double day_at(const char *ymd) { struct tm tm; memset(&tm, 0, sizeof tm); if (sscanf(ymd, "%d-%d-%d", &tm.tm_year, &tm.tm_mon, &tm.tm_mday) != 3) return 0; tm.tm_year -= 1900; tm.tm_mon--; tm.tm_hour = 12; tm.tm_isdst = -1; return (double)mktime(&tm); }
typedef struct { KReq *r; ItemList *l; int left; } UpJob;
static int by_day(const void *a, const void *b) { double x = ((const Item *)a)->airAt, y = ((const Item *)b)->airAt; return x < y ? -1 : x > y; }
static void up_done(UpJob *u) {
  ItemList *l = u->l; int k = 0; double now = (double)time(NULL), from = now - 2 * 86400, to = now + 40 * 86400;
  for (int i = 0; i < l->n; i++) if (l->items[i].airAt >= from && l->items[i].airAt <= to) l->items[k++] = l->items[i];
  l->n = k; l->total = k; qsort(l->items, (size_t)l->n, sizeof(Item), by_day);
  char today[16], names[300] = ""; time_t t = time(NULL); struct tm tm; app_localtime(t, &tm); strftime(today, sizeof today, "%Y-%m-%d", &tm); int nt = 0;
  for (int i = 0; i < l->n; i++) { time_t a = (time_t)l->items[i].airAt; struct tm b; app_localtime(a, &b); char d[16]; strftime(d, sizeof d, "%Y-%m-%d", &b);
    if (!strcmp(d, today) && nt < 3) { size_t m = strlen(names); snprintf(names + m, sizeof names - m, "%s%s", nt ? ", " : "", l->items[i].name); nt++; } }
  char key[24]; snprintf(key, sizeof key, "premToast-%c", u->r->type[0]);
  extern int player_open(void);
  if (nt && strcmp(store_get(key, ""), today) && !player_open()) { store_set(key, today); toast(T1("Out today: {t}", "t", names), 6000, NULL); }
  u->r->cb(l, 0, u->r->ud); free(u->r); free(u);
}
static void on_reldate(int st, const unsigned char *body, size_t len, void *ud) {
  (void)len; Item *it = ud; UpJob *u; memcpy(&u, it->epName, sizeof u); it->epName[0] = 0; /* (the job rode in the item's spare field while it was asked) */
  cJSON *j = st == 200 ? net_json(body) : NULL; char lang[24], reg[8]; place(lang, sizeof lang, reg, sizeof reg); double best = 0;
  const cJSON *res = js_arr(j, "results"), *x; if (res) cJSON_ArrayForEach(x, res) { if (strcmp(js_str(x, "iso_3166_1", ""), reg)) continue;
    const cJSON *rd = js_arr(x, "release_dates"), *y; if (rd) cJSON_ArrayForEach(y, rd) { int ty = (int)js_num(y, "type", 0); if (ty != 4) continue; double a = day_at(js_str(y, "release_date", "")); if (a > 0 && (!best || a < best)) best = a; } }
  net_json_free(j); it->airAt = best;
  if (--u->left == 0) up_done(u);
}
static void on_up(int st, const unsigned char *body, size_t len, void *ud) {
  (void)len; KReq *r = ud; ItemList *l = parse(st == 200 ? body : NULL, r, NULL);
  if (!strcmp(r->type, "series")) { cJSON *j = st == 200 ? net_json(body) : NULL; const cJSON *res = js_arr(j, "results"), *x;
    if (res) cJSON_ArrayForEach(x, res) { char id[24]; snprintf(id, sizeof id, "tmdb:%d", (int)js_num(x, "id", 0)); for (int i = 0; i < l->n; i++) if (!strcmp(l->items[i].id, id)) l->items[i].airAt = day_at(js_str(x, "first_air_date", "")); }
    net_json_free(j); UpJob *u = calloc(1, sizeof *u); u->r = r; u->l = l; up_done(u); return; }
  UpJob *u = calloc(1, sizeof *u); u->r = r; u->l = l; u->left = l->n;
  if (!l->n) { up_done(u); return; }
  int n = l->n; for (int i = 0; i < n; i++) { Item *it = &l->items[i]; memcpy(it->epName, &u, sizeof u); char path[64]; snprintf(path, sizeof path, "/movie/%d/release_dates", atoi(it->id + 5));
    if (!tmdb_request(path, on_reldate, it)) { it->epName[0] = 0; if (--u->left == 0) { up_done(u); return; } } }
}
static void on_list(int st, const unsigned char *body, size_t len, void *ud) { (void)len; KReq *r = ud; ItemList *l = parse(st == 200 ? body : NULL, r, NULL); r->cb(l, 0, r->ud); free(r); }
static void on_page(int st, const unsigned char *body, size_t len, void *ud) { (void)len; KReq *r = ud; int more = 0; ItemList *l = st == 200 ? parse(body, r, &more) : NULL; r->pcb(l, more, r->ud); free(r); }

/* (Stremio Claude) the platforms without a TMDB key: the table written as TMDB would answer it and read back (answered on a later frame) */
static unsigned offline_platforms(NetCb cb, void *ud) {
  extern int platforms_offline_json(char *out, size_t cap); char js[3000], fp[1300]; platforms_offline_json(js, sizeof js); snprintf(fp, sizeof fp, "%s/platforms-offline.json", plat_data_dir());
  FILE *f = fopen(fp, "w"); if (!f) return 0; fputs(js, f); fclose(f); return net_file(fp, cb, ud); }
/* f/: a search kept to children's titles; p/: the platforms; u/: the premieres; s/: the Surprise me badge alone */
static const char *tmdb_path(const char *url, int *filter) { const char *p = url + sizeof PFX - 1; *filter = !strncmp(p, "f/", 2); return *filter || !strncmp(p, "p/", 2) || !strncmp(p, "u/", 2) || !strncmp(p, "s/", 2) ? p + 1 : p; }
static void surprise_item(Item *it) { memset(it, 0, sizeof *it); snprintf(it->id, sizeof it->id, "surp:"); snprintf(it->type, sizeof it->type, "platform"); snprintf(it->name, sizeof it->name, "%s", T("Surprise me")); snprintf(it->description, sizeof it->description, "%s", T("One good title for tonight, by mood")); }
/* ---- For you (Stremio Claude): what this profile watched (its own library: finished, half-seen, or only saved, the
   latest first) asks TMDB for its recommendations; each title scores by how near the top it came and how recently and
   how fully its source was watched; the best twenty, without the sources themselves. "Because you watched X": one source. */
typedef struct { char id[24], type[16], name[128]; double at, w; } Seed;
static double iso_ms(const char *s) { struct tm tm; memset(&tm, 0, sizeof tm); if (!s || sscanf(s, "%d-%d-%dT%d:%d:%d", &tm.tm_year, &tm.tm_mon, &tm.tm_mday, &tm.tm_hour, &tm.tm_min, &tm.tm_sec) < 3) return 0; tm.tm_year -= 1900; tm.tm_mon--; return (double)timegm(&tm); }
static int by_recent(const void *a, const void *b) { double x = ((const Seed *)a)->at, y = ((const Seed *)b)->at; return x > y ? -1 : x < y; }
static int seeds(Seed *out, int max, int engagedOnly) {
  cJSON *lib = store_node("lib"); const cJSON *it; int n = 0; static Seed all[400]; int na = 0;
  if (!cJSON_IsObject(lib)) return 0;
  cJSON_ArrayForEach(it, lib) { if (na >= 400) break; const char *id = js_str(it, "_id", it->string ? it->string : ""), *ty = js_str(it, "type", "");
    if (strncmp(id, "tt", 2) || (strcmp(ty, "movie") && strcmp(ty, "series")) || !js_str(it, "name", "")[0]) continue;
    const cJSON *s = js_obj(it, "state"); int done = js_num(s, "timesWatched", 0) > 0 || js_num(s, "flaggedWatched", 0) > 0, part = js_num(s, "timeOffset", 0) > 0 || js_num(s, "timeWatched", 0) > 0;
    int removed = js_bool(it, "removed", 0) && !js_bool(it, "temp", 0); double w = done ? 1.0 : part ? 0.8 : removed ? 0 : 0.4;
    if (w <= 0 || (engagedOnly && w < 0.8)) continue;
    double at = iso_ms(js_str(s, "lastWatched", "")); if (at <= 0) at = iso_ms(js_str(it, "_mtime", ""));
    Seed *d = &all[na++]; snprintf(d->id, sizeof d->id, "%s", id); snprintf(d->type, sizeof d->type, "%s", ty); snprintf(d->name, sizeof d->name, "%s", js_str(it, "name", "")); d->at = at; d->w = w; }
  qsort(all, (size_t)na, sizeof(Seed), by_recent);
  for (int i = 0; i < na && n < max; i++) out[n++] = all[i];
  return n; }

int foryou_defs(int kind, CatalogDef *out, int max) {
  if (!tmdb_has_key() || max < 1) return 0; Seed s[2]; int n = 0;
  if (seeds(s, 1, 0) < 1) return 0; /* (nothing watched yet: nothing to go by) */
  const char *ty = kind == 2 ? "movie" : kind == 3 ? "series" : "";
  CatalogDef *d = &out[n++]; memset(d, 0, sizeof *d); snprintf(d->title, sizeof d->title, "%s", T(kind == 2 ? "Films for you" : kind == 3 ? "Series for you" : "For you"));
  snprintf(d->type, sizeof d->type, "%s", *ty ? ty : "movie"); snprintf(d->url, sizeof d->url, PFX "r/%s", ty); snprintf(d->path, sizeof d->path, "%s", d->url); snprintf(d->key, sizeof d->key, "fy_%d", kind);
  if (kind == 0) { int ns = seeds(s, 2, 1); for (int i = 0; i < ns && n < max; i++) { d = &out[n++]; memset(d, 0, sizeof *d);
      snprintf(d->title, sizeof d->title, "%s", T1("Because you watched {t}", "t", s[i].name)); snprintf(d->type, sizeof d->type, "%s", s[i].type);
      snprintf(d->url, sizeof d->url, PFX "b/%s/%s", s[i].id, s[i].type); snprintf(d->path, sizeof d->path, "%s", d->url); snprintf(d->key, sizeof d->key, "fb_%s", s[i].id); } }
  return n;
}

typedef struct { int id; char media[8]; double score; Item it; } Cand;
typedef struct { void (*cb)(ItemList *, int, void *); void *ud; int max, left, kids; char want[16]; Seed s[6]; int ns, seedTmdb[6]; Cand *c; int nc, cap; } FyJob;
typedef struct { FyJob *j; int k; } FyStep;
static void fy_finish(FyJob *j) {
  for (int a = 0; a < j->nc; a++) for (int b = a + 1; b < j->nc; b++) if (j->c[b].score > j->c[a].score) { Cand t = j->c[a]; j->c[a] = j->c[b]; j->c[b] = t; }
  ItemList *l = calloc(1, sizeof *l); l->items = calloc((size_t)(j->max ? j->max : 1), sizeof(Item));
  for (int i = 0; i < j->nc && l->n < j->max; i++) { int src = 0; for (int k = 0; k < j->ns; k++) if (j->seedTmdb[k] == j->c[i].id) src = 1; if (!src) l->items[l->n++] = j->c[i].it; }
  l->total = l->n; fprintf(stderr, "[foryou] %d titles from %d watched\n", l->n, j->ns);
  j->cb(l, 0, j->ud); free(j->c); free(j); }
static void fy_done_one(FyJob *j) { if (--j->left == 0) fy_finish(j); }
static void on_fy_recs(int st, const unsigned char *body, size_t len, void *ud) {
  (void)len; FyStep *p = ud; FyJob *j = p->j; int k = p->k; free(p);
  cJSON *js = st == 200 ? net_json(body) : NULL; const cJSON *res = js_arr(js, "results"), *x; int pos = 0, tv = !strcmp(j->s[k].type, "series");
  double w = j->s[k].w / (1.0 + k * 0.25);
  if (res) cJSON_ArrayForEach(x, res) { pos++; int id = (int)js_num(x, "id", 0); const char *nm = js_str(x, "title", js_str(x, "name", "")), *pp = js_str(x, "poster_path", ""), *bp = js_str(x, "backdrop_path", "");
    const char *mt = js_str(x, "media_type", tv ? "tv" : "movie"); int isTv = !strcmp(mt, "tv");
    if (id <= 0 || !*nm || !*pp || (*j->want && (isTv != !strcmp(j->want, "series")))) continue;
    if (cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(x, "adult")) || (j->kids && !child_safe(x))) continue;
    double sc = w * (1.0 - pos / 25.0) + js_num(x, "vote_average", 0) / 100.0; int f = -1;
    for (int i = 0; i < j->nc && f < 0; i++) if (j->c[i].id == id && !strcmp(j->c[i].media, mt)) f = i;
    if (f >= 0) { j->c[f].score += sc; continue; }
    if (j->nc >= j->cap) { int nc2 = j->cap ? j->cap * 2 : 64; Cand *n2 = realloc(j->c, sizeof(Cand) * (size_t)nc2); if (!n2) continue; j->c = n2; j->cap = nc2; }
    Cand *c = &j->c[j->nc++]; memset(c, 0, sizeof *c); c->id = id; snprintf(c->media, sizeof c->media, "%s", isTv ? "tv" : "movie"); c->score = sc;
    Item *it = &c->it; snprintf(it->id, sizeof it->id, "tmdb:%d", id); snprintf(it->type, sizeof it->type, "%s", isTv ? "series" : "movie"); snprintf(it->name, sizeof it->name, "%s", nm);
    snprintf(it->poster, sizeof it->poster, "https://image.tmdb.org/t/p/w342%s", pp); if (*bp) snprintf(it->background, sizeof it->background, "https://image.tmdb.org/t/p/w1280%s", bp);
    snprintf(it->description, sizeof it->description, "%s", js_str(x, "overview", "")); }
  net_json_free(js); fy_done_one(j);
}
static void on_fy_find(int st, const unsigned char *body, size_t len, void *ud) {
  (void)len; FyStep *p = ud; FyJob *j = p->j; int k = p->k;
  cJSON *js = st == 200 ? net_json(body) : NULL; int tv = !strcmp(j->s[k].type, "series");
  const cJSON *arr = js_arr(js, tv ? "tv_results" : "movie_results"); const cJSON *f = arr ? cJSON_GetArrayItem(arr, 0) : NULL; int id = f ? (int)js_num(f, "id", 0) : 0; net_json_free(js);
  if (id <= 0) { free(p); fy_done_one(j); return; }
  j->seedTmdb[k] = id; char lang[24], reg[8], path[160]; place(lang, sizeof lang, reg, sizeof reg);
  snprintf(path, sizeof path, "/%s/%d/recommendations?language=%s&page=1", tv ? "tv" : "movie", id, lang);
  if (!tmdb_request(path, on_fy_recs, p)) { free(p); fy_done_one(j); }
}
static void foryou_fetch(const char *raw, int n, void (*cb)(ItemList *, int, void *), void *ud) {
  FyJob *j = calloc(1, sizeof *j); j->cb = cb; j->ud = ud; j->max = n > 0 && n < 20 ? 20 : n > 0 ? n : 20; j->kids = kids_on();
  if (!strncmp(raw, "r/", 2)) { snprintf(j->want, sizeof j->want, "%s", raw + 2); j->ns = seeds(j->s, 6, 0); }
  else { char id[24] = "", ty[16] = ""; sscanf(raw + 2, "%23[^/]/%15s", id, ty); snprintf(j->s[0].id, sizeof j->s[0].id, "%s", id); snprintf(j->s[0].type, sizeof j->s[0].type, "%s", ty); j->s[0].w = 1; j->ns = id[0] ? 1 : 0; }
  if (!j->ns) { fy_finish(j); return; }
  j->left = j->ns;
  for (int k = 0; k < j->ns; k++) { FyStep *p = malloc(sizeof *p); p->j = j; p->k = k; char path[96]; snprintf(path, sizeof path, "/find/%s?external_source=imdb_id", j->s[k].id);
    if (!tmdb_request(path, on_fy_find, p)) { free(p); if (--j->left == 0) { fy_finish(j); return; } } }
}

/* ---- (Stremio Claude) c/<type>/<genre>: one page of Cinemeta's list, kept to children's titles (total: the titles in the
   answer, so the next page is asked from its end) */
static void cm_url(const char *raw, int skip, char *out, size_t cap) { char ty[16] = "", g[48] = ""; sscanf(raw + 2, "%15[^/]/%47s", ty, g);
  if (skip > 0) snprintf(out, cap, CINEMETA "/catalog/%s/top/genre=%s&skip=%d.json", ty, g, skip); else snprintf(out, cap, CINEMETA "/catalog/%s/top/genre=%s.json", ty, g); }
static ItemList *cm_parse(const unsigned char *body, const KReq *r, int *more) {
  cJSON *j = body ? net_json(body) : NULL; const cJSON *ms = js_arr(j, "metas"), *x; int n = ms ? cJSON_GetArraySize(ms) : 0, series = !strcmp(r->type, "series");
  ItemList *l = calloc(1, sizeof *l); l->items = calloc(n ? (size_t)n : 1, sizeof(Item)); l->total = j ? n : -1; if (more) *more = n >= 20;
  if (ms) cJSON_ArrayForEach(x, ms) { if (l->n >= r->max) break; if (!cm_id(x)[0] || !js_str(x, "poster", "")[0] || !cm_safe(x, series)) continue; cm_item(&l->items[l->n++], x, r->type); }
  net_json_free(j); return l; }
static void on_cm(int st, const unsigned char *body, size_t len, void *ud) { (void)len; KReq *r = ud; ItemList *l = cm_parse(st == 200 ? body : NULL, r, NULL); r->cb(l, 0, r->ud); free(r); }
static void on_cm_page(int st, const unsigned char *body, size_t len, void *ud) { (void)len; KReq *r = ud; int more = 0; ItemList *l = st == 200 ? cm_parse(body, r, &more) : NULL; r->pcb(l, more, r->ud); free(r); }

/* q/<type>/<words>: a search. The known titles holding every word first; then Cinemeta's answers, each one known or
   with its page's genres for children (asked of its page: a search's answer says no genres), in Cinemeta's order */
#define QMAX 12
typedef struct { void (*cb)(ItemList *, int, void *); void *ud; char type[16]; ItemList *l; int left, nc; Item c[QMAX]; int ok[QMAX]; } QJob;
typedef struct { QJob *j; int k; } QStep;
static void url_dec(const char *s, char *out, size_t cap) { size_t n = 0; for (; *s && n + 1 < cap; s++) { unsigned v;
  if (*s == '%' && isxdigit((unsigned char)s[1]) && isxdigit((unsigned char)s[2]) && sscanf(s + 1, "%2x", &v) == 1) { out[n++] = (char)v; s += 2; } else out[n++] = *s == '+' ? ' ' : *s; } out[n] = 0; }
static int words_in(const char *q, const char *name) { char l[256]; size_t i = 0; for (; name[i] && i < sizeof l - 1; i++) l[i] = (char)tolower((unsigned char)name[i]); l[i] = 0;
  char w[64]; const char *p = q; int any = 0; while (*p) { while (*p == ' ') p++; size_t k = 0; while (*p && *p != ' ' && k < sizeof w - 1) w[k++] = (char)tolower((unsigned char)*p++); w[k] = 0; if (!k) break;
    if (!strstr(l, w)) return 0; any = 1; } return any; }
static int q_has(const ItemList *l, const char *id) { for (int i = 0; i < l->n; i++) if (!strcmp(l->items[i].id, id)) return 1; return 0; }
static void q_finish(QJob *j) { for (int k = 0; k < j->nc; k++) if (j->ok[k] && !q_has(j->l, j->c[k].id) && j->l->n < 40) j->l->items[j->l->n++] = j->c[k];
  j->l->total = j->l->n; j->cb(j->l, 0, j->ud); free(j); }
static void on_q_meta(int st, const unsigned char *body, size_t len, void *ud) {
  (void)len; QStep *p = ud; QJob *j = p->j; int k = p->k; free(p);
  cJSON *js = st == 200 ? net_json(body) : NULL; const cJSON *m = js_obj(js, "meta"); if (m && cm_safe(m, !strcmp(j->type, "series"))) j->ok[k] = 1; net_json_free(js);
  if (--j->left == 0) q_finish(j); }
static void on_q(int st, const unsigned char *body, size_t len, void *ud) {
  (void)len; QJob *j = ud; cJSON *js = st == 200 ? net_json(body) : NULL; const cJSON *ms = js_arr(js, "metas"), *x;
  if (!js && !j->l->n) j->l->total = -1;
  if (ms) cJSON_ArrayForEach(x, ms) { if (j->nc >= QMAX) break; const char *id = cm_id(x); if (strncmp(id, "tt", 2) || !js_str(x, "poster", "")[0] || q_has(j->l, id)) continue;
    int k = j->nc++; cm_item(&j->c[k], x, j->type); j->ok[k] = listed(id); }
  net_json_free(js); j->left = 1; /* (held until every page is asked) */
  for (int k = 0; k < j->nc; k++) { if (j->ok[k]) continue; QStep *p = malloc(sizeof *p); if (!p) continue; p->j = j; p->k = k; char u[160];
    snprintf(u, sizeof u, CINEMETA "/meta/%s/%s.json", j->type, j->c[k].id); j->left++; if (!net_get_first(u, on_q_meta, p)) { free(p); j->left--; } }
  if (--j->left == 0) q_finish(j); }
static void kids_query(const char *raw, const char *type, void (*cb)(ItemList *, int, void *), void *ud) {
  QJob *j = calloc(1, sizeof *j); j->cb = cb; j->ud = ud; snprintf(j->type, sizeof j->type, "%s", type); j->l = calloc(1, sizeof *j->l); j->l->items = calloc(40, sizeof(Item));
  const char *enc = strchr(raw + 2, '/'); enc = enc ? enc + 1 : ""; char q[200]; url_dec(enc, q, sizeof q); int series = !strcmp(type, "series");
  for (int i = 0; i < NKT && j->l->n < 10; i++) if (KT[i].series == series && words_in(q, KT[i].name)) kt_item(&j->l->items[j->l->n++], &KT[i]);
  char u[400]; snprintf(u, sizeof u, CINEMETA "/catalog/%s/top/search=%s.json", type, enc);
  if (!net_get_first(u, on_q, j)) q_finish(j); }

void kids_fetch(const char *url, const char *type, int n, void (*cb)(ItemList *, int, void *), void *ud) {
  const char *raw = url + sizeof PFX - 1;
  if (jw_handles(raw)) { jw_fetch(raw, type, n, cb, ud); return; } /* (Stremio Claude: a platform's real lists, from Netflix and JustWatch) */
  if (!strncmp(raw, "s/", 2)) { ItemList *l = calloc(1, sizeof *l); l->items = calloc(1, sizeof(Item)); surprise_item(&l->items[0]); l->n = l->total = 1; cb(l, 0, ud); return; }
  if (!strncmp(raw, "r/", 2) || !strncmp(raw, "b/", 2)) { foryou_fetch(raw, n, cb, ud); return; } /* (For you, Because you watched) */
  if (!strncmp(raw, "l/", 2)) { cb(kt_list(raw[2] == 's', 0, n > 0 && n > 40 ? n : 40, NULL), 0, ud); return; } /* (Stremio Claude: the children's titles known here) */
  if (!strncmp(raw, "q/", 2)) { kids_query(raw, type, cb, ud); return; } /* (a search without a TMDB key) */
  KReq *r = calloc(1, sizeof *r); snprintf(r->type, sizeof r->type, "%s", type); r->max = n > 0 ? n : 20; r->cb = cb; r->ud = ud;
  if (!strncmp(raw, "c/", 2)) { char u[300]; cm_url(raw, 0, u, sizeof u); r->max = 50; if (!net_get(u, on_cm, r)) { ItemList *l = calloc(1, sizeof *l); l->items = calloc(1, sizeof(Item)); l->total = -1; free(r); cb(l, 0, ud); } return; } /* (Cinemeta's list, children's titles only) */
  if (!strcmp(raw, "o/")) { if (!offline_platforms(on_list, r)) { ItemList *l = calloc(1, sizeof *l); l->items = calloc(1, sizeof(Item)); l->total = -1; free(r); cb(l, 0, ud); } return; } /* (Stremio Claude: Home's row of platforms without a TMDB key; it was sent to TMDB, which has no key to answer with, and the row stayed hidden) */
  const char *p = tmdb_path(url, &r->filter);
  if (!tmdb_request(p, !strncmp(raw, "u/", 2) ? on_up : on_list, r)) { ItemList *l = calloc(1, sizeof *l); l->items = calloc(1, sizeof(Item)); l->total = -1; free(r); cb(l, 0, ud); }
}
void kids_page(const char *url, const char *type, int skip, void (*cb)(ItemList *, int, void *), void *ud) {
  KReq *r = calloc(1, sizeof *r); snprintf(r->type, sizeof r->type, "%s", type); r->max = 40; r->pcb = cb; r->ud = ud;
  { const char *raw = url + sizeof PFX - 1;
    if (jw_handles(raw)) { free(r); cb(NULL, 0, ud); return; } /* (one page each) */
    if (!strncmp(raw, "l/", 2)) { int more = 0; ItemList *l = kt_list(raw[2] == 's', skip, 40, &more); free(r); cb(l, more, ud); return; }
    if (!strncmp(raw, "q/", 2)) { free(r); cb(NULL, 0, ud); return; }
    if (!strncmp(raw, "c/", 2)) { char u[300]; cm_url(raw, skip, u, sizeof u); r->max = 50; if (skip >= 500 || !net_get(u, on_cm_page, r)) { free(r); cb(NULL, 0, ud); } return; } }
  if (!strcmp(url + sizeof PFX - 1, "o/")) { if (!offline_platforms(on_page, r)) { free(r); cb(NULL, 0, ud); } return; } /* (Stremio Claude) the platforms without a TMDB key */
  char path[600]; const char *p = tmdb_path(url, &r->filter); snprintf(path, sizeof path, "%s&page=%d", p, skip / 20 + 1);
  if (!tmdb_request(path, on_page, r)) { free(r); cb(NULL, 0, ud); }
}

/* a TMDB title opened: its IMDb id first (the addons find streams by it), then its page */
static unsigned openGen;
static void on_ext(int st, const unsigned char *body, size_t len, void *ud) {
  (void)len; Item *it = ud; unsigned g = (unsigned)(uintptr_t)0; (void)g;
  cJSON *j = st == 200 ? net_json(body) : NULL; const char *imdb = js_str(j, "imdb_id", "");
  if (it->ep == (int)openGen && !strncmp(imdb, "tt", 2)) { DetailParams p; memset(&p, 0, sizeof p); p.it = *it; p.it.ep = 0; snprintf(p.it.id, sizeof p.it.id, "%s", imdb); app_go(SCR_DETAIL, &p, 0); }
  else if (it->ep == (int)openGen) toast(T("Nothing found."), 2000, NULL);
  net_json_free(j); free(it);
}
int kids_open(const Item *it) {
  if (!strcmp(it->id, "surp:")) { surprise_show(); return 1; } /* (Surprise me) */
  { extern int platform_open(const Item *it); if (platform_open(it)) return 1; } /* (a platform: its page) */
  if (strncmp(it->id, "tmdb:", 5)) return 0;
  Item *c = malloc(sizeof *c); if (!c) return 1; *c = *it; c->ep = (int)++openGen; /* (ep carries which press this is: only the last one opens) */
  char path[64]; snprintf(path, sizeof path, "/%s/%d/external_ids", !strcmp(it->type, "series") ? "tv" : "movie", atoi(it->id + 5));
  if (!tmdb_request(path, on_ext, c)) { free(c); toast(T("Nothing found."), 2000, NULL); }
  return 1;
}
