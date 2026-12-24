#ifndef SB_DLNABROWSE_H
#define SB_DLNABROWSE_H
#include "core/app.h"
extern Screen dlnaBrowse;
/* the home network's media servers (DLNA / UPnP: Serviio, Plex, Jellyfin, minidlna...): a full-screen list, folders
   opened with OK, a video played in the app's player; Back goes up a folder, and from the server list closes it */
void dlnabrowse_show(void);
#endif
