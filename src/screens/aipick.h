#ifndef SB_AIPICK_H
#define SB_AIPICK_H
#include "core/app.h"

/* Discover > Mood: the moods to pick (1-click chips on the TV, straight away), the AI's titles under them.
   mood: the one to ask at once, or -1 for the chips alone */
typedef struct { int mood; } AiPickParams;

extern Screen aiScreen;

/* the quiet "Previously on..." card (a title page's button): spoiler-free, strictly before S/E */
void aipick_recap_show(const char *title, const char *id, int sn, int ep);
#endif
