/* the place a film is owed: it was to go on at resumeTo, the TV refused the jump (a file without an index it
   can use) and the stream runs from its start. Until ten minutes of it are seen (then it is being watched from there), that
   start is not the person's place: not kept, not told to Trakt, and another source goes on at resumeTo. 0: nothing owed */
#ifndef SB_PLACE_H
#define SB_PLACE_H
static inline double place_owed_at(double resumeTo, double refused, double now) { return resumeTo > 30 && refused > 0 && now < resumeTo - 30 && now < 600 ? resumeTo : 0; }
#endif
