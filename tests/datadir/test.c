/* tests/datadir: where the settings are kept (platform/webos/datadir.h) and their copy (core/store.c), over folders of its own.
   test <empty folder> : run as a plain user (a folder closed to it stands for one that belongs to root) */
#include "platform/webos/datadir.h"
#include "core/store.h"
#include <sys/wait.h>
#include <utime.h>
#include <time.h>
#include <SDL2/SDL_stdinc.h>
void plat_thread_background(int n) { (void)n; }
Uint32 SDL_GetTicks(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (Uint32)(t.tv_sec * 1000 + t.tv_nsec / 1000000); }
static char c[4][1024]; static int bad; static const char *T;
static void ok(const char *n, int v) { printf("%s%s\n", v ? "ok    " : "FAIL  ", n); bad += !v; }
static void put(const char *d, const char *f, const char *t, int ago) { char p[1100]; snprintf(p, sizeof p, "%s/%s", d, f); FILE *o = fopen(p, "wb"); fputs(t, o); fclose(o); struct utimbuf u = { time(0) - ago, time(0) - ago }; utime(p, &u); }
static int has(const char *d, const char *f) { char p[1100]; struct stat s; snprintf(p, sizeof p, "%s/%s", d, f); return !stat(p, &s) && s.st_size > 2; }
static void wipe(const char *d) { char b[1100]; snprintf(b, sizeof b, "rm -rf '%s'/* '%s'/.[a-z]*", d, d); if (system(b)) bad++; }
/* one run of the app: picks its folder, reads, writes, and is killed (the TV cut), answering whether it was signed in */
static int run(const char *key, const char *val) {
  fflush(stdout); pid_t p = fork(); if (!p) { int cp, u = datadir_pick(c, 4, 1, 0, &cp); if (u < 0) _exit(9); if (cp >= 0) store_copy_to(c[cp]); store_init(c[u]);
    int in = store_get("authKey", "")[0] != 0; if (key) { store_set(key, val); if (key[0] == 'z') { char f[1200]; snprintf(f, sizeof f, "%s/profile-a-b.json", c[u]); cJSON *j = cJSON_Parse("{\"p\":1}"); store_write_json(f, j); } store_flush(); } _exit(in); }
  int s; waitpid(p, &s, 0); return WIFEXITED(s) ? WEXITSTATUS(s) : 8; }
int main(int n, char **a) {
  if (n < 2 || !getuid()) return 2; T = a[1]; int cp; const char *N[4] = { "root", "storage", "data", "temp" };
  for (int i = 0; i < 4; i++) { snprintf(c[i], 1024, "%s/%s", T, N[i]); mkdir(c[i], 0755); }
  chmod(c[0], 0555);
  ok("a folder closed to the app is passed over, the next one used, another keeps a copy", datadir_pick(c, 4, 1, 0, &cp) == 1 && cp == 2);
  ok("first start: not signed in", run("authKey", "K") == 0); ok("... the sign-in kept, twice", has(c[1], "state.json") && has(c[2], "state.json"));
  ok("after a power cut: signed in", run("zoom", "2") == 1); ok("a profile's file kept twice", has(c[1], "profile-a-b.json") && has(c[2], "profile-a-b.json"));
  put(c[1], "state.json", "", 0); ok("state file emptied by a power cut: signed in from the copy", run("x", "1") == 1);
  put(c[1], "state.json", "{\"authKey\":\"K\",\"li", 0); ok("state file cut short: signed in from the copy", run("x", "2") == 1);
  wipe(c[1]); ok("folder emptied by an update: signed in from the copy", run("x", "3") == 1); ok("... and written back there, profiles too", has(c[1], "state.json") && has(c[1], "profile-a-b.json"));
  chmod(c[1], 0555); chmod(c[2], 0555); ok("an early start that reaches neither: a new state elsewhere", run("y", "1") == 0); chmod(c[1], 0755); chmod(c[2], 0755);
  ok("... the next start finds the sign-in again", run(NULL, NULL) == 1);
  chmod(c[1], 0555); chmod(c[2], 0555); chmod(c[3], 0555); ok("nowhere to write: said so", datadir_pick(c, 4, 1, 0, &cp) == -1); for (int i = 0; i < 4; i++) chmod(c[i], 0755);
  put(c[0], "state.json", "{\"authKey\":\"R\"}", 0); for (int i = 1; i < 4; i++) wipe(c[i]); ok("a rooted TV's folder: used, with no copy", datadir_pick(c, 4, 1, 0, &cp) == 0 && cp == -1);
  ok("a jailed app that reaches the first folder: a copy where an early start looks", datadir_pick(c, 4, 1, 1, &cp) == 0 && cp == 1);
  printf(bad ? "%d FAILED\n" : "all good\n", bad); return bad > 0; }
