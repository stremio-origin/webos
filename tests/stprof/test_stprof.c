/* tests/stprof: the account's Stremio profiles with the real store and profiles core, against a stand-in Stremio that
   keeps users, PINs, sessions and addons as its API does: the list, opening one, PINs (with and without a network), a
   new one with or without main's addons, a rename, a delete; and the move of the profiles this app kept by itself:
   made or matched by name, their library, preferences, addons, face, lock and Trakt link kept, nothing lost when it
   cannot be done, nothing done twice, the other devices told; then what the account still held of them, emptied once it is
   where it now lives, and only then. */
#include <SDL2/SDL.h>
#include "core/store.h"
#include "core/profiles.h"
#include "core/profsync.h"
#include "core/profcarry.h"
#include "core/sbx.h"
#include "core/stprof.h"
#include "core/stremio.h"
#include "core/net.h"
#include "core/json.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static Uint32 clk = 1000; Uint32 SDL_GetTicks(void) { return clk; }
void plat_thread_background(int n) { (void)n; }
static time_t days; time_t time(time_t *t) { struct timespec n; clock_gettime(CLOCK_REALTIME, &n); time_t v = n.tv_sec + days * 86400; if (t) *t = v; return v; } /* (another day, when a test says so) */
const char *T(const char *s) { return s; }
static int fails, checks;
#define CHECK(c, what) do { checks++; if (!(c)) { fails++; printf("FAIL %s (line %d)\n", what, __LINE__); } } while (0)
static char dir[600];

/* ---- the stand-in Stremio ---- */
#define MASTER "aaaaaaaaaaaaaaaaaaaaaaaa"
typedef struct { char id[32], name[64], pin[8], key[64]; cJSON *addons, *lib; int gone, paused, noAddons, deaf; } Usr; /* lib: its titles by id; deaf: it says yes to a title and keeps none */
static Usr U[12]; static int nu, plan = 6, offline, keyN, nset, ncreate, nauth; static cJSON *pushed; static char pushKey[64];
static Usr *by_id(const char *id) { for (int i = 0; i < nu; i++) if (!U[i].gone && !strcmp(U[i].id, id)) return &U[i]; return NULL; }
static Usr *by_key(const char *k) { for (int i = 0; i < nu; i++) if (!U[i].gone && U[i].key[0] && !strcmp(U[i].key, k)) return &U[i]; return NULL; }
static cJSON *addon(const char *id, const char *url) { cJSON *a = cJSON_CreateObject(); cJSON_AddStringToObject(cJSON_AddObjectToObject(a, "manifest"), "id", id); cJSON_AddStringToObject(a, "transportUrl", url); return a; }
static Usr *mk(const char *name, const char *pin) { Usr *u = &U[nu]; memset(u, 0, sizeof *u); if (!nu) snprintf(u->id, sizeof u->id, MASTER); else snprintf(u->id, sizeof u->id, "bbbbbbbbbbbbbbbbbbbbbb%02d", nu); nu++; snprintf(u->name, sizeof u->name, "%s", name); snprintf(u->pin, sizeof u->pin, "%s", pin ? pin : ""); u->addons = cJSON_CreateArray(); cJSON_AddItemToArray(u->addons, addon("cinemeta", "https://cinemeta/manifest.json")); return u; }
static cJSON *user_json(void) { cJSON *o = cJSON_CreateObject(); cJSON_AddStringToObject(o, "_id", U[0].id); cJSON_AddStringToObject(o, "email", "someone@example.com"); cJSON_AddNullToObject(o, "parent_id"); cJSON_AddNumberToObject(cJSON_AddObjectToObject(o, "features"), "profiles", plan);
  cJSON *m = cJSON_AddObjectToObject(cJSON_AddObjectToObject(o, "premiumPrefs"), "userProfiles"); for (int i = 0; i < nu; i++) if (!U[i].gone) { cJSON *e = cJSON_AddObjectToObject(m, U[i].id); cJSON_AddStringToObject(e, "name", U[i].name); cJSON_AddBoolToObject(e, "hasPin", U[i].pin[0] != 0); if (U[i].paused) cJSON_AddTrueToObject(e, "locked"); } return o; }
static cJSON *err(int code, const char *m) { cJSON *o = cJSON_CreateObject(), *e = cJSON_AddObjectToObject(o, "error"); cJSON_AddNumberToObject(e, "code", code); cJSON_AddStringToObject(e, "message", m); return o; }
static cJSON *res(cJSON *r) { cJSON *o = cJSON_CreateObject(); cJSON_AddItemToObject(o, "result", r); return o; }
static cJSON *okay(void) { cJSON *r = cJSON_CreateObject(); cJSON_AddTrueToObject(r, "success"); return res(r); }
static double ms_of(const cJSON *it) { struct tm t; memset(&t, 0, sizeof t); int ms = 0; if (sscanf(js_str(it, "_mtime", ""), "%d-%d-%dT%d:%d:%d.%d", &t.tm_year, &t.tm_mon, &t.tm_mday, &t.tm_hour, &t.tm_min, &t.tm_sec, &ms) < 6) return 0; t.tm_year -= 1900; t.tm_mon--; return (double)timegm(&t) * 1000 + ms; }
static int nmeta, nget, nput, failGet, failPut; static char onGetId[25]; static void (*onGet)(void); /* onGet: something happens on the account just after it was read (after that entry was, when one is named) */
static char lose[25]; /* an entry the account says yes to and never keeps */
static cJSON *store_serve(Usr *u, const char *p, const cJSON *q) { const cJSON *e; cJSON *a = cJSON_CreateArray(); if (!u->lib) u->lib = cJSON_CreateObject();
  if (!strcmp(p, "Meta")) { nmeta++; cJSON_ArrayForEach(e, u->lib) { cJSON *row = cJSON_CreateArray(); cJSON_AddItemToArray(row, cJSON_CreateString(e->string)); cJSON_AddItemToArray(row, cJSON_CreateNumber(ms_of(e))); cJSON_AddItemToArray(a, row); } return res(a); }
  if (!strcmp(p, "Get")) { nget++; if (failGet && !--failGet) { cJSON_Delete(a); return err(5, "Busy"); } cJSON_ArrayForEach(e, cJSON_GetObjectItemCaseSensitive(q, "ids")) { const cJSON *it = cJSON_GetObjectItemCaseSensitive(u->lib, e->valuestring); if (it) cJSON_AddItemToArray(a, cJSON_Duplicate(it, 1)); } int him = !onGetId[0]; cJSON_ArrayForEach(e, cJSON_GetObjectItemCaseSensitive(q, "ids")) him |= !strcmp(e->valuestring, onGetId); if (onGet && him) { onGetId[0] = 0; void (*f)(void) = onGet; onGet = NULL; f(); } return res(a); }
  nput++; cJSON_Delete(a); if (failPut && !--failPut) return err(5, "Busy"); if (u->deaf) return okay(); cJSON_ArrayForEach(e, cJSON_GetObjectItemCaseSensitive(q, "changes")) { const char *id = js_str(e, "_id", ""); if (!strcmp(id, lose)) continue; cJSON_DeleteItemFromObjectCaseSensitive(u->lib, id); cJSON_AddItemToObject(u->lib, id, cJSON_Duplicate(e, 1)); } return okay(); }
static cJSON *serve(const char *p, const cJSON *q) {
  Usr *me = by_key(js_str(q, "authKey", "")); if (!me) return err(1, "Session does not exist");
  if (!strcmp(p, "getUser")) return res(user_json());
  if (!strcmp(p, "logout")) { me->key[0] = 0; return okay(); }
  if (!strcmp(p, "addonCollectionGet")) { cJSON *r = cJSON_CreateObject(); cJSON_AddItemToObject(r, "addons", cJSON_Duplicate(me->addons, 1)); return res(r); }
  if (!strcmp(p, "addonCollectionSet")) { nset++; if (me->noAddons) return err(9, "Not allowed"); cJSON_Delete(me->addons); me->addons = cJSON_Duplicate(cJSON_GetObjectItemCaseSensitive(q, "addons"), 1); return okay(); }
  if (!strncmp(p, "datastore", 9)) return store_serve(me, p + 9, q);
  if (me != &U[0]) return err(9, "Master only");
  Usr *u = by_id(js_str(q, "profileId", ""));
  if (strstr(p, "authenticateProfile")) { nauth++; if (!u) return err(8, "No such profile"); if (strcmp(u->pin, js_str(q, "pin", "?"))) return err(54, "Incorrect PIN."); if (u != &U[0]) snprintf(u->key, sizeof u->key, "key%d", ++keyN); cJSON *r = cJSON_CreateObject(); cJSON_AddStringToObject(r, "authKey", u == &U[0] ? "spare" : u->key); return res(r); }
  if (strstr(p, "createProfile")) { ncreate++; int n = 0; for (int i = 0; i < nu; i++) n += !U[i].gone; if (n >= plan) return err(60, "Limit reached"); Usr *c = mk(js_str(q, "name", ""), js_str(q, "pin", NULL)); if (js_bool(q, "cloneAddons", 0)) { cJSON_Delete(c->addons); c->addons = cJSON_Duplicate(U[0].addons, 1); } return okay(); }
  if (strstr(p, "updateProfile")) { if (!u) return err(8, "No such profile"); const char *n = js_str(q, "name", NULL), *pn = js_str(q, "pin", NULL); if (n) snprintf(u->name, sizeof u->name, "%s", n); if (pn) snprintf(u->pin, sizeof u->pin, "%s", pn); return okay(); }
  if (strstr(p, "deleteProfile")) { if (!u) return err(8, "No such profile"); u->gone = 1; return okay(); }
  return err(99, "Unknown"); }
/* answers come later, as on a network: kept, given by pump() */
static pthread_mutex_t door = PTHREAD_MUTEX_INITIALIZER; /* (the carrier's worker writes from its own thread) */
typedef struct { char *body; NetCb cb; void *ud; int st; } Ans; static Ans Q[64]; static int nq, hold;
unsigned net_post_json(const char *url, const char *json, NetCb cb, void *ud) { pthread_mutex_lock(&door); const char *p = strstr(url, "/api/"); cJSON *q = cJSON_Parse(json), *a = offline ? NULL : serve(p ? p + 5 : "", q); cJSON_Delete(q);
  if (nq < 64) { Q[nq].body = a ? cJSON_PrintUnformatted(a) : NULL; Q[nq].cb = cb; Q[nq].ud = ud; Q[nq++].st = a ? 200 : 0; } cJSON_Delete(a); pthread_mutex_unlock(&door); return 1; }
cJSON *net_json(const unsigned char *b) { return b ? cJSON_Parse((const char *)b) : NULL; }
void net_json_free(cJSON *j) { cJSON_Delete(j); }
static void deliver(void) { Ans a[64]; pthread_mutex_lock(&door); int n = nq; memcpy(a, Q, sizeof a); nq = 0; pthread_mutex_unlock(&door); for (int i = 0; i < n; i++) { if (a[i].cb) a[i].cb(a[i].st, (const unsigned char *)a[i].body, a[i].body ? strlen(a[i].body) : 0, a[i].ud); free(a[i].body); } }
static void step(void) { clk += 100; if (!hold) deliver(); profiles_tick(); stprof_tick(); if (profiles_switching()) usleep(2000); }
static void run(int n) { for (int i = 0; i < n; i++) step(); }

/* ---- the app around it ---- */
static int signedOut;
const char *sb_auth_key(void) { return store_root_get("authKey", NULL); }
int sb_signed_in(void) { return sb_auth_key() != NULL; }
const char *sb_user_id(void) { return js_str(store_root_node("user"), "_id", ""); }
int sb_session_check(const cJSON *j) { if (js_num(cJSON_GetObjectItemCaseSensitive(j, "error"), "code", 0) != 1) return 0; signedOut++; store_root_remove("authKey"); return 1; }
int sb_hidden_id(const char *id) { return id && profcarry_ours(id); }
static int told; static void on_sent(void) { told++; }
static int noPush; /* (the titles the move sends are lost on the way) */
void sb_push_newer(const char *key, const cJSON *lib) { snprintf(pushKey, sizeof pushKey, "%s", key); cJSON_Delete(pushed); pushed = cJSON_Duplicate(lib, 1);
  Usr *u = by_key(key); const cJSON *e; if (u && !u->deaf && !noPush) { if (!u->lib) u->lib = cJSON_CreateObject(); cJSON_ArrayForEach(e, lib) if (!js_bool(e, "removed", 0) && !cJSON_GetObjectItemCaseSensitive(u->lib, e->string)) cJSON_AddItemToObject(u->lib, e->string, cJSON_Duplicate(e, 1)); } }
static int why; static char whyId[PROF_ID]; static void on_fail(const char *id, int w) { why = w; snprintf(whyId, sizeof whyId, "%s", id); }
static int movedN; static void on_moved(int n) { movedN += n; }
static int got = 99; static void on_r(int r, void *ud) { (void)ud; got = r; }
static char newId[PROF_ID]; static void on_id(int r, const char *id, void *ud) { (void)ud; got = r; snprintf(newId, sizeof newId, "%s", id ? id : ""); }

static void server(void) { for (int i = 0; i < nu; i++) { cJSON_Delete(U[i].addons); cJSON_Delete(U[i].lib); } nu = 0; nmeta = nget = nput = failGet = failPut = 0; onGetId[0] = 0; onGet = NULL; lose[0] = 0; plan = 6; offline = hold = nset = ncreate = nauth = 0; nq = 0; mk("Val", NULL); snprintf(U[0].key, sizeof U[0].key, "master");
  cJSON_AddItemToArray(U[0].addons, addon("com.torrents", "https://torrents/a")); cJSON_AddItemToArray(U[0].addons, addon("com.subs", "https://subs/a")); }
static void device(void) { stprof_forget(); store_person_attach(NULL, NULL); store_writes_wait(); char cmd[1300]; snprintf(cmd, sizeof cmd, "rm -rf %s && mkdir -p %s", dir, dir); if (system(cmd)) {} store_init(dir); signedOut = 0; movedN = 0; why = 0; cJSON_Delete(pushed); pushed = NULL; pushKey[0] = 0; }
/* a sign-in from before this version: the user as an old build kept it (no profiles in it) */
static void sign_in(int old) { cJSON *u = user_json(); if (old) { cJSON_DeleteItemFromObjectCaseSensitive(u, "premiumPrefs"); cJSON_DeleteItemFromObjectCaseSensitive(u, "features"); } store_root_set_node("user", u); store_root_set("authKey", "master"); store_root_set_node("addons", cJSON_Duplicate(U[0].addons, 1)); profiles_account_enter(MASTER); }
static void use(const char *id) { profiles_use(id); for (int i = 0; i < 2000 && profiles_switching(); i++) { if (!hold) deliver(); profiles_tick(); if (profiles_switching()) usleep(1000); } } /* (the clock stands still: however slow the disk, nothing else begins meanwhile) */
static cJSON *title(const char *id, const char *mt) { cJSON *t = cJSON_CreateObject(); cJSON_AddStringToObject(t, "_id", id); cJSON_AddStringToObject(t, "type", "movie"); cJSON_AddStringToObject(t, "_mtime", mt); return t; }
static void watch(const char *id, const char *mt) { cJSON *l = store_node("lib"); if (!l) { store_set_node("lib", cJSON_CreateObject()); l = store_node("lib"); } cJSON_DeleteItemFromObjectCaseSensitive(l, id); cJSON_AddItemToObject(l, id, title(id, mt)); store_set_node("lib", l); }
static int exists(const char *id) { char f[1200]; profiles_file_of(id, f, sizeof f); store_writes_wait(); return access(f, F_OK) == 0; }
static int has_addon(const cJSON *l, const char *id) { const cJSON *a; cJSON_ArrayForEach(a, l) if (!strcmp(js_str(js_obj(a, "manifest"), "id", ""), id)) return 1; return 0; }
static const Profile *named(const char *n) { for (int i = 0; i < profiles_count(); i++) if (!strcmp(profiles_at(i)->name, n)) return profiles_at(i); return NULL; }
static void file_put(const char *name, const char *text) { char p[900]; snprintf(p, sizeof p, "%s/%s", dir, name); FILE *f = fopen(p, "wb"); fputs(text, f); fclose(f); }
static int file_is(const char *name, const char *text) { char p[900], b[200] = ""; snprintf(p, sizeof p, "%s/%s", dir, name); FILE *f = fopen(p, "rb"); if (!f) return 0; b[fread(b, 1, sizeof b - 1, f)] = 0; fclose(f); return !strcmp(b, text); }

/* the list as Stremio gives it; one opened, with its own session, library and addons; back to main */
static void test_list(void) {
  server(); device(); mk("Maximilien", NULL); mk("Kid", "1234"); U[2].paused = 0; mk("Old", NULL); U[3].paused = 1; store_root_set("subsLang", "fre"); sign_in(0); profsync_init(); run(10);
  CHECK(profiles_count() == 4 && profiles_at(1)->st && !strcmp(profiles_at(0)->id, PROF_MAIN) && !strcmp(profiles_at(0)->name, "Val"), "the account's profiles, main first under its Stremio name");
  CHECK(!strcmp(profiles_at(1)->name, "Maximilien"), "a name longer than this app's own, whole"); { char nm[64]; profiles_label("Maximilien", nm, sizeof nm); CHECK(!strcmp(nm, "Maximil\xe2\x80\xa6"), "in the clock: cut, and seen to be"); profiles_label("Kid", nm, sizeof nm); CHECK(!strcmp(nm, "Kid"), "a short one as it is"); } CHECK(profiles_locked(U[2].id) && !profiles_locked(U[1].id), "its PIN shows as a lock"); CHECK(profiles_at(3)->paused && !profiles_use(U[3].id), "over the plan: shown, not opened");
  { cJSON *l = profiles_list_json(); CHECK(cJSON_GetArraySize(l) == 1, "nothing of them written in this app's own list"); cJSON_Delete(l); }
  use(U[1].id); CHECK(!strcmp(profiles_active(), U[1].id) && !strcmp(store_get("pKey", ""), U[1].key), "opened with its own session");
  CHECK(cJSON_GetArraySize(store_node("addons")) == 1 && cJSON_GetArraySize(store_root_node("addons")) == 3, "its own addons, main's untouched"); CHECK(!strcmp(store_get("subsLang", ""), "fre"), "the first time: main's preferences"); CHECK(!strcmp(sb_auth_key(), "master"), "the account's session stays the account's");
  watch("tt1", "2026-12-01T00:00:00.000Z"); CHECK(!store_root_node("lib"), "its titles never in main's library"); CHECK(!profsync_lib_ok(U[1].id), "nor over the phone link or the carrier: Stremio has them");
  use(PROF_MAIN); CHECK(profiles_is_main() && cJSON_GetArraySize(store_node("addons")) == 3, "main again, with main's addons");
  int n = nauth; offline = 1; use(U[1].id); CHECK(!strcmp(profiles_active(), U[1].id) && cJSON_GetObjectItemCaseSensitive(store_node("lib"), "tt1") && nauth == n, "opened before: with no network too, as it was left"); offline = 0;
  /* gone in another app: main takes over */
  U[1].gone = 1; stprof_refresh(NULL, NULL); run(3); CHECK(profiles_is_main() && !store_person_on() && !profiles_get(U[1].id), "deleted in another Stremio app while in use: main"); }

static void test_pin(void) {
  server(); device(); mk("Kid", "1234"); sign_in(0); run(10); const char *id = U[1].id;
  why = 0; use(id); CHECK(why == PF_PIN && !strcmp(whyId, id) && profiles_is_main(), "a PIN and no session: not opened, the PIN asked for");
  got = 99; stprof_pin(id, "0000", on_r, NULL); run(2); CHECK(got == ST_PIN, "a wrong PIN: Stremio's word"); got = 99; stprof_pin(id, "1234", on_r, NULL); run(2); CHECK(got == ST_OK, "the right one");
  int n = nauth; use(id); CHECK(!strcmp(profiles_active(), id) && nauth == n, "then opened with the session it gave"); use(PROF_MAIN);
  offline = 1; got = 99; stprof_pin(id, "0000", on_r, NULL); run(2); CHECK(got == ST_PIN, "no network: a wrong PIN still refused"); got = 99; stprof_pin(id, "1234", on_r, NULL); run(2); CHECK(got == ST_OK, "the last right one still opens it"); use(id); CHECK(!strcmp(profiles_active(), id), "opened with no network"); offline = 0;
  /* a cold start: the one behind a PIN does not come back by itself */
  store_flush(); store_writes_wait(); store_person_attach(NULL, NULL); store_init(dir); profiles_account_enter(MASTER); CHECK(profiles_is_main() && !store_person_on(), "a start: a locked one never comes back without its PIN");
  { char f[1200]; profiles_file_of(id, f, sizeof f); cJSON *j = store_read_json(f, NULL); char *t = cJSON_PrintUnformatted(store_root_node("profiles")); CHECK(!strstr(t, "1234"), "the PIN itself is never kept"); free(t); cJSON_Delete(j); }
  got = 99; stprof_update(PROF_MAIN, NULL, "9999", on_r, NULL); run(3); CHECK(got == ST_OK && !strcmp(U[0].pin, "9999") && profiles_locked(PROF_MAIN), "main's PIN is Stremio's too"); got = 99; stprof_pin(PROF_MAIN, "9999", on_r, NULL); run(2); CHECK(got == ST_OK && !strcmp(sb_auth_key(), "master"), "main's PIN checked, its session kept");
  got = 99; stprof_update(PROF_MAIN, NULL, "", on_r, NULL); run(3); CHECK(!profiles_locked(PROF_MAIN), "and taken off");
  CHECK(!signedOut, "never signed out by any of it"); }

/* made here: with main's addons or without, as asked; renamed, given a face, deleted */
static void test_make(void) {
  server(); device(); sign_in(0); run(10); CHECK(stprof_can_add(), "room for more");
  got = 99; stprof_create("Lea", NULL, 1, on_id, NULL); run(4); CHECK(got == ST_OK && profiles_is_st(newId) && cJSON_GetArraySize(by_id(newId)->addons) == 3, "made with main's addons");
  got = 99; stprof_create("Tom", NULL, 0, on_id, NULL); run(4); char tom[PROF_ID]; snprintf(tom, sizeof tom, "%s", newId); CHECK(got == ST_OK && cJSON_GetArraySize(by_id(tom)->addons) == 1, "made without them"); use(tom); CHECK(cJSON_GetArraySize(store_node("addons")) == 1, "and opened without them");
  got = 99; stprof_create("Lea", NULL, 1, on_id, NULL); run(4); CHECK(got == ST_OK && !strcmp(newId, U[3].id), "a name twice: the new one found, not the other");
  got = 99; stprof_update(tom, "Thomas", NULL, on_r, NULL); run(1); CHECK(got == ST_OK && !strcmp(profiles_get(tom)->name, "Thomas") && !strcmp(by_id(tom)->name, "Thomas"), "renamed on Stremio, shown at once");
  profiles_set_face(tom, 5, 7); stprof_refresh(NULL, NULL); run(2); CHECK(profiles_get(tom)->seed == 5 && profiles_get(tom)->pal == 7, "a face chosen here stays");
  got = 99; stprof_delete(tom, on_r, NULL); run(3); CHECK(got == ST_OK && !by_id(tom) && !profiles_get(tom) && profiles_is_main() && !exists(tom), "deleted on Stremio, its file here too, main in use");
  plan = 3; stprof_refresh(NULL, NULL); run(2); CHECK(!stprof_can_add(), "the plan full: no more"); got = 99; stprof_create("Zed", NULL, 1, on_id, NULL); run(3); CHECK(got == ST_NO && !named("Zed"), "refused: said, nothing made");
  offline = 1; got = 99; stprof_delete(U[1].id, on_r, NULL); run(2); CHECK(got == ST_NET && profiles_get(U[1].id), "no network: nothing deleted"); }

/* this app's own profiles, moved */
static void test_move(void) {
  server(); device(); store_root_set("subsLang", "eng"); sign_in(1); profsync_init(); char a[PROF_ID], b[PROF_ID], c[PROF_ID];
  profiles_add("Sam", 9, 4, a, sizeof a); profiles_add("Lee", 3, 2, b, sizeof b); profiles_add("Eva", 5, 6, c, sizeof c); profiles_set_pin(c, "4321");
  use(a); store_set("subsLang", "ita"); store_set("adOn_com.subs", "false"); watch("tt1", "2026-12-01T00:00:00.000Z"); watch("tt2", "2026-12-02T00:00:00.000Z"); { char nm[200]; profiles_person_file("trakt.auth", nm, sizeof nm); file_put(nm, "sam"); }
  use(b); watch("tt9", "2026-12-03T00:00:00.000Z"); store_flush(); /* (Lee is in use as it happens) */
  run(60);
  const Profile *sam = named("Sam"), *lee = named("Lee"); CHECK(ncreate == 2 && sam && sam->st && lee && lee->st, "the two without a lock: made on Stremio"); if (!sam || !lee) return; char S[PROF_ID], L[PROF_ID]; snprintf(S, sizeof S, "%s", sam->id); snprintf(L, sizeof L, "%s", lee->id);
  CHECK(cJSON_GetArraySize(by_id(S)->addons) == 3 && cJSON_GetArraySize(by_id(L)->addons) == 3, "with the addons they had here"); CHECK(sam->seed == 9 && sam->pal == 4, "Sam's face kept"); CHECK(profiles_count() == 4 && named("Eva") && !named("Eva")->st, "each shown once; the locked one as before until its code is typed"); CHECK(movedN == 2, "said once done");
  CHECK(!strcmp(pushKey, by_id(S)->key) && cJSON_GetArraySize(pushed) == 2, "Sam's library sent to the new profile"); CHECK(!exists(a) && exists(S), "Sam's file is the new one's");
  CHECK(!strcmp(profiles_active(), b) && profiles_moved() && !strcmp(profiles_moved(), L) && cJSON_GetObjectItemCaseSensitive(store_node("lib"), "tt9"), "Lee, in use: untouched under their hands, told it moved");
  watch("tt10", "2026-12-04T00:00:00.000Z"); use(L); CHECK(!strcmp(profiles_active(), L) && cJSON_GetArraySize(store_node("lib")) == 2, "Lee's new self has everything, the last minute too"); store_flush(); CHECK(!exists(b), "Lee's old file gone");
  use(a); CHECK(!strcmp(profiles_active(), S), "asked for by its old id (an older phone): the new one"); CHECK(!strcmp(store_get("subsLang", ""), "ita") && !strcmp(store_get("adOn_com.subs", ""), "false") && cJSON_GetArraySize(store_node("lib")) == 2, "Sam's preferences, addon switched off, library: there");
  { char nm[200]; profiles_person_file("trakt.auth", nm, sizeof nm); CHECK(strstr(nm, S) && file_is(nm, "sam"), "Sam's Trakt link too"); }
  /* the lock: its right code typed */
  got = 99; stprof_pin(c, "4321", on_r, NULL); CHECK(got == ST_OK, "the old lock still opens"); stprof_unlocked(c, "4321"); run(10); const Profile *eva = named("Eva"); CHECK(eva && eva->st && eva->hasPin && !strcmp(by_id(eva->id)->pin, "4321"), "the locked one moved with the same code");
  /* not twice; the other device told */
  int n = ncreate; stprof_forget(); run(60); CHECK(ncreate == n && profiles_count() == 4, "another start: nothing made again");
  cJSON *list = profiles_list_json(); int tos = 0; const cJSON *e; cJSON_ArrayForEach(e, list) tos += js_str(e, "to", NULL) != NULL; CHECK(tos == 3, "where each went travels with the list");
  char keep[600]; snprintf(keep, sizeof keep, "%s", dir); snprintf(dir + strlen(dir), sizeof dir - strlen(dir), "-b"); device(); sign_in(1); snprintf(U[2].name, sizeof U[2].name, "Leeloo"); /* (renamed since: a name would not find it) */
  cJSON *old = cJSON_Duplicate(list, 1); cJSON *r; cJSON_ArrayForEach(r, old) cJSON_DeleteItemFromObjectCaseSensitive(r, "to"); profiles_merge(old); CHECK(profiles_count() == 4, "a second device, from before"); profiles_merge(list); run(60);
  CHECK(ncreate == n && profiles_count() == 4 && named("Leeloo"), "told by the first: nothing made, the same profiles"); { cJSON *o2 = cJSON_Duplicate(old, 1); cJSON *x; cJSON_ArrayForEach(x, o2) if (!strcmp(js_str(x, "id", ""), a)) { cJSON_DeleteItemFromObjectCaseSensitive(x, "r"); cJSON_AddNumberToObject(x, "r", 900); } profiles_merge(o2); cJSON_Delete(o2); CHECK(profiles_count() == 4, "changed on an older version after: moved it stays"); }
  cJSON_Delete(old); cJSON_Delete(list); char cmd[1300]; snprintf(cmd, sizeof cmd, "rm -rf %s", dir); store_person_attach(NULL, NULL); store_writes_wait(); if (system(cmd)) {} snprintf(dir, sizeof dir, "%s", keep); }

/* main, never named on Stremio: the name it has here stays, until it gets one there */
static void test_main_name(void) {
  server(); device(); sign_in(1); snprintf(U[0].name, sizeof U[0].name, "Master Profile"); mk("Kid", NULL); if (!profiles_get(PROF_MAIN)) { char x[PROF_ID]; profiles_add("Tmp", 1, 1, x, sizeof x); } profiles_rename(PROF_MAIN, "Someone"); run(10);
  CHECK(profiles_at(0)->st && !strcmp(profiles_at(0)->name, "Someone") && profiles_at(0)->noName, "Stremio's stand-in name never replaces the one it has here"); CHECK(!strcmp(U[0].name, "Master Profile"), "nothing renamed on the account by itself");
  got = 99; stprof_update(PROF_MAIN, "Someone", NULL, on_r, NULL); run(3); CHECK(got == ST_OK && !strcmp(U[0].name, "Someone") && !profiles_at(0)->noName, "confirmed here: named there too");
  snprintf(U[0].name, sizeof U[0].name, "Papa"); stprof_refresh(NULL, NULL); run(2); CHECK(!strcmp(profiles_at(0)->name, "Papa"), "renamed in another Stremio app: that name"); }

/* one of the same name is on Stremio already: joined to it, the addons it lacks added, its own left */
static void test_match(void) {
  server(); device(); mk("sam", NULL); cJSON_AddItemToArray(U[1].addons, addon("com.own", "https://own/a")); sign_in(1); char a[PROF_ID]; profiles_add("Sam", 9, 4, a, sizeof a); use(a); store_set("adOn_com.subs", "false"); watch("tt1", "2026-12-01T00:00:00.000Z"); use(PROF_MAIN); run(60);
  CHECK(!ncreate && profiles_count() == 2 && !strcmp(profiles_resolve(a), U[1].id), "matched by name, none made"); CHECK(has_addon(U[1].addons, "com.torrents") && has_addon(U[1].addons, "com.own") && !has_addon(U[1].addons, "com.subs"), "the addons Sam had on added to its own, the one switched off not"); CHECK(cJSON_GetArraySize(pushed) == 1, "the library sent");
  /* removed there after: never added again */
  cJSON *l = cJSON_CreateArray(); cJSON_AddItemToArray(l, addon("cinemeta", "https://cinemeta/manifest.json")); cJSON_Delete(U[1].addons); U[1].addons = l; stprof_forget(); run(60); use(U[1].id); CHECK(cJSON_GetArraySize(U[1].addons) == 1 && nset == 1, "removed there since: stays removed");
  /* the matched one has a PIN: joined, all of it goes in when it is opened with it */
  server(); device(); mk("Sam", "1111"); sign_in(1); profiles_add("Sam", 9, 4, a, sizeof a); use(a); watch("tt1", "2026-12-01T00:00:00.000Z"); run(60); CHECK(!strcmp(profiles_active(), a) && profiles_moved() && !has_addon(U[1].addons, "com.torrents"), "behind a PIN: nothing before it is typed");
  use(U[1].id); CHECK(why == PF_PIN && !strcmp(profiles_active(), a) && store_node("lib"), "its PIN asked; until then the old one goes on, whole"); stprof_pin(U[1].id, "1111", on_r, NULL); run(2); use(U[1].id); CHECK(!strcmp(profiles_active(), U[1].id) && cJSON_GetArraySize(store_node("lib")) == 1 && has_addon(U[1].addons, "com.torrents") && has_addon(store_node("addons"), "com.torrents"), "then its library and addons are in");
  /* a locked one and a Stremio one of its name with another PIN: two people perhaps */
  server(); device(); mk("Sam", "1111"); sign_in(1); profiles_add("Sam", 9, 4, a, sizeof a); profiles_set_pin(a, "2222"); run(20); stprof_unlocked(a, "2222"); run(20); CHECK(profiles_count() == 3 && !profiles_get(a)->to[0], "another PIN: never joined");
  server(); device(); mk("Sam", NULL); sign_in(1); profiles_add("Sam", 9, 4, a, sizeof a); profiles_set_pin(a, "2222"); run(20); stprof_unlocked(a, "2222"); run(20); CHECK(!strcmp(profiles_resolve(a), U[1].id) && !strcmp(U[1].pin, "2222"), "none: joined, and what was locked stays locked"); }

/* what cannot be moved works on */
static void test_cannot(void) {
  server(); device(); plan = 1; sign_in(1); char a[PROF_ID]; profiles_add("Sam", 9, 4, a, sizeof a); use(a); watch("tt1", "2026-12-01T00:00:00.000Z"); run(60);
  CHECK(!ncreate && !strcmp(profiles_active(), a) && !profiles_moved() && profiles_count() == 2 && profsync_lib_ok(a), "no room in the plan: as before"); use(PROF_MAIN); use(a); CHECK(cJSON_GetArraySize(store_node("lib")) == 1 && cJSON_GetArraySize(store_node("addons")) == 3, "opened, kept, with the account's addons");
  plan = 6; stprof_forget(); run(60); CHECK(ncreate == 1 && profiles_moved(), "room made: moved at the next start");
  server(); device(); offline = 1; sign_in(1); profiles_add("Sam", 9, 4, a, sizeof a); run(60); CHECK(profiles_count() == 2 && !profiles_get(a)->to[0], "no network: nothing touched"); use(a); CHECK(!strcmp(profiles_active(), a), "and it opens"); offline = 0; clk += 40000; run(60); CHECK(profiles_moved(), "the network back: moved"); offline = 1; why = 0; stprof_forget(); }

/* late answers, sessions that end, the account changing */
static void test_edges(void) {
  server(); device(); mk("Ann", NULL); mk("Bob", NULL); sign_in(0); run(10); hold = 1; profiles_use(U[1].id); for (int i = 0; i < 50; i++) { usleep(1000); step(); } CHECK(profiles_switching() && profiles_is_main(), "Stremio slow: who was there stays"); profiles_use_cancel(); CHECK(!profiles_switching(), "Back: given up"); profiles_use(U[2].id); for (int i = 0; i < 50; i++) { usleep(1000); step(); } hold = 0; run(20); CHECK(!strcmp(profiles_active(), U[2].id) && !strcmp(store_get("pKey", ""), U[2].key), "the first one's late answer never lands on the next");
  /* its session ends elsewhere: another, by itself */
  U[2].key[0] = 0; stprof_session_ended(); CHECK(!*store_get("pKey", "x"), "its session ended"); run(5); CHECK(U[2].key[0] && !strcmp(store_get("pKey", ""), U[2].key) && !signedOut, "another asked for, the account still signed in");
  CHECK(cJSON_GetArraySize(store_node("addons")) == 1, "its addons were its own all along");
  /* signing out: no session left on this device */
  use(U[1].id); store_flush(); char f1[1200], f2[1200]; profiles_file_of(U[1].id, f1, sizeof f1); profiles_file_of(U[2].id, f2, sizeof f2); profiles_account_leave(); deliver(); store_root_remove("authKey"); store_writes_wait();
  { cJSON *x = store_read_json(f1, NULL), *y = store_read_json(f2, NULL); CHECK(x && y && !*js_str(x, "pKey", "?") && !*js_str(y, "pKey", "?") && !U[1].key[0] && !U[2].key[0], "signed out: each one's session ended, none kept here"); cJSON_Delete(x); cJSON_Delete(y); }
  sign_in(0); run(10); use(U[1].id); CHECK(!strcmp(profiles_active(), U[1].id) && !strcmp(store_get("pKey", ""), U[1].key), "signed in again: opened again");
  /* signed out with answers still on their way: none of them lands after */
  server(); device(); mk("Kid", "1234"); sign_in(0); run(10); hold = 1; got = 99; stprof_pin(U[1].id, "1234", on_r, NULL); stprof_refresh(NULL, NULL); profiles_account_leave(); store_root_remove("authKey"); store_root_remove("user"); hold = 0; deliver();
  CHECK(got == ST_NET && !store_root_node("user"), "an answer from before signing out: dropped"); sign_in(0); run(10); offline = 1; CHECK(profiles_kept_pin(U[1].id, "1234") <= 0 && !exists(U[1].id), "and nothing of it kept"); offline = 0;
  /* a TV signed in as one of the profiles itself: no others, none made */
  device(); cJSON *u = user_json(); cJSON_DeleteItemFromObjectCaseSensitive(u, "parent_id"); cJSON_AddStringToObject(u, "parent_id", "someone"); store_root_set_node("user", u); profiles_account_enter(MASTER); CHECK(profiles_count() == 1 && !stprof_can_add(), "signed in as a profile: only itself"); }

/* ---- the account's sealed entries (core/profcarry.c) with a made-up key: what is left of a moved or deleted profile goes,
   and only once it is where it now lives ---- */
static char eid_[25]; static const char *eid(const char *kind, const char *id, const char *t) { char nm[200]; snprintf(nm, sizeof nm, "%s:%s%s%s", kind, id, t ? ":" : "", t ? t : ""); sbx_id(nm, eid_); return eid_; }
static const cJSON *entry(const char *kind, const char *id, const char *t) { return cJSON_GetObjectItemCaseSensitive(U[0].lib, eid(kind, id, t)); }
static int full(const char *kind, const char *id, const char *t) { const cJSON *e = entry(kind, id, t); return e && *js_str(e, "name", ""); }
static int emptied(const char *kind, const char *id, const char *t) { const cJSON *e = entry(kind, id, t); return e && !*js_str(e, "name", ""); }
static void seal(const char *kind, const char *id, const char *t, const cJSON *v, const char *mt) { char nm[200]; snprintf(nm, sizeof nm, "%s:%s%s%s", kind, id, t ? ":" : "", t ? t : ""); cJSON *it = carry_wrap(nm, v, mt); if (!U[0].lib) U[0].lib = cJSON_CreateObject(); const char *i = js_str(it, "_id", ""); cJSON_DeleteItemFromObjectCaseSensitive(U[0].lib, i); cJSON_AddItemToObject(U[0].lib, i, it); }
static void seal_title(const char *id, const char *t, const char *mt) { cJSON *v = title(t, mt); seal("lib", id, t, v, "2026-12-05T10:00:00.000Z"); cJSON_Delete(v); }
static const char *there(int u, const char *t) { return js_str(cJSON_GetObjectItemCaseSensitive(U[u].lib, t), "_mtime", ""); }
/* the app as it runs: the library's sync tells the carrier what is on the account, then every frame */
static void sync_now(void) { const cJSON *e; cJSON_ArrayForEach(e, U[0].lib) if (profcarry_ours(e->string)) profcarry_seen(e->string, ms_of(e)); profcarry_fetch(); }
static void live(int secs) { for (int i = 0; i < secs * 10; i++) { step(); profcarry_tick(); while (!profcarry_idle()) usleep(50); } }
static void sealed_on(void) { static uint8_t sec[32]; for (int i = 0; i < 32; i++) sec[i] = (uint8_t)(7 * i + 3); sbx_test_secret(sec); setenv("SB_PROFSYNC", "1", 1); sbx_account(MASTER); }
static double kept_swept(const char *id) { return js_num(cJSON_GetObjectItemCaseSensitive(store_root_node("profiles"), "swept"), id, 0); }
static void restart(void) { store_flush(); store_writes_wait(); stprof_forget(); store_person_attach(NULL, NULL); store_init(dir); profiles_account_enter(MASTER); }
/* the account as the version before left it: Sam, own to this app, two titles and preferences; and a TV that knows Sam */
static void before(char *a, size_t cap) { device(); { cJSON *u = cJSON_CreateObject(); cJSON_AddStringToObject(u, "_id", "zzzzzzzzzzzzzzzzzzzzzzzz"); store_root_set_node("user", u); store_root_set("authKey", "other"); profiles_account_enter("zzzzzzzz"); profcarry_tick(); profiles_account_leave(); sbx_account(MASTER); } /* (as a start: nothing kept in memory of the account) */
  server(); device(); offline = 1; sign_in(1); profsync_init(); profiles_add("Sam", 9, 4, a, cap); use(a); store_set("subsLang", "ita"); watch("tt1", "2026-12-01T00:00:00.500Z"); watch("tt2", "2026-12-02T00:00:00.000Z"); use(PROF_MAIN);
  seal_title(a, "tt1", "2026-12-01T00:00:00.500Z"); seal_title(a, "tt2", "2026-12-02T00:00:00.000Z"); cJSON *b = profsync_bundle(a); seal("prefs", a, NULL, b, "2026-12-05T10:00:00.000Z"); cJSON_Delete(b); cJSON_AddItemToObject(U[0].lib, "tt500", title("tt500", "2026-12-01T00:00:00.000Z")); offline = 0; stprof_forget(); profcarry_tick(); }

static void test_sweep(void) { char a[PROF_ID], S[PROF_ID]; sealed_on();
  before(a, sizeof a); CHECK(full("lib", a, "tt1") && full("prefs", a, NULL), "the account as an earlier version left it"); sync_now(); live(15);
  CHECK(nu == 2 && full("lib", a, "tt1") && full("lib", a, "tt2"), "moved: nothing emptied at once"); snprintf(S, sizeof S, "%s", U[1].id); live(70);
  CHECK(emptied("lib", a, "tt1") && emptied("lib", a, "tt2"), "its titles, read back from its Stremio library: emptied here"); CHECK(*there(1, "tt1") && *there(1, "tt2"), "and they are there");
  CHECK(emptied("prefs", a, NULL) && full("prefs", S, NULL), "its preferences: the new one's are on the account, the old ones emptied"); CHECK(!strcmp(there(0, "tt500"), "2026-12-01T00:00:00.000Z"), "main's own titles untouched");
  { cJSON *l = cJSON_GetObjectItemCaseSensitive(U[0].lib, (sbx_id("profiles", eid_), eid_)); char nm[40]; cJSON *v = carry_unwrap(l, nm, sizeof nm); const cJSON *e; int to = 0; cJSON_ArrayForEach(e, cJSON_GetObjectItemCaseSensitive(v, "list")) if (!strcmp(js_str(e, "id", ""), a) && !strcmp(js_str(e, "to", ""), S)) to = 1; CHECK(to, "where it went stays in the list, for the other devices"); cJSON_Delete(v); }
  CHECK(kept_swept(a) == 1, "known to be done"); { char f[1200]; CHECK(profiles_settled(a) && !strcmp(profiles_settled(a), S) && !profiles_settled(S) && !profiles_settled(PROF_MAIN), "this device is through with the move"); profiles_file_of(a, f, sizeof f); cJSON *x = cJSON_CreateObject(); store_write_json(f, x); cJSON_Delete(x); store_writes_wait(); CHECK(!profiles_settled(a), "not while something of the old one is still in a file here"); store_remove_file(f); } use(S); CHECK(!strcmp(store_get("subsLang", ""), "ita") && cJSON_GetArraySize(store_node("lib")) == 2, "the profile itself has everything"); use(PROF_MAIN);
  int g = nget, m = nmeta, p = nput; restart(); sync_now(); live(120); CHECK(nmeta == m && nput == p && nget <= g + 1, "the next start: nothing read again or written for it"); { const cJSON *e = entry("lib", a, "tt1"); CHECK((long long)ms_of(e) % 1000 == 1 && (long long)ms_of(entry("prefs", S, NULL)) % 1000 == 0, "an emptied entry known by its time, a full one never taken for one"); }
  /* an older version on another TV goes on with the old one: carried over, then emptied again */
  seal_title(a, "tt3", "2026-12-06T00:00:00.000Z"); { cJSON *b = cJSON_Parse("{\"v\":1,\"k\":{\"subsLang\":[\"spa\",900,\"oldtv\"]}}"); seal("prefs", a, NULL, b, "2026-12-06T10:00:00.000Z"); cJSON_Delete(b); }
  sync_now(); live(90); CHECK(!strcmp(there(1, "tt3"), "2026-12-06T00:00:00.000Z") && emptied("lib", a, "tt3"), "watched since on an older version: put in the Stremio library, then emptied"); CHECK(emptied("prefs", a, NULL) && !exists(a), "its preferences too, no file of the old one made again"); use(S); CHECK(!strcmp(store_get("subsLang", ""), "spa"), "and in use here"); use(PROF_MAIN);

  /* Stremio takes the titles only at the second asking; then not at all */
  before(a, sizeof a); noPush = 1; { cJSON *v = title("tt7", "2025-01-01T00:00:00.000Z"); cJSON_AddTrueToObject(v, "removed"); seal("lib", a, "tt7", v, "2026-12-05T10:00:00.000Z"); cJSON_Delete(v); } sync_now(); live(90); CHECK(*there(1, "tt1") && *there(1, "tt2") && *there(1, "tt7") && emptied("lib", a, "tt1") && emptied("lib", a, "tt7"), "what the move could not send: sent, seen there, then emptied (one taken out of the library too)");
  before(a, sizeof a); sync_now(); live(6); CHECK(nu == 2, "moved"); U[1].deaf = 1; cJSON_Delete(U[1].lib); U[1].lib = NULL; p = 0; live(200); CHECK(full("lib", a, "tt1") && full("lib", a, "tt2"), "said to be taken and not there: kept"); CHECK(kept_swept(a) > 1, "tried again another day"); m = nmeta; live(200); CHECK(nmeta == m, "not all day long");
  U[1].deaf = 0; days++; live(90); CHECK(emptied("lib", a, "tt1") && *there(1, "tt1"), "the next day, still running: there, and emptied"); noPush = 0;
  /* opened while it is done; two at once; the new one's preferences lost on the account */
  before(a, sizeof a); noPush = 1; told = 0; sync_now(); live(6); snprintf(S, sizeof S, "%s", U[1].id); use(S); live(90); noPush = 0; CHECK(!strcmp(profiles_active(), S) && emptied("lib", a, "tt1") && *there(1, "tt1") && emptied("prefs", a, NULL) && told == 1, "in use meanwhile: the same, and the app told that its library has more"); use(PROF_MAIN);
  { char b[PROF_ID]; before(a, sizeof a); offline = 1; profiles_add("Bea", 1, 1, b, sizeof b); use(b); watch("tt8", "2026-12-01T00:00:00.000Z"); use(PROF_MAIN); offline = 0; stprof_forget(); seal_title(b, "tt8", "2026-12-01T00:00:00.000Z"); seal_title(b, "tt1", "2026-12-09T00:00:00.000Z"); sync_now(); live(90);
    int B = !strcmp(U[1].name, "Bea") ? 1 : 2, A = 3 - B; CHECK(nu == 3 && emptied("lib", a, "tt1") && emptied("lib", b, "tt8") && emptied("lib", b, "tt1") && !strcmp(there(A, "tt1"), "2026-12-01T00:00:00.500Z") && !strcmp(there(B, "tt1"), "2026-12-09T00:00:00.000Z") && !*there(A, "tt8"), "two at once: each one's titles in its own library"); }
  before(a, sizeof a); sync_now(); live(12); snprintf(S, sizeof S, "%s", U[1].id); CHECK(full("prefs", S, NULL), "the new one's preferences written"); { cJSON *b = cJSON_Parse("{\"v\":1,\"k\":{\"subsLang\":[\"spa\",900,\"oldtv\"]}}"); seal("prefs", a, NULL, b, "2026-12-06T10:00:00.000Z"); cJSON_Delete(b); } cJSON_DeleteItemFromObjectCaseSensitive(U[0].lib, eid("prefs", S, NULL)); live(90);
  CHECK(emptied("prefs", a, NULL) && full("prefs", S, NULL), "missing there: written again first, the old ones emptied after");
  before(a, sizeof a); sync_now(); live(6); snprintf(lose, sizeof lose, "%s", eid("prefs", U[1].id, NULL)); cJSON_DeleteItemFromObjectCaseSensitive(U[0].lib, lose); live(120); CHECK(full("prefs", a, NULL) && emptied("lib", a, "tt1") && kept_swept(a) > 1, "never kept there: the old ones stay, the titles go all the same");
  { cJSON *o = cJSON_Parse("{\"k\":{\"a\":[\"1\",5,\"x\"],\"never\":[\"1\",0,\"\"]},\"addons\":{\"b\":[\"true\",7,\"x\"]}}"), *same = cJSON_Parse("{\"k\":{\"a\":[\"1\",5,\"x\"]},\"addons\":{\"b\":[\"false\",9,\"y\"]}}"), *less = cJSON_Parse("{\"k\":{\"a\":[\"1\",5,\"x\"]}}"), *older = cJSON_Parse("{\"k\":{\"a\":[\"2\",4,\"z\"]},\"addons\":{\"b\":[\"true\",7,\"x\"]}}");
    CHECK(profsync_covers(same, o) && !profsync_covers(less, o) && !profsync_covers(older, o) && !profsync_covers(NULL, o), "everything set in one, the same or newer in the other: only then"); cJSON_Delete(o); cJSON_Delete(same); cJSON_Delete(less); cJSON_Delete(older); }
  /* newer there, older there */
  before(a, sizeof a); sync_now(); live(6); { cJSON *l = U[1].lib; cJSON_DeleteItemFromObjectCaseSensitive(l, "tt1"); cJSON_AddItemToObject(l, "tt1", title("tt1", "2026-12-20T00:00:00.000Z")); cJSON_DeleteItemFromObjectCaseSensitive(l, "tt2"); cJSON_AddItemToObject(l, "tt2", title("tt2", "2026-11-01T00:00:00.000Z")); } live(80);
  CHECK(!strcmp(there(1, "tt1"), "2026-12-20T00:00:00.000Z") && emptied("lib", a, "tt1"), "watched since in another Stremio app: that one stays"); CHECK(!strcmp(there(1, "tt2"), "2026-12-02T00:00:00.000Z") && emptied("lib", a, "tt2"), "older there: the newer one put there first"); }
static void old_tv_writes(void) { char a[PROF_ID] = ""; cJSON *l = profiles_list_json(), *e; cJSON_ArrayForEach(e, l) if (js_str(e, "to", NULL)) snprintf(a, sizeof a, "%s", js_str(e, "id", "")); cJSON_Delete(l); seal_title(a, "tt1", "2026-12-22T00:00:00.000Z"); }

static void seen_elsewhere(void) { cJSON_DeleteItemFromObjectCaseSensitive(U[1].lib, "tt299"); cJSON_AddItemToObject(U[1].lib, "tt299", title("tt299", "2026-12-30T00:00:00.000Z")); }

/* what must not be emptied */
static void test_sweep_not(void) { char a[PROF_ID], b[PROF_ID]; sealed_on();
  /* behind a PIN not typed here: no session, nothing here to look with */
  before(a, sizeof a); mk("Sam", "1111"); sync_now(); live(120); CHECK(profiles_older_self(U[1].id) && full("lib", a, "tt1") && full("prefs", a, NULL), "moved behind a PIN not typed yet: everything stays");
  got = 99; stprof_pin(U[1].id, "1111", on_r, NULL); run(2); use(U[1].id); live(90); CHECK(!strcmp(profiles_active(), U[1].id) && emptied("lib", a, "tt1") && emptied("prefs", a, NULL) && *there(1, "tt2"), "opened with it: its library on Stremio, then emptied");
  /* no room in the plan, and one still this app's own beside one that moved */
  before(a, sizeof a); plan = 1; sync_now(); live(90); CHECK(nu == 1 && full("lib", a, "tt1") && full("prefs", a, NULL), "not moved: untouched");
  before(a, sizeof a); plan = 2; profiles_add("Bea", 1, 1, b, sizeof b); seal_title(b, "tt8", "2026-12-01T00:00:00.000Z"); { cJSON *x = profsync_bundle(b); seal("prefs", b, NULL, x, "2026-12-05T10:00:00.000Z"); cJSON_Delete(x); } sync_now(); live(90); CHECK(emptied("lib", a, "tt1") && full("lib", b, "tt8") && full("prefs", b, NULL), "beside one that moved: the other's stays");
  /* the network goes, the account says no, in the middle */
  before(a, sizeof a); sync_now(); live(15); offline = 1; live(60); offline = 0; CHECK(full("lib", a, "tt1") && kept_swept(a) == 0, "no network: nothing emptied, nothing said to be done"); clk += 1800000; live(60); CHECK(emptied("lib", a, "tt1"), "later, with it: emptied");
  before(a, sizeof a); sync_now(); live(15); failGet = 1; live(60); CHECK(full("lib", a, "tt1") && kept_swept(a) == 0, "the entries not read: nothing emptied");
  before(a, sizeof a); sync_now(); live(15); U[1].key[0] = 0; live(60); CHECK(full("lib", a, "tt1") && full("lib", a, "tt2"), "its session ended elsewhere: its library cannot be looked at, nothing emptied"); CHECK(kept_swept(a) > 1, "another day");
  /* another TV writes while it is looked at */
  before(a, sizeof a); noPush = 1; sync_now(); live(15); cJSON_Delete(U[1].lib); U[1].lib = NULL; onGet = old_tv_writes; live(90); noPush = 0; CHECK(!strcmp(there(1, "tt1"), "2026-12-22T00:00:00.000Z") || full("lib", a, "tt1"), "changed by another TV meanwhile: never lost");
  /* its Stremio profile deleted in another app: what is here stays; deleted from here: all of it goes */
  before(a, sizeof a); sync_now(); live(6); U[1].gone = 1; stprof_refresh(NULL, NULL); live(90); CHECK(full("lib", a, "tt1") && full("prefs", a, NULL), "its Stremio profile gone, not by us: kept");
  before(a, sizeof a); sync_now(); live(12); char S[PROF_ID]; snprintf(S, sizeof S, "%s", U[1].id); CHECK(full("prefs", S, NULL), "the new one's preferences on the account"); stprof_delete(S, on_r, NULL); live(90); CHECK(emptied("lib", a, "tt1") && emptied("lib", a, "tt2") && emptied("prefs", a, NULL) && emptied("prefs", S, NULL), "deleted from here, for good: nothing of it left on the account");
  /* deleted on an older version, that shows the old one still: what it had goes to Stremio all the same */
  before(a, sizeof a); noPush = 1; sync_now(); live(6); CHECK(nu == 2 && !*there(1, "tt1"), "moved, its titles not sent yet"); { cJSON *l = profiles_list_json(), *e; cJSON_ArrayForEach(e, l) if (!strcmp(js_str(e, "id", ""), a)) { cJSON_AddNumberToObject(e, "del", 1); cJSON_DeleteItemFromObjectCaseSensitive(e, "r"); cJSON_AddNumberToObject(e, "r", 999); cJSON_DeleteItemFromObjectCaseSensitive(e, "to"); } profiles_merge(l); cJSON_Delete(l); } live(90); noPush = 0; CHECK(profiles_is_st(U[1].id) && *there(1, "tt1") && *there(1, "tt2") && emptied("lib", a, "tt1"), "its old self deleted on an older version: its titles in the Stremio profile before they go");
  /* one of this app's own, deleted: its titles too, not only its preferences */
  before(a, sizeof a); plan = 1; sync_now(); live(12); profiles_delete(a); live(90); CHECK(emptied("lib", a, "tt1") && emptied("lib", a, "tt2") && emptied("prefs", a, NULL), "one of this app's own deleted: its titles emptied with its preferences");
  /* signed out in the middle, its answers coming after */
  before(a, sizeof a); sync_now(); live(15); hold = 1; live(20); CHECK(nq > 0, "asking"); int pn = nput; profiles_account_leave(); store_root_remove("authKey"); store_root_remove("user"); hold = 0; deliver(); live(30); sbx_account(MASTER); CHECK(nput == pn && full("lib", a, "tt1"), "signed out meanwhile: nothing written after");
  /* watched in another Stremio app in the middle: never put back to the older one */
  before(a, sizeof a); for (int i = 100; i < 300; i++) { char t[20]; snprintf(t, sizeof t, "tt%d", i); seal_title(a, t, "2026-12-01T00:00:00.000Z"); } sync_now(); live(15); cJSON_DeleteItemFromObjectCaseSensitive(U[1].lib, "tt299"); cJSON_AddItemToObject(U[1].lib, "tt299", title("tt299", "2026-11-01T00:00:00.000Z")); onGet = seen_elsewhere; snprintf(onGetId, sizeof onGetId, "%s", eid("lib", a, "tt299")); live(90); CHECK(!onGet && !strcmp(there(1, "tt299"), "2026-12-30T00:00:00.000Z") && emptied("lib", a, "tt299"), "watched in another Stremio app while it is done: that one stays");
  /* hundreds of titles, and a build without the key */
  before(a, sizeof a); for (int i = 100; i < 420; i++) { char t[20]; snprintf(t, sizeof t, "tt%d", i); seal_title(a, t, "2026-12-01T00:00:00.000Z"); } sync_now(); live(150); { int left = 0, lost = 0; for (int i = 100; i < 420; i++) { char t[20]; snprintf(t, sizeof t, "tt%d", i); left += !emptied("lib", a, t); lost += !*there(1, t); } CHECK(!left && !lost, "hundreds, most never read by this device: all of them there, then emptied"); }
  before(a, sizeof a); setenv("SB_PROFSYNC", "0", 1); sync_now(); live(90); CHECK(full("lib", a, "tt1") && !nput, "a build without the key: nothing read, nothing written"); }

int main(void) {
  snprintf(dir, sizeof dir, "%s/sb-stprof-test-%d", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp", (int)getpid()); setenv("SB_PROFSYNC", "0", 1);
  profiles_on_fail(on_fail); stprof_on_moved(on_moved); profcarry_on_sent(on_sent);
  test_list(); test_pin(); test_make(); test_move(); test_main_name(); test_match(); test_cannot(); test_edges(); test_sweep(); test_sweep_not();
  char cmd[1300]; snprintf(cmd, sizeof cmd, "rm -rf %s", dir); if (system(cmd)) {}
  printf(fails ? "%d of %d checks FAILED\n" : "all ok (%d checks)\n", fails ? fails : checks, checks); return fails ? 1 : 0; }
