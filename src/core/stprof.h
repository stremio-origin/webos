/* The account's own Stremio profiles: the ones every Stremio app shows. Each is a user of its own under the account
   (its library, its addons, its session), listed in the account's user ("premiumPrefs.userProfiles") with its name,
   picture and whether it has a PIN. This file is what the app says to Stremio about them:
     getUser                                the list, again at each start, at each return to the app, after each change
     premiumPrefs/authenticateProfile       one's session, against its PIN when it has one
     premiumPrefs/createProfile, updateProfile, deleteProfile
   and the move of the profiles this app kept by itself before (core/profiles.h) to Stremio profiles: each one becomes the
   Stremio profile of the same name, else a new one, its library sent there, its addons, preferences, face and Trakt link
   kept. Nothing is lost on the way: what cannot be moved (no room in the plan, no network, a lock whose code was not
   typed yet) works on as it did and is tried again later.
   Main thread only. Logs carry ids only, never a name, a PIN or a session. */
#ifndef SB_STPROF_H
#define SB_STPROF_H
#include "cJSON.h"

enum { ST_OK = 1, ST_NET = 0, ST_PIN = -1, ST_NO = -2 }; /* done; no answer; the PIN is wrong; Stremio refused */
typedef void (*StCb)(int r, void *ud);
typedef void (*StIdCb)(int r, const char *id, void *ud);
typedef void (*StKeyCb)(int r, const char *key, void *ud);
typedef void (*StAddonsCb)(cJSON *list, int joined, void *ud);   /* list: taken by the callback, NULL when not had */

const cJSON *stprof_map(void);          /* the account's profiles by id, main too; NULL when it lists none (or this is itself a profile) */
int  stprof_known(void);                /* they were read since the start: one not among them is gone */
int  stprof_can_add(void);              /* the plan has room for one more */
void stprof_refresh(StCb cb, void *ud); /* the list asked for again (cb may be NULL) */
void stprof_refresh_soon(void);         /* the same, unless it was a moment ago */

void stprof_auth(const char *id, const char *pin, StKeyCb cb, void *ud);
/* a code typed for a profile, whoever keeps its lock: Stremio's PIN is checked by Stremio (and, with no network, against
   the last right one typed here), this app's own lock here and at once */
void stprof_pin(const char *id, const char *pin4, StCb cb, void *ud);
void stprof_create(const char *name, const char *pin4, int cloneAddons, StIdCb cb, void *ud); /* cloneAddons: it starts with the account's */
void stprof_update(const char *id, const char *name, const char *pin4, StCb cb, void *ud);    /* NULL: left as it is; pin4 "": no PIN any more */
void stprof_delete(const char *id, StCb cb, void *ud);   /* for good, in every Stremio app */
/* a profile's addons. join (a person's data, NULL for none): the account's addons this person had on and the profile lacks
   are added to it first (joined 1 once Stremio has taken them) */
void stprof_addons(const char *key, const cJSON *join, StAddonsCb cb, void *ud);

void stprof_unlocked(const char *id, const char *pin4);  /* the right code of one of this app's own was typed: it can be moved with it */
int  stprof_tried(const char *id);       /* its move was tried since the start */
void stprof_session_ended(void);         /* Stremio no longer knows the session of the one in use: another is asked for */
void stprof_on_session(void (*f)(void)); /* told when the one in use has a session again */
void stprof_on_moved(void (*f)(int n));  /* told once the profiles of this app that could be moved were (n of them) */
void stprof_end(const char *key);        /* a profile's session signed out */
void stprof_forget(void);                /* the account goes: what is still to be answered is dropped */
void stprof_tick(void);                  /* once a frame */
#endif
