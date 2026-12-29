/* tests/convfile: the app's own converted-stream server (src/core/hproxy.c) over a local file, for check.py.
   serve <file.mkv> <audio track>: libsbdts.so is taken from beside the binary; prints the addresses, then answers
   "snap <seconds>" lines until its input closes */
#include "core/hproxy.h"
#include "core/net.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <time.h>
#include <libgen.h>
static const char *path;
/* what the server takes from the rest of the app */
struct NetRange { FILE *f; };
NetRange *net_range_new(void) { NetRange *r = calloc(1, sizeof *r); r->f = fopen(path, "rb"); return r; }
void net_range_free(NetRange *r) { if (r) { fclose(r->f); free(r); } }
int net_range_get(NetRange *r, const char *url, long long at, long len, unsigned char **out, long *got, long long *total, int *st, int ms) {
  (void)url; (void)ms; fseeko(r->f, 0, SEEK_END); *total = ftello(r->f); *st = 206; *got = 0; *out = NULL; if (at >= *total) return NR_OK;
  fseeko(r->f, at, SEEK_SET); *out = malloc((size_t)len); *got = (long)fread(*out, 1, (size_t)len, r->f); return NR_OK; }
int net_pipe_sync(const char *u, const char *h, int hd, NetHdrSink a, NetSink b, void *ud, int s) { (void)u; (void)h; (void)hd; (void)a; (void)b; (void)ud; (void)s; return 0; }
void plat_thread_background(int n) { (void)n; }
int plat_mem_free_mb(void) { return 400; }
char *SDL_GetBasePath(void) { char b[1024]; ssize_t k = readlink("/proc/self/exe", b, sizeof b - 1); const char *e = getenv("LIBDIR"); char *o = malloc(1100); if (e) snprintf(o, 1100, "%s/", e); else { b[k > 0 ? k : 0] = 0; snprintf(o, 1100, "%s/", dirname(b)); } return o; }
void SDL_free(void *p) { free(p); }
void SDL_Delay(unsigned ms) { usleep(ms * 1000); }
unsigned SDL_GetTicks(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (unsigned)(t.tv_sec * 1000 + t.tv_nsec / 1000000); }
int main(int argc, char **argv) {
  if (argc < 3) return 2; path = argv[1]; setvbuf(stdout, NULL, _IOLBF, 0);
  hls_conv_start("http://test/film.mkv", atoi(argv[2]), HC_COPYAUDIO);
  char url[256], why[160], file[256]; HlsConvInfo ci; int st; while (!(st = hls_conv_poll(url, sizeof url, why, sizeof why, &ci))) usleep(20000);
  if (st < 0) { printf("failed %s\n", why); return 1; }
  if (!hls_conv_file_url(url, file, sizeof file)) return 1;
  printf("ready %s %s %.3f %d %s\n", url, file, ci.dur, ci.indexed, ci.path);
  char ln[64]; while (fgets(ln, sizeof ln, stdin)) printf("%.6f\n", hls_conv_snap(atof(ln + 5)));
  hls_conv_stop(); return 0;
}
