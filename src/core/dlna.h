/* DLNA / UPnP media servers on the home network (Serviio, Plex, Jellyfin, minidlna...): found with SSDP (a multicast
   M-SEARCH on every LAN interface, the answers' LOCATION read on a worker thread), described from their device XML
   (the name, the ContentDirectory's control URL) and browsed with SOAP Browse (DIDL-Lite read into entries). Every
   answer is handed back on the main thread (dlna_tick, called by the browser every frame). */
#ifndef SB_DLNA_H
#define SB_DLNA_H

typedef struct { char name[128], loc[512], ctrl[512], host[96], model[96]; } DlnaServer;
typedef struct {
  char id[256], title[256], url[1024], art[512], cls[64], mime[64];
  int container, children; double dur, size; /* children: a folder's count (-1 unknown); dur seconds, size bytes (0 unknown) */
} DlnaEntry;

void dlna_discover(void);              /* (again) looks for servers for a few seconds; known ones stay */
int  dlna_searching(void);
int  dlna_server_count(void);
const DlnaServer *dlna_server(int i);
unsigned dlna_serial(void);            /* moves whenever the server list does */
/* a server added by hand: its description URL (http://ip:port/...), or "ip:port" tried at the usual places */
void dlna_add_manual(const char *where);
/* a folder's contents (objId "0": the server's top); cb gets a malloc'd list it then owns (free it), ok 0 = failed */
typedef void (*DlnaCb)(int ok, DlnaEntry *list, int n, void *ud);
unsigned dlna_browse(int server, const char *objId, DlnaCb cb, void *ud);
void dlna_cancel(unsigned tok);
void dlna_tick(void);
#endif
