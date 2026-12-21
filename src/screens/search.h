#ifndef SB_SEARCH_H
#define SB_SEARCH_H
#include "core/app.h"
extern Screen searchScreen;
void search_forget(void);    /* another person: the last search and its results go */
void search_link_tick(void); /* per frame: a playback link sent from the phone's page plays at once */
#endif
