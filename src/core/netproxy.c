/* (Stremio Claude) the person's own proxy (core/netproxy.h) */
#include "core/netproxy.h"
#include "core/net.h"
#include "core/store.h"
#include "core/httpd.h"
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include <dlfcn.h>
#include <stdlib.h>
#include <SDL2/SDL.h>
#include "platform/plat.h"

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static char sent[200]; static int hasSent; static unsigned gen;
static int mode_n(const char *m) { return !strcmp(m, "always") ? 2 : !strcmp(m, "off") ? 0 : 1; }
/* Cloudflare WARP built in (libsbwarp.so, tools/warp): a free WARP device of this TV's, its tunnel in the app alone and
   a SOCKS5 proxy on 127.0.0.1 for the app's requests. On by default, on "when blocked": nothing changes until an
   addon's address can't be reached from here */
#define WARP_PROXY "socks5h://127.0.0.1:40871"
static volatile int warpSt; /* 0 not started, 1 starting, 2 running, 3 failed */
static volatile int curMode = 1; static char warpErr[200], dataDir[1024];
static int warp_wanted(void) { return strcmp(store_root_get("netWarp", "true"), "false") != 0; }
static void apply(void) { curMode = mode_n(netproxy_mode()); if (warp_wanted() && warpSt == 2) net_proxy_set(WARP_PROXY, curMode); else net_proxy_set(warp_wanted() ? "" : store_root_get("netProxy", ""), curMode); }
static int warp_run(void *x) { (void)x;
  char p[1200];
#ifdef SB_ANDROID
  { const char *d = getenv("SB_LIBDIR"); if (d) snprintf(p, sizeof p, "%s/libsbwarp.so", d); else snprintf(p, sizeof p, "libsbwarp.so"); } /* the APK's native library folder (the TV's OriginActivity sets it; the phone's loader finds it by name) */
#else
  { char *base = SDL_GetBasePath(); snprintf(p, sizeof p, "%slibsbwarp.so", base ? base : ""); SDL_free(base); }
#endif
  void *h = dlopen(p, RTLD_NOW | RTLD_LOCAL);
  if (!h) { snprintf(warpErr, sizeof warpErr, "%s", "not in this build"); fprintf(stderr, "[warp] no library: %s\n", dlerror()); warpSt = 3; return 0; }
  int (*st)(const char *, int) = (int (*)(const char *, int))dlsym(h, "SbWarpStart"); char *(*er)(void) = (char *(*)(void))dlsym(h, "SbWarpError");
  if (!st) { snprintf(warpErr, sizeof warpErr, "%s", "not in this build"); warpSt = 3; return 0; }
  if (st(dataDir, 40871) != 0) { char *e = er ? er() : NULL; snprintf(warpErr, sizeof warpErr, "%s", e && *e ? e : "it didn't start"); free(e); warpSt = 3; return 0; }
  warpSt = 2; if (strcmp(store_root_get("netWarp", "true"), "false") != 0) net_proxy_set(WARP_PROXY, curMode); /* (read once: the setting changes on the main thread, which applies it again) */
  fprintf(stderr, "[warp] on: addons blocked here go through Cloudflare WARP\n"); return 0; }
static void warp_start(void) { if (warpSt == 1 || warpSt == 2) return; warpSt = 1; warpErr[0] = 0; SDL_Thread *t = SDL_CreateThread(warp_run, "warp", NULL); if (t) SDL_DetachThread(t); else warpSt = 3; }
int netproxy_warp(void) { return warp_wanted(); }
int netproxy_warp_state(void) { return warpSt; }
const char *netproxy_warp_error(void) { return warpErr; }
void netproxy_set_warp(int on) { store_root_set("netWarp", on ? "true" : "false"); if (on) warp_start(); apply(); }
const char *netproxy_addr(void) { return store_root_get("netProxy", ""); }
const char *netproxy_mode(void) { return store_root_get("netProxyMode", "auto"); }
void netproxy_set_mode(const char *m) { store_root_set("netProxyMode", m); apply(); }
void netproxy_clear(void) { store_root_set("netProxy", ""); apply(); fprintf(stderr, "[net] the proxy removed\n"); }
unsigned netproxy_generation(void) { return gen; }
/* the phone page's Save, on the server's thread: tidied ("host:port", or with http:// socks5:// socks5h://), tried, then
   handed to the main thread to keep */
static int on_sent(const char *in) {
  char a[200]; size_t n = 0; for (const char *p = in; *p && n + 1 < sizeof a; p++) if (!isspace((unsigned char)*p)) a[n++] = *p; a[n] = 0;
  if (!n || !strchr(a, ':')) return 0;
  if (strstr(a, "://") && strncmp(a, "http://", 7) && strncmp(a, "socks5://", 9) && strncmp(a, "socks5h://", 10) && strncmp(a, "socks4://", 9)) return 0;
  if (!net_proxy_check(a)) return 0;
  pthread_mutex_lock(&mu); snprintf(sent, sizeof sent, "%s", a); hasSent = 1; pthread_mutex_unlock(&mu); return 1; }
int netproxy_submit(const char *addr) { return addr && on_sent(addr); } /* (the phone: an address pasted in its own Settings) */
int netproxy_take(void) {
  char a[200]; int got = 0; pthread_mutex_lock(&mu); if (hasSent) { snprintf(a, sizeof a, "%s", sent); hasSent = 0; got = 1; } pthread_mutex_unlock(&mu);
  if (!got) return 0; store_root_set("netProxy", a); apply(); gen++; fprintf(stderr, "[net] a proxy kept\n"); return 1; }
void netproxy_load(void) { snprintf(dataDir, sizeof dataDir, "%s", plat_data_dir()); apply(); httpd_set_proxy_handler(on_sent); if (warp_wanted()) warp_start(); }
