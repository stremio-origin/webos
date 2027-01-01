/* what each torrent really gave on this TV, kept between films: a listing's seeds say little (84 listed can
   be 4 connected), a source that stopped here last night probably stops tonight. Plain text in, plain text out, no state:
   "<12 hex of the hash>:<day>:<Mbps>:<s or f>" joined by ";", the newest first. */
#ifndef SB_P2PSEEN_H
#define SB_P2PSEEN_H
#include <stddef.h>
#define P2PSEEN_MAX 60    /* torrents kept */
#define P2PSEEN_DAYS 14   /* a swarm changes: after this it says nothing any more */
/* the list with this torrent put first (its old entry replaced, the out-of-date ones dropped); ih: 12 hex or more */
void p2pseen_put(const char *list, const char *ih, long day, double mbps, int slow, char *out, size_t cap);
/* 1 when the torrent played here lately: its best rate and whether it was too slow for its video */
int  p2pseen_get(const char *list, const char *ih, long day, double *mbps, int *slow);
/* what a torrent never played here will give, guess being what its listing promises: held against what the last four gave
   (the geometric mean, the guess one voice among them), never over the guess. Nothing played lately: the guess */
double p2pseen_expect(const char *list, long day, double guess);
#endif
