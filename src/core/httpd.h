/* The phone pages: a tiny HTTP server on the TV's network address, port 8099, only while a screen has
   asked for it (15 min after the last ask it goes away). It serves only a few pages behind a random token:
   the search page (what is typed reaches the app), the TMDB key page and the Trakt id page. It runs on its own thread; everything here is for the main
   thread. */
#ifndef SB_HTTPD_H
#define SB_HTTPD_H
#include <stddef.h>

#define HTTPD_PORT 8099

/* on (or kept on) for 15 more minutes; the pages take the app's current language. 0 = the port is taken */
int  httpd_start(void);
/* the address to put in a QR: "http://<LAN IP>:8099/t/<token><suffix>" (suffix "", "/tmdb", "/trakt", "/ts", "/note");
   0 (and "") when the TV has no network address. Starts the server. */
int  httpd_url(const char *suffix, char *out, size_t cap);
/* the address as shown under a code, the token hidden ("/t/••••") */
void httpd_url_shown(const char *url, char *out, size_t cap);
/* text typed on the phone: the latest sequence number; when it is past `since`, the text (at most 80
   characters) is copied out */
int  httpd_typed(int since, char *out, size_t cap);
/* the Share logs note typed on the phone (the "/note" page, 140 characters at most): the latest sequence number; when
   it is past `since`, the note is copied out */
int  httpd_note(int since, char *out, size_t cap);
/* the last playback link sent from the page ("Play on TV"): its number; out filled when newer than since */
int  httpd_play_link(int since, char *out, size_t cap);
/* how many times a code has been opened on a phone (the pages, not what they send): a
   screen keeps the count from when it showed its code, a higher one = scanned */
unsigned httpd_hits(void);
/* the key page's "Save": called on the server thread with the key as typed; 1 = TMDB accepted it and it is
   kept. Set by the TMDB module. */
void httpd_set_key_handler(int (*fn)(const char *key));
/* the same for the Trakt page's Save (the Trakt module): 1 = Trakt accepted the client id */
void httpd_set_trakt_handler(int (*fn)(const char *key));
/* the torrent server page's Save (core/p2p.c): 1 = an address it takes ("" clears it) */
void httpd_set_ts_handler(int (*fn)(const char *key));
/* the AI assistant page's Save (core/ai.c): thread-safe queue drained on main thread via ai_poll() */
void httpd_set_ai_cur(const char *provider, const char *model, const char *url, int hasKey);
int  httpd_take_ai_cfg(char *provider, size_t pc, char *key, size_t kc, char *model, size_t mc, char *url, size_t uc);
/* (#12: backup & restore settings via the phone page "/backup") */
void httpd_set_backup_snapshot(const char *json);
int  httpd_take_restore(char **outJson);
/* Cloud settings sync setup via phone QR page "/sync" (Google Drive / GitHub Gist / Cloudflare) */
void httpd_set_sync_cur(const char *url, const char *code);
int  httpd_take_sync_cfg(char *url, size_t uc, char *code, size_t cc);
#endif
