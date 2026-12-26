#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define NCAT 16
#define CINEMETA "https://v3-cinemeta.strem.io"
#define T(s) (s)
typedef struct { char id[64], name[128], type[32]; } Item;
typedef struct { int n; Item *items; } ItemList;
typedef struct { char type[32], url[512]; } CatalogDef;
static struct { char q[48], link[2100]; int zone, ri, si, ngh, nsug, catalogOnly, catPending, ncat, drawn, topDone, topFail, allFailed, catDone[NCAT], catFail[NCAT], collDone, loading, final, staged, livePending; unsigned tok; double firstAt, catAt; ItemList items, cat[NCAT], top, coll; } S;
static const char *mode="all";
static int ndefs, suggestions, collections, catalogs, merges;
static char requested[NCAT][512];
static const char *store_get(const char*k,const char*d) {(void)k;(void)d;return mode;}
static int catalog_only(void) { return !strcmp(store_get("searchSource", "all"), "catalog"); }
static void itemlist_clear(ItemList*l){free(l->items);l->items=NULL;l->n=0;}
static void show(Item*i,int n){itemlist_clear(&S.items);S.items.items=i;S.items.n=n;}
static void results_draw_state(void){}
static int is_link(const char*s){return !strncmp(s,"http",4);}
static void on_sug(void){}
static void on_coll(void){}
static void on_cat(void){}
static void sb_suggest(const char*p,void(*cb)(void),void*ud){(void)p;(void)cb;(void)ud;suggestions++;}
static int tmdb_request(const char*p,void(*cb)(void),void*ud){(void)p;(void)cb;(void)ud;collections++;return 1;}
static const char *i18n_lang(void){return "en";}
static double app_now(void){return 1;}
static void urlenc(const char*s,char*out,size_t cap){snprintf(out,cap,"%s",s);}
static int sb_search_defs(const char*q,CatalogDef*d,int max){(void)q;(void)max;for(int i=0;i<ndefs;i++){snprintf(d[i].url,sizeof d[i].url,"https://addon.test/%d",i);strcpy(d[i].type,"movie");}return ndefs;}
static void sb_catalog_url(const char*u,const char*t,int limit,void(*cb)(void),void*ud){(void)t;(void)limit;(void)cb;(void)ud;snprintf(requested[catalogs++],512,"%s",u);}
static void merge(void){merges++;}
/* Actual source functions extracted by run.sh. */
#include "search-functions.inc"
static void reset(void){itemlist_clear(&S.items);memset(&S,0,sizeof S);mode="all";ndefs=suggestions=collections=catalogs=merges=0;strcpy(S.q,"drive");}
static void run_catalogs(void){S.catPending=0;cat_go();}
int main(void){
 reset();live();assert(suggestions==1&&collections==1&&!S.topDone);run_catalogs();assert(catalogs==2&&strstr(requested[0],CINEMETA)&&strstr(requested[1],CINEMETA));
 reset();ndefs=1;live();run_catalogs();assert(suggestions==1&&collections==1&&catalogs==1&&strstr(requested[0],"addon.test"));
 reset();mode="catalog";ndefs=2;live();assert(S.topDone&&S.collDone&&S.nsug==0&&!suggestions&&!collections);run_catalogs();assert(catalogs==2&&!strstr(requested[0],CINEMETA));
 reset();mode="catalog";live();run_catalogs();assert(!catalogs&&!suggestions&&!collections&&merges==1&&S.topDone&&S.collDone&&!S.catPending);
 reset();live();S.items.items=calloc(1,sizeof(Item));S.items.n=1;S.ngh=S.nsug=3;unsigned old=S.tok;mode="catalog";refresh_source();assert(S.tok==old+1&&S.catalogOnly&&!S.items.n&&!S.ngh&&!S.nsug&&suggestions==1);
 mode="all";refresh_source();assert(!S.catalogOnly&&suggestions==2);
 reset();mode="catalog";live();assert(S.catPending);S.q[0]=0;live();assert(!S.catPending&&!S.loading&&S.final);
 reset();mode="catalog";strcpy(S.q,"https://test");live();assert(!S.catPending&&!suggestions&&!collections&&S.items.n==1);
 reset();puts("search source tests passed");return 0;
}
