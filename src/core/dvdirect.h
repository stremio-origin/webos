/* Does this TV show Dolby Vision from the film's own Matroska file? (screens/player.c; tests/dvdirect)
   An LG G5 on webOS 26 does, and then keeps the sound's bitstream (Atmos) for a soundbar, which no converted stream is sure
   to: nothing is converted there. Found out on the first such film, played as it is: called once a second, with the time,
   whether the picture is running and what the TV says it shows ("" nothing yet).
   0 not known yet, 1 Dolby Vision, -1 something else, -2 the TV doesn't say */
#ifndef SB_DVDIRECT_H
#define SB_DVDIRECT_H
#include <string.h>
#include <strings.h>
static int dv_direct_step(double *since, double now, int running, const char *hdr) {
  if (!running) { *since = 0; return 0; }
  if (*since <= 0) *since = now;
  double t = now - *since;
  if (!strncasecmp(hdr, "dolby", 5)) return t >= 2 ? 1 : 0;
  if (hdr[0]) return t >= 6 ? -1 : 0; /* (the type can come after the first pictures) */
  return t >= 12 ? -2 : 0;
}
#endif
