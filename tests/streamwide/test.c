/* The stream addons are all asked at once (net_get_wide): a quick one is not held back by slow or dead ones asked before
   it, nor by the catalogs, and a list no longer wanted lets its addons go. Against tests/streamwide/server.py */
#include "core/net.h"
#include "cJSON.h"
#include <SDL2/SDL.h>
#include <stdio.h>
#include <string.h>

const char *plat_device_name(void) { return "test"; }
void plat_thread_background(int nice) { (void)nice; }
const char *update_current(void) { return "0"; }
#ifdef OLD /* how it was: -DOLD measures the wait with the shared slow workers */
#define net_get_wide net_get_timeout
#endif

static int fails, checks;
static void check(int ok, const char *what) { checks++; if (!ok) { fails++; printf("FAILED: %s\n", what); } }
typedef struct { int n, ok, cancelled; Uint32 first, last; } Tally;
static void on(int st, const unsigned char *b, size_t n, void *ud) { (void)b; (void)n; Tally *t = ud; t->n++; if (st == 200) t->ok++; if (st == -1) t->cancelled++; t->last = SDL_GetTicks(); if (!t->first) t->first = t->last; }
static int until(Tally *t, int n, Uint32 ms) { Uint32 t0 = SDL_GetTicks(); while (t->n < n && SDL_GetTicks() - t0 < ms) { net_pump(); SDL_Delay(5); } return t->n >= n; }
static int heldN; static void on_held(int st, const unsigned char *b, size_t n, void *ud) { (void)st; (void)n; cJSON *j = net_json(b), *h = cJSON_GetObjectItem(j, "held"); heldN = h ? h->valueint : -1; net_json_free(j); (void)ud; on(st, b, n, ud); }
static int held(const char *base) { char u[200]; Tally t = { 0 }; snprintf(u, sizeof u, "%s/open", base); net_get(u, on_held, &t); return until(&t, 1, 3000) ? heldN : -1; }

int main(int argc, char **argv) {
  const char *base = argc > 1 ? argv[1] : "http://127.0.0.1:8931"; char u[200];
  if (!net_init(NULL)) return 1;
  { Tally t = { 0 }; for (int i = 0; i < 50 && !t.ok; i++) { t.n = 0; snprintf(u, sizeof u, "%s/up", base); net_get(u, on, &t); until(&t, 1, 3000); if (!t.ok) SDL_Delay(100); } check(t.ok, "the server is up"); }

  /* 12 catalogs and 10 slow addons before 20 quick ones */
  Tally cat = { 0 }, slow = { 0 }, quick = { 0 }; unsigned ids[64]; int nid = 0;
  for (int i = 0; i < 12; i++) { snprintf(u, sizeof u, "%s/catalog/%d?wait=3", base, i); net_get_timeout(u, 45000, on, &cat); }
  Uint32 t0 = SDL_GetTicks();
  for (int i = 0; i < 10; i++) { snprintf(u, sizeof u, "%s/slow/%d?wait=6", base, i); ids[nid++] = net_get_wide(u, 60000, on, &slow); }
  for (int i = 0; i < 20; i++) { snprintf(u, sizeof u, "%s/quick/%d?wait=0.2", base, i); net_get_wide(u, 60000, on, &quick); }
  check(until(&quick, 20, 30000), "every quick addon answered"); check(quick.ok == 20, "and with its list");
  printf("quick addons: first %u ms, last %u ms\n", (unsigned)(quick.first - t0), (unsigned)(quick.last - t0));
#ifndef OLD
  check(quick.last - t0 < 2500, "none waited for a slow one or a catalog");
  check(slow.n == 0, "the slow ones are still thinking");

  /* no longer wanted: told so and let go well before they would answer */
  t0 = SDL_GetTicks(); for (int i = 0; i < nid; i++) net_cancel(ids[i]);
  check(until(&slow, 10, 4000) && slow.cancelled == 10, "the cancelled ones came back as cancelled");
  printf("cancelled in %u ms\n", (unsigned)(slow.last - t0));
  check(until(&cat, 12, 20000) && cat.ok == 12, "the catalogs are not touched");
  check(held(base) == 0, "no addon is still held");

  /* more than run at once, some cancelled before their turn: each answers once */
  Tally many = { 0 }; nid = 0; for (int i = 0; i < 60; i++) { snprintf(u, sizeof u, "%s/many/%d?wait=0.3", base, i); ids[nid++] = net_get_wide(u, 60000, on, &many); }
  for (int i = 50; i < 60; i++) net_cancel(ids[i]);
  check(until(&many, 60, 10000), "all sixty came back"); check(many.ok == 50 && many.cancelled == 10, "fifty answers, ten cancelled");

  /* the threads leave after a quiet while, and new ones are made */
  SDL_Delay(21500); Tally again = { 0 }; for (int i = 0; i < 8; i++) { snprintf(u, sizeof u, "%s/again/%d?wait=0.2", base, i); net_get_wide(u, 60000, on, &again); }
  check(until(&again, 8, 5000) && again.ok == 8, "asked again after the threads left");
  check(net_pending() == 0, "nothing left waiting");
#endif
  printf("%d checks, %d failed\n", checks, fails); return fails != 0;
}
