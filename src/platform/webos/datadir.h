/* Which folder keeps the app's data on a TV (plat_webos.c; tests/datadir).
   What a jailed app may write differs by webOS and even by start: from webOS 26 on (and on some sets before) /media/developer
   belongs to root and only its temp folder takes files, and an app opened in the first minute after a cold start can run in
   another jail than later. So every place is looked at, and the one that holds the sign-in is used, not just the first
   that takes a file; a second one, where the places are fragile, keeps a copy (core/store.c). */
#ifndef SB_DATADIR_H
#define SB_DATADIR_H
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>

/* the folder takes a new file (a mount can be read-only, a folder another user's) */
static int writable_dir(const char *d) {
  char p[1100]; snprintf(p, sizeof p, "%s", d);
  for (char *s = p + 1; *s; s++) if (*s == '/') { *s = 0; mkdir(p, 0755); *s = '/'; } mkdir(p, 0755);
  struct stat st; if (stat(d, &st) || !S_ISDIR(st.st_mode)) return 0;
  snprintf(p, sizeof p, "%s/.w%d", d, (int)getpid()); int fd = open(p, O_CREAT | O_WRONLY | O_TRUNC, 0600); if (fd < 0) return 0;
  close(fd); unlink(p); return 1;
}
/* what a folder's state.json is worth: 0 none or cut short, 1 whole, 2 whole and signed in; when it was written */
static int state_worth(const char *d, long long *at) {
  char p[1100]; snprintf(p, sizeof p, "%s/state.json", d); *at = 0; struct stat st; if (stat(p, &st) || st.st_size < 2) return 0;
  FILE *f = fopen(p, "rb"); if (!f) return 0; char *b = malloc((size_t)st.st_size + 1); if (!b) { fclose(f); return 0; }
  size_t n = fread(b, 1, (size_t)st.st_size, f); fclose(f); b[n] = 0; while (n && (b[n - 1] == '\n' || b[n - 1] == ' ')) n--;
  int w = n >= 2 && b[0] == '{' && b[n - 1] == '}' && strlen(b) >= n ? strstr(b, "\"authKey\":\"") ? 2 : 1 : 0; free(b);
  *at = (long long)st.st_mtime; return w;
}
/* the folder to use among n, in order of preference; -1 none takes a file. From fragile on, the places an install or an
   early start can empty: with one of those in use, or for a jailed app always (an early start may not reach the first ones),
   *copy is another one that takes files (-1 none) */
static int datadir_pick(char c[][1024], int n, int fragile, int jailed, int *copy) {
  int best = -1, bw = 0; long long bt = 0; int ok[16] = { 0 }; *copy = -1;
  for (int i = 0; i < n && i < 16; i++) { if (!(ok[i] = writable_dir(c[i]))) continue;
    long long t; int w = state_worth(c[i], &t);
    if (best < 0 || w > bw || (w == bw && w && t > bt + 60)) { best = i; bw = w; bt = t; } }
  if (best >= fragile || (best >= 0 && jailed)) for (int i = fragile; i < n && i < 16; i++) if (ok[i] && i != best) { *copy = i; break; }
  return best;
}
#endif
