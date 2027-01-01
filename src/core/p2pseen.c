#include "core/p2pseen.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef struct { char ih[13]; long day; double mbps; int slow; } Seen;
/* the entry at p, and where the next one starts (NULL at the end); 0 when it can't be read */
static int entry(const char *p, Seen *e, const char **next) {
  const char *sc = strchr(p, ';'); *next = sc ? sc + 1 : NULL; char k = 0; memset(e, 0, sizeof *e);
  if (sscanf(p, "%12[0-9a-f]:%ld:%lf:%c", e->ih, &e->day, &e->mbps, &k) != 4 || strlen(e->ih) != 12) return 0;
  e->slow = k == 's'; return 1; }
static int key_of(const char *ih, char k[13]) { int n = 0; k[0] = 0;
  for (; ih && n < 12 && ih[n]; n++) { char c = ih[n]; if (c >= 'A' && c <= 'F') c += 32; if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) { k[0] = 0; return 0; } k[n] = c; }
  if (n < 12) { k[0] = 0; return 0; } k[12] = 0; return 1; }
static int fresh(const Seen *e, long day) { long d = day - e->day; return d <= P2PSEEN_DAYS && d >= -1; } /* (-1: a clock set back over midnight) */
int p2pseen_get(const char *list, const char *ih, long day, double *mbps, int *slow) {
  char k[13]; if (!list || !key_of(ih, k)) return 0;
  for (const char *p = list; p && *p; ) { Seen e; const char *nx; int ok = entry(p, &e, &nx); p = nx;
    if (ok && !strcmp(e.ih, k)) { if (!fresh(&e, day)) return 0; if (mbps) *mbps = e.mbps; if (slow) *slow = e.slow; return 1; } }
  return 0; }
double p2pseen_expect(const char *list, long day, double guess) {
  if (guess <= 0) return guess; double l = log(guess); int n = 1;
  for (const char *p = list; p && *p && n < 5; ) { Seen e; const char *nx; int ok = entry(p, &e, &nx); p = nx;
    if (ok && fresh(&e, day) && e.mbps >= 1) { l += log(e.mbps); n++; } } /* (under 1 Mbps: a dead torrent, it says nothing of the others) */
  return fmin(guess, exp(l / n)); }
void p2pseen_put(const char *list, const char *ih, long day, double mbps, int slow, char *out, size_t cap) {
  char k[13]; size_t o = 0; int n = 0; if (!cap) return; out[0] = 0;
  if (key_of(ih, k)) { int l = snprintf(out, cap, "%s:%ld:%.1f:%c", k, day, mbps, slow ? 's' : 'f'); if (l < 0 || (size_t)l >= cap) { out[0] = 0; return; } o = (size_t)l; n = 1; }
  for (const char *p = list; p && *p && n < P2PSEEN_MAX; ) { Seen e; const char *nx; int ok = entry(p, &e, &nx); p = nx;
    if (!ok || !strcmp(e.ih, k) || !fresh(&e, day)) continue;
    char b[64]; int l = snprintf(b, sizeof b, "%s%s:%ld:%.1f:%c", o ? ";" : "", e.ih, e.day, e.mbps, e.slow ? 's' : 'f');
    if (l < 0 || (size_t)l >= sizeof b || o + (size_t)l >= cap) break;
    memcpy(out + o, b, (size_t)l + 1); o += (size_t)l; n++; } }
