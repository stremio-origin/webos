/* Stremio Claude: each platform's real lists for this country, asked by the TV itself (no key, no server of ours).
   - Netflix's own Top 10: its official page netflix.com/tudum/top10/<language>/<country> (films) and .../tv (series),
     the ten cards of the current week as Netflix publishes them, with Netflix's own pictures and title logos; each name
     is then found on JustWatch (one request for all ten) for its IMDb id, so the addons find its streams.
   - Every platform (Netflix too): JustWatch's public catalogue, by country: the daily Top 10 of that platform,
     what was added in the last days, trending, popular, acclaimed and each genre, in the app's language.
   The country is this connection's (Cloudflare's /cdn-cgi/trace says "loc=ES"), kept for the next launch; until it
   is known, the TV's language region. Addresses inside the app: "tmdbk:j/<kind>/<package>/<m|s>/<genres>" and
   "tmdbk:n/<m|s>" (core/kids.c sends them here). */
#include "core/jwrank.h"
#include "core/net.h"
#include "core/json.h"
#include "core/kids.h"
#include "core/i18n.h"
#include "platform/plat.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <time.h>

#define JW_API "https://apis.justwatch.com/graphql"
#define JW_IMG "https://images.justwatch.com"
#define NF_TOP "https://www.netflix.com/tudum/top10"
#define DESK_UA "User-Agent: Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0 Safari/537.36"

/* ---- the country: this connection's, else the TV's language ---- */
static char geo[4]; static int geoAsked;
static void geo_path(char *out, size_t cap) { snprintf(out, cap, "%s/geo-country.txt", plat_data_dir()); }
static int geo_ok(const char *s) { return s && isupper((unsigned char)s[0]) && isupper((unsigned char)s[1]) && !s[2] && strcmp(s, "XX") && strcmp(s, "T1"); }
static void on_geo(int st, const unsigned char *body, size_t len, void *ud) {
  (void)len; (void)ud; if (st != 200 || !body) return; const char *p = strstr((const char *)body, "\nloc="); if (!p) p = !strncmp((const char *)body, "loc=", 4) ? (const char *)body - 1 : NULL; if (!p) return;
  char c[4] = { p[5], p[6], 0, 0 }; if (!geo_ok(c)) return;
  if (strcmp(c, geo)) { snprintf(geo, sizeof geo, "%s", c); char fp[1200]; geo_path(fp, sizeof fp); FILE *f = fopen(fp, "w"); if (f) { fputs(geo, f); fclose(f); } fprintf(stderr, "[jw] country %s (this connection)\n", geo); } }
void jw_geo_start(void) {
  if (geoAsked) return; geoAsked = 1;
  char fp[1200]; geo_path(fp, sizeof fp); FILE *f = fopen(fp, "r"); if (f) { char b[8] = ""; if (fgets(b, sizeof b, f)) { b[strcspn(b, "\r\n ")] = 0; if (geo_ok(b)) snprintf(geo, sizeof geo, "%s", b); } fclose(f); } /* (the last launch's, at once) */
  net_get("https://www.cloudflare.com/cdn-cgi/trace", on_geo, NULL); }
const char *jw_region(void) { const char *dev = getenv("SB_COUNTRY"); if (geo_ok(dev)) return dev; /* (development: another country, for screenshots) */ jw_geo_start(); return geo; }

/* the TV's language and this country */
static void place(char *lang, size_t lc, char *reg, size_t rc) {
  const char *l = plat_ui_locale(); if (!l || !*l) l = "en-US"; char b[24]; snprintf(b, sizeof b, "%s", l); char *u = strchr(b, '_'); if (u) *u = '-';
  snprintf(lang, lc, "%.2s", b); for (char *p = lang; *p; p++) *p = (char)tolower((unsigned char)*p);
  const char *ui = i18n_lang(); if (ui && strlen(ui) >= 2 && strcmp(ui, "auto")) { snprintf(lang, lc, "%.2s", ui); for (char *p = lang; *p; p++) *p = (char)tolower((unsigned char)*p); } /* (the app's own language first) */
  const char *g = jw_region(); if (geo_ok(g)) { snprintf(reg, rc, "%s", g); return; }
  const char *d = strchr(b, '-'); snprintf(reg, rc, "%s", d && strlen(d + 1) == 2 ? d + 1 : "US"); for (char *p = reg; *p; p++) *p = (char)toupper((unsigned char)*p); }

/* ---- the platforms JustWatch knows: their TMDB provider id (the app's "plat:<id>") and JustWatch's code ---- */
static const struct { int id; const char *pkg; } PK[] = {
  { 8, "nfx" }, { 1796, "nfx" }, { 337, "dnp" }, { 1899, "mxx" }, { 384, "mxx" }, { 119, "prv" }, { 9, "prv" }, { 350, "atp" }, { 149, "mvs" }, { 2241, "mp9" },
  { 283, "cru" }, { 531, "pmp" }, { 15, "hlu" }, { 386, "pcp" }, { 1773, "sst" }, { 63, "fil" }, { 64, "fip" }, { 35, "wki" }, { 62, "atr" }, { 541, "rtv" },
  { 11, "mbi" }, { 393, "flx" }, { 223, "hay" }, { 300, "ptv" } };
const char *jw_package(int id) { for (size_t i = 0; i < sizeof PK / sizeof PK[0]; i++) if (PK[i].id == id) return PK[i].pkg; return NULL; }

/* ---- the countries: Netflix's page names and each one's name ---- */
static const struct { const char *iso, *slug, *name; } CC[] = {
  { "ES", "spain", "Spain" }, { "MX", "mexico", "Mexico" }, { "AR", "argentina", "Argentina" }, { "CO", "colombia", "Colombia" }, { "CL", "chile", "Chile" },
  { "PE", "peru", "Peru" }, { "VE", "venezuela", "Venezuela" }, { "EC", "ecuador", "Ecuador" }, { "UY", "uruguay", "Uruguay" }, { "PY", "paraguay", "Paraguay" },
  { "BO", "bolivia", "Bolivia" }, { "CR", "costa-rica", "Costa Rica" }, { "PA", "panama", "Panama" }, { "GT", "guatemala", "Guatemala" }, { "HN", "honduras", "Honduras" },
  { "SV", "el-salvador", "El Salvador" }, { "NI", "nicaragua", "Nicaragua" }, { "DO", "dominican-republic", "Dominican Republic" }, { "US", "united-states", "United States" },
  { "CA", "canada", "Canada" }, { "GB", "united-kingdom", "United Kingdom" }, { "IE", "ireland", "Ireland" }, { "FR", "france", "France" }, { "DE", "germany", "Germany" },
  { "IT", "italy", "Italy" }, { "PT", "portugal", "Portugal" }, { "BR", "brazil", "Brazil" }, { "NL", "netherlands", "Netherlands" }, { "BE", "belgium", "Belgium" },
  { "CH", "switzerland", "Switzerland" }, { "AT", "austria", "Austria" }, { "SE", "sweden", "Sweden" }, { "NO", "norway", "Norway" }, { "DK", "denmark", "Denmark" },
  { "FI", "finland", "Finland" }, { "PL", "poland", "Poland" }, { "CZ", "czech-republic", "Czech Republic" }, { "GR", "greece", "Greece" }, { "RO", "romania", "Romania" },
  { "HU", "hungary", "Hungary" }, { "TR", "turkey", "Turkey" }, { "IL", "israel", "Israel" }, { "AU", "australia", "Australia" }, { "NZ", "new-zealand", "New Zealand" },
  { "JP", "japan", "Japan" }, { "KR", "south-korea", "South Korea" }, { "IN", "india", "India" }, { "ZA", "south-africa", "South Africa" }, { "SA", "saudi-arabia", "Saudi Arabia" },
  { "AE", "united-arab-emirates", "United Arab Emirates" }, { "MA", "morocco", "Morocco" }, { "EG", "egypt", "Egypt" }, { "UA", "ukraine", "Ukraine" }, { "HR", "croatia", "Croatia" },
  { "SK", "slovakia", "Slovakia" }, { "SI", "slovenia", "Slovenia" }, { "BG", "bulgaria", "Bulgaria" }, { "RS", "serbia", "Serbia" }, { "LU", "luxembourg", "Luxembourg" },
  { "PH", "philippines", "Philippines" }, { "TH", "thailand", "Thailand" }, { "SG", "singapore", "Singapore" }, { "MY", "malaysia", "Malaysia" }, { "ID", "indonesia", "Indonesia" },
  { "TW", "taiwan", "Taiwan" }, { "HK", "hong-kong", "Hong Kong" }, { "VN", "vietnam", "Vietnam" } };
const char *jw_netflix_country(const char *reg) { for (size_t i = 0; i < sizeof CC / sizeof CC[0]; i++) if (!strcmp(CC[i].iso, reg)) return CC[i].slug; return NULL; }
const char *jw_country_name(const char *reg) { for (size_t i = 0; i < sizeof CC / sizeof CC[0]; i++) if (!strcmp(CC[i].iso, reg)) return T(CC[i].name); return reg; }

/* ---- one title of JustWatch's as a card ---- */
static void jw_img(char *out, size_t cap, const char *path, const char *profile) { /* "/poster/345847780/{profile}/toy-story-5.{format}" */
  out[0] = 0; if (!path || !*path) return; char b[400]; size_t o = 0;
  for (const char *p = path; *p && o + 24 < sizeof b; ) { if (!strncmp(p, "{profile}", 9)) { o += (size_t)snprintf(b + o, sizeof b - o, "%s", profile); p += 9; } else if (!strncmp(p, "{format}", 8)) { o += (size_t)snprintf(b + o, sizeof b - o, "jpg"); p += 8; } else b[o++] = *p++; }
  b[o] = 0; snprintf(out, cap, JW_IMG "%s", b); }
static int jw_item(Item *it, const cJSON *content, const char *type) {
  const cJSON *ex = js_obj(content, "externalIds"); const char *imdb = js_str(ex, "imdbId", ""); if (strncmp(imdb, "tt", 2)) return 0; /* (the addons find streams by IMDb id) */
  memset(it, 0, sizeof *it); snprintf(it->id, sizeof it->id, "%s", imdb); snprintf(it->type, sizeof it->type, "%s", type);
  const char *nm = js_str(content, "title", ""); while (*nm == ' ') nm++; snprintf(it->name, sizeof it->name, "%s", nm);
  jw_img(it->poster, sizeof it->poster, js_str(content, "posterUrl", ""), "s592");
  const cJSON *bd = js_arr(content, "backdrops"); if (bd && cJSON_GetArraySize(bd) > 0) jw_img(it->background, sizeof it->background, js_str(cJSON_GetArrayItem(bd, 0), "backdropUrl", ""), "s1440");
  if (!it->background[0]) snprintf(it->background, sizeof it->background, "https://images.metahub.space/background/medium/%s/img", imdb);
  if (!it->poster[0]) snprintf(it->poster, sizeof it->poster, "https://images.metahub.space/poster/small/%s/img", imdb);
  snprintf(it->logo, sizeof it->logo, "https://images.metahub.space/logo/medium/%s/img", imdb);
  snprintf(it->description, sizeof it->description, "%s", js_str(content, "shortDescription", ""));
  int y = (int)js_num(content, "originalReleaseYear", 0); if (y > 1800) snprintf(it->metaLine, sizeof it->metaLine, "%d", y);
  return 1; }
static int has_id(const ItemList *l, const char *id) { for (int i = 0; i < l->n; i++) if (!strcmp(l->items[i].id, id)) return 1; return 0; }
static ItemList *list_new(int cap) { ItemList *l = calloc(1, sizeof *l); if (!l) return NULL; l->items = calloc(cap > 0 ? (size_t)cap : 1, sizeof(Item)); if (!l->items) { free(l); return NULL; } return l; }
static void list_fail(void (*cb)(ItemList *, int, void *), void *ud) { ItemList *l = list_new(1); if (l) l->total = -1; cb(l, 0, ud); }

/* the fields of a title, asked the same way everywhere */
#define CF "content(country:$c,language:$l){title shortDescription originalReleaseYear posterUrl backdrops{backdropUrl} externalIds{imdbId}}"

typedef struct { void (*cb)(ItemList *, int, void *); void *ud; char type[16]; int max; } JReq;

/* every edge of every answer (aliases in order: one list, each title once) */
static void on_jw(int st, const unsigned char *body, size_t len, void *ud) {
  (void)len; JReq *r = ud; cJSON *j = st == 200 && body ? net_json(body) : NULL; const cJSON *d = js_obj(j, "data"), *q;
  if (!d) { if (j && js_arr(j, "errors")) fprintf(stderr, "[jw] error: %.200s\n", body); net_json_free(j); list_fail(r->cb, r->ud); free(r); return; }
  ItemList *l = list_new(r->max); if (!l) { net_json_free(j); list_fail(r->cb, r->ud); free(r); return; }
  cJSON_ArrayForEach(q, d) { const cJSON *e = js_arr(q, "edges"), *x; if (!e) continue;
    cJSON_ArrayForEach(x, e) { if (l->n >= r->max) break; const cJSON *n = js_obj(x, "node"), *c = js_obj(n, "content"); if (!c) c = js_obj(js_obj(n, "show"), "content"); /* (a new season: its show) */
      Item it; if (c && jw_item(&it, c, r->type) && !has_id(l, it.id)) l->items[l->n++] = it; } }
  l->total = l->n; fprintf(stderr, "[jw] %d titles\n", l->n); net_json_free(j); r->cb(l, 0, r->ud); free(r); }

static unsigned jw_post(const char *query, cJSON *vars, NetCb cb, void *ud) {
  cJSON *o = cJSON_CreateObject(); cJSON_AddStringToObject(o, "query", query); cJSON_AddItemToObject(o, "variables", vars);
  char *s = cJSON_PrintUnformatted(o); cJSON_Delete(o); if (!s) return 0;
  unsigned id = net_post_hdr_t(JW_API, s, "application/json", DESK_UA, 20000, cb, ud); free(s); return id; }
static cJSON *jw_vars(const char *reg, const char *lang) { cJSON *v = cJSON_CreateObject(); cJSON_AddStringToObject(v, "c", reg); cJSON_AddStringToObject(v, "l", lang); return v; }
static void day(char *out, size_t cap, int back) { time_t t = time(NULL) - (time_t)back * 86400; struct tm tm; gmtime_r(&t, &tm); strftime(out, cap, "%Y-%m-%d", &tm); }

/* "j/<kind>/<package>/<m|s>/<genres or ->": top (the daily Top 10), new (added in the last days), trd (trending),
   pop (popular), rat (best rated on IMDb), gen (a genre's popular) */
static void jw_list(const char *raw, const char *type, int n, void (*cb)(ItemList *, int, void *), void *ud) {
  char kind[8] = "", pkg[8] = "", obj[4] = "", gen[64] = "";
  if (sscanf(raw, "j/%7[^/]/%7[^/]/%3[^/]/%63s", kind, pkg, obj, gen) < 3) { list_fail(cb, ud); return; }
  char lang[8], reg[8]; place(lang, sizeof lang, reg, sizeof reg); int series = obj[0] == 's', kids = kids_on();
  char filt[400]; size_t o = (size_t)snprintf(filt, sizeof filt, "packages:[\"%s\"]", pkg);
  char gl[160] = ""; if (gen[0] && strcmp(gen, "-")) { size_t k = 0; char g2[64]; snprintf(g2, sizeof g2, "%s", gen); for (char *t = strtok(g2, ","); t && k + 12 < sizeof gl; t = strtok(NULL, ",")) k += (size_t)snprintf(gl + k, sizeof gl - k, "%s\"%s\"", k ? "," : "", t); }
  if (kids) { o += (size_t)snprintf(filt + o, sizeof filt - o, ",genres:[%s],excludeGenres:[\"hrr\",\"trl\",\"crm\",\"war\"]", gl[0] ? gl : "\"fml\",\"ani\""); } /* (a child's profile: children's titles only) */
  else if (gl[0]) o += (size_t)snprintf(filt + o, sizeof filt - o, ",genres:[%s]", gl);
  JReq *r = calloc(1, sizeof *r); if (!r) { list_fail(cb, ud); return; } r->cb = cb; r->ud = ud; snprintf(r->type, sizeof r->type, "%s", type); r->max = n > 0 && n < 60 ? n : 40;
  char q[2600]; const char *ot = series ? "SHOW" : "MOVIE";
  if (!strcmp(kind, "top")) { r->max = 10;
    snprintf(q, sizeof q, "query($c:Country!,$l:Language!){streamingCharts(country:$c,first:10,filter:{category:DAILY_POPULARITY_SAME_CONTENT_TYPE,objectType:%s,%s}){edges{node{" CF "}}}}", ot, filt); }
  else if (!strcmp(kind, "new")) { /* the last ten days, newest first, one request (an alias for each day) */
    size_t k = (size_t)snprintf(q, sizeof q, "query($c:Country!,$l:Language!){");
    for (int dd = 0; dd < 10 && k + 300 < sizeof q; dd++) { char ds[16]; day(ds, sizeof ds, dd);
      k += (size_t)snprintf(q + k, sizeof q - k, "d%d:newTitles(country:$c,date:\"%s\",first:12,filter:{objectTypes:[%s],%s}){edges{node{%s}}}", dd, ds, series ? "SHOW" : "MOVIE", filt, series ? "... on Season{show{" CF "}}" : "... on Movie{" CF "}"); }
    snprintf(q + k, sizeof q - k, "}"); }
  else { const char *sort = !strcmp(kind, "trd") ? "TRENDING" : !strcmp(kind, "rat") ? "IMDB_SCORE" : "POPULAR";
    snprintf(q, sizeof q, "query($c:Country!,$l:Language!){popularTitles(country:$c,first:%d,sortBy:%s,filter:{objectTypes:[%s],%s%s}){edges{node{" CF "}}}}", r->max, sort, ot, filt, !strcmp(kind, "rat") ? ",imdbVotes:{min:20000}" : ""); }
  if (!jw_post(q, jw_vars(reg, lang), on_jw, r)) { free(r); list_fail(cb, ud); } }

/* ---- Netflix's own Top 10 ---- */
static void html_text(char *out, size_t cap, const char *s, size_t n) { /* the entities of a name (&#x27; &amp; ...) */
  size_t o = 0; for (size_t i = 0; i < n && s[i] && o + 5 < cap; ) {
    if (s[i] == '&') { const char *e = memchr(s + i, ';', n - i < 10 ? n - i : 10); if (e) { size_t el = (size_t)(e - (s + i)) + 1; unsigned long cp = 0; int ok = 1;
        if (s[i + 1] == '#') cp = s[i + 2] == 'x' || s[i + 2] == 'X' ? strtoul(s + i + 3, NULL, 16) : strtoul(s + i + 2, NULL, 10);
        else if (!strncmp(s + i, "&amp;", 5)) cp = '&'; else if (!strncmp(s + i, "&quot;", 6)) cp = '"'; else if (!strncmp(s + i, "&lt;", 4)) cp = '<'; else if (!strncmp(s + i, "&gt;", 4)) cp = '>'; else if (!strncmp(s + i, "&apos;", 6)) cp = '\''; else ok = 0;
        if (ok && cp) { if (cp < 0x80) out[o++] = (char)cp; else if (cp < 0x800) { out[o++] = (char)(0xC0 | cp >> 6); out[o++] = (char)(0x80 | (cp & 63)); }
            else if (cp < 0x10000) { out[o++] = (char)(0xE0 | cp >> 12); out[o++] = (char)(0x80 | (cp >> 6 & 63)); out[o++] = (char)(0x80 | (cp & 63)); }
            else { out[o++] = (char)(0xF0 | cp >> 18); out[o++] = (char)(0x80 | (cp >> 12 & 63)); out[o++] = (char)(0x80 | (cp >> 6 & 63)); out[o++] = (char)(0x80 | (cp & 63)); }
          i += el; continue; } } }
    out[o++] = s[i++]; }
  out[o] = 0; }
/* a series' card says its season ("Trinity: Season 1", "Orgullo y prejuicio: Miniserie"): the show's name alone */
static void show_name(char *s) {
  static const char *W[] = { "Season", "Temporada", "Limited Series", "Miniserie", "Miniseries", "Serie limitada", "Part", "Parte", "Volume", "Volumen", "Vol.", "Book", "Libro", "Collection", "Colección",
    "Saison", "Staffel", "Stagione", "Temporada", "Série limitée", "Miniserie", "Sezon", "Seizoen", "Säsong", "Sesong", "Sæson", "Kausi", "Chapter", "Capítulo", "Episode", "Episodio" };
  for (;;) { char *c = strrchr(s, ':'); if (!c) return; const char *t = c + 1; while (*t == ' ') t++; int hit = 0;
    for (size_t i = 0; i < sizeof W / sizeof W[0] && !hit; i++) if (!strncasecmp(t, W[i], strlen(W[i]))) hit = 1;
    if (!hit) { /* "Temporada 2" in other orders: a number alone or ending the part */ const char *e = t + strlen(t); if (e > t && isdigit((unsigned char)e[-1]) && strlen(t) < 24) hit = 1; }
    if (!hit) return; *c = 0; size_t n = strlen(s); while (n && s[n - 1] == ' ') s[--n] = 0; } }
int jw_netflix_parse(const char *html, int series, NfCard *out, int max) {
  int n = 0; const char *p = html;
  while (n < max && (p = strstr(p, "<li data-entity-id=\"top10-"))) {
    const char *next = strstr(p + 10, "<li data-entity-id=\"top10-"); const char *end = next ? next : p + strlen(p);
    NfCard *c = &out[n]; memset(c, 0, sizeof *c);
    const char *bg = strstr(p, "background-image:url("); if (bg && bg < end) { bg += 21; const char *q = strchr(bg, ')'); if (q && q < end && q - bg < 500 && strncmp(bg, "undefined", 9)) { snprintf(c->img, sizeof c->img, "%.*s", (int)(q - bg), bg); if (strncmp(c->img, "https://", 8)) c->img[0] = 0; } }
    const char *im = strstr(p, "<img "); if (im && im < end) { const char *s = strstr(im, "src=\""), *a = strstr(im, "alt=\"");
      if (s && s < end) { s += 5; const char *q = strchr(s, '"'); if (q && q - s < 500) { char tmp[512]; html_text(tmp, sizeof tmp, s, (size_t)(q - s)); if (!strncmp(tmp, "https://", 8)) snprintf(c->logo, sizeof c->logo, "%s", tmp); } }
      if (a && a < end) { a += 5; const char *q = strchr(a, '"'); if (q && q - a < 400) html_text(c->name, sizeof c->name, a, (size_t)(q - a)); } }
    if (c->name[0]) { if (series) show_name(c->name); n++; }
    p = end; if (!next) break; }
  return n; }

typedef struct { void (*cb)(ItemList *, int, void *); void *ud; char type[16], reg[8], lang[8]; int series, n, tries; NfCard c[10]; } NReq;
static void nf_fallback(NReq *r) { /* Netflix did not answer: JustWatch's daily Top 10 of Netflix */
  char raw[64]; snprintf(raw, sizeof raw, "j/top/nfx/%c/-", r->series ? 's' : 'm'); jw_list(raw, r->type, 10, r->cb, r->ud); free(r); }
static void on_nf_ids(int st, const unsigned char *body, size_t len, void *ud) {
  (void)len; NReq *r = ud; cJSON *j = st == 200 && body ? net_json(body) : NULL; const cJSON *d = js_obj(j, "data");
  ItemList *l = d ? list_new(10) : NULL; if (!l) { net_json_free(j); nf_fallback(r); return; }
  for (int i = 0; i < r->n; i++) { const cJSON *hit = NULL; for (int pass = 0; pass < 2 && !hit; pass++) { char k[8]; snprintf(k, sizeof k, "%c%d", pass ? 'b' : 'a', i);
      const cJSON *e = js_arr(js_obj(d, k), "edges"); const cJSON *c = e && cJSON_GetArraySize(e) ? js_obj(js_obj(cJSON_GetArrayItem(e, 0), "node"), "content") : NULL; if (c && js_str(js_obj(c, "externalIds"), "imdbId", "")[0]) hit = c; }
    Item it; if (!hit || !jw_item(&it, hit, r->type) || has_id(l, it.id)) { fprintf(stderr, "[jw] netflix #%d \"%s\": not found\n", i + 1, r->c[i].name); continue; }
    if (r->c[i].img[0]) snprintf(it.background, sizeof it.background, "%s", r->c[i].img); /* (Netflix's own picture and title logo) */
    if (r->c[i].logo[0]) snprintf(it.logo, sizeof it.logo, "%s", r->c[i].logo);
    l->items[l->n++] = it; }
  l->total = l->n; fprintf(stderr, "[jw] netflix top 10 %s %s: %d of %d\n", r->reg, r->series ? "series" : "films", l->n, r->n);
  net_json_free(j); if (!l->n) { free(l->items); free(l); nf_fallback(r); return; } r->cb(l, 0, r->ud); free(r); }
static void nf_get(NReq *r);
static void on_nf_page(int st, const unsigned char *body, size_t len, void *ud) {
  (void)len; NReq *r = ud; r->n = st == 200 && body ? jw_netflix_parse((const char *)body, r->series, r->c, 10) : 0;
  if (!r->n) { if (r->tries++ == 0 && strcmp(r->lang, "en")) { snprintf(r->lang, sizeof r->lang, "en"); nf_get(r); return; } nf_fallback(r); return; } /* (its page in English, then JustWatch's) */
  /* each name found on JustWatch: on Netflix first (a), anywhere else (b), all twenty in one request */
  char q[6000]; size_t k = (size_t)snprintf(q, sizeof q, "query($c:Country!,$l:Language!"); for (int i = 0; i < r->n; i++) k += (size_t)snprintf(q + k, sizeof q - k, ",$q%d:String!", i);
  k += (size_t)snprintf(q + k, sizeof q - k, "){"); const char *ot = r->series ? "SHOW" : "MOVIE";
  for (int i = 0; i < r->n && k + 600 < sizeof q; i++) k += (size_t)snprintf(q + k, sizeof q - k,
    "a%d:popularTitles(country:$c,first:1,filter:{searchQuery:$q%d,packages:[\"nfx\"],objectTypes:[%s]}){edges{node{" CF "}}} b%d:popularTitles(country:$c,first:1,filter:{searchQuery:$q%d,objectTypes:[%s]}){edges{node{" CF "}}}", i, i, ot, i, i, ot);
  snprintf(q + k, sizeof q - k, "}");
  char jl[8]; place(jl, sizeof jl, r->reg, sizeof r->reg); cJSON *v = jw_vars(r->reg, jl); for (int i = 0; i < r->n; i++) { char nm[8]; snprintf(nm, sizeof nm, "q%d", i); cJSON_AddStringToObject(v, nm, r->c[i].name); }
  if (!jw_post(q, v, on_nf_ids, r)) nf_fallback(r); }
static void nf_get(NReq *r) {
  const char *slug = jw_netflix_country(r->reg); if (!slug) { nf_fallback(r); return; }
  char u[200]; if (strcmp(r->lang, "en")) snprintf(u, sizeof u, NF_TOP "/%s/%s%s", r->lang, slug, r->series ? "/tv" : ""); else snprintf(u, sizeof u, NF_TOP "/%s%s", slug, r->series ? "/tv" : "");
  if (!net_get_hdr(u, DESK_UA, on_nf_page, r)) nf_fallback(r); }
static void nf_top(const char *raw, const char *type, void (*cb)(ItemList *, int, void *), void *ud) {
  NReq *r = calloc(1, sizeof *r); if (!r) { list_fail(cb, ud); return; } r->cb = cb; r->ud = ud; snprintf(r->type, sizeof r->type, "%s", type); r->series = raw[2] == 's';
  place(r->lang, sizeof r->lang, r->reg, sizeof r->reg);
  if (kids_on()) { nf_fallback(r); return; } /* (a child's profile: JustWatch's, children's titles only) */
  nf_get(r); }

int jw_handles(const char *raw) { return !strncmp(raw, "j/", 2) || !strncmp(raw, "n/", 2); }
void jw_fetch(const char *raw, const char *type, int n, void (*cb)(ItemList *, int, void *), void *ud) {
  if (!strncmp(raw, "n/", 2)) nf_top(raw, type, cb, ud); else jw_list(raw, type, n, cb, ud); }
