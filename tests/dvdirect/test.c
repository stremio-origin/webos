/* tests/dvdirect: what the first film in Dolby Vision teaches (core/dvdirect.h), one call a second */
#include "core/dvdirect.h"
#include <stdio.h>
/* h: what the TV says each second ("-" not playing), its last value held */
static int run(const char *const *h, int n, int *at) {
  double s = 0;
  for (int i = 0; i < 40; i++) { const char *v = h[i < n ? i : n - 1]; int r = dv_direct_step(&s, 100 + i, *v != '-', *v == '-' ? "" : v); if (r) { *at = i; return r; } }
  return 0; }
#define RUN(...) run((const char *[]){ __VA_ARGS__ }, (int)(sizeof((const char *[]){ __VA_ARGS__ }) / sizeof(char *)), &at)
static int bad;
static void ok(const char *n, int v) { printf("%s%s\n", v ? "ok    " : "FAIL  ", n); bad += !v; }
int main(void) {
  int at = 0, r;
  r = RUN("-", "-", "DolbyVision"); ok("Dolby Vision: known in 2 s", r == 1 && at == 4);
  r = RUN("none", "HDR10", "HDR10", "DolbyVision"); ok("said late, after HDR10: still Dolby Vision", r == 1);
  r = RUN("HDR10"); ok("HDR10 throughout: no, in 6 s", r == -1 && at == 6);
  r = RUN(""); ok("a TV that doesn't say: unknown", r == -2);
  r = RUN("-"); ok("never playing: nothing decided", r == 0);
  printf(bad ? "%d FAILED\n" : "all good\n", bad); return bad > 0; }
