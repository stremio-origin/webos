/* tests/stprof: the account's Stremio profiles with the real store and profiles core, against a stand-in Stremio that
   keeps users, PINs, sessions and addons as its API does: the list, opening one, PINs (with and without a network), a
   new one with or without main's addons, a rename, a delete; and the move of the profiles this app kept by itself:
   made or matched by name, their library, preferences, addons, face, lock and Trakt link kept, nothing lost when it
   cannot be done, nothing done twice, the other devices told. */
#include <SDL2/SDL.h>
#include "core/store.h"
#include "core/profiles.h"
#include "core/profsync.h"
#include "core/profcarry.h"
#include "core/stprof.h"
#include "core/stremio.h"
#include "core/net.h"
#include "core/json.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static Uint32 clk = 1000; Uint32 SDL_GetTicks(void) { return clk; }
void plat_thread_background(int n) { (void)n; }
const char *T(const char *s) { return s; }
static int fails, checks;
#define CHECK(c, what) do { checks++; if (!(c)) { fails++; printf("FAIL %s (line %d)\n", what, __LINE__); } } while (0)
static char dir[600];

/* ---- the stand-in Stremio ---- */
#define MASTER "aaaaaaaaaaaaaaaaaaaaaaaa"
typedef struct { char id[32], name[64], pin[8], key[64]; cJSON *addons; int gone, paused, noAddons; } Usr;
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
static cJSON *serve(const char *p, const cJSON *q) {
  Usr *me = by_key(js_str(q, "authKey", "")); if (!me) return err(1, "Session does not exist");
  if (!strcmp(p, "getUser")) return res(user_json());
  if (!strcmp(p, "logout")) { me->key[0] = 0; return okay(); }
  if (!strcmp(p, "addonCollectionGet")) { cJSON *r = cJSON_CreateObject(); cJSON_AddItemToObject(r, "addons", cJSON_Duplicate(me->addons, 1)); return res(r); }
  if (!strcmp(p, "addonCollectionSet")) { nset++; if (me->noAddons) return err(9, "Not allowed"); cJSON_Delete(me->addons); me->addons = cJSON_Duplicate(cJSON_GetObjectItemCaseSensitive(q, "addons"), 1); return okay(); }
  if (me != &U[0]) return err(9, "Master only");
  Usr *u = by_id(js_str(q, "profileId", ""));
  if (strstr(p, "authenticateProfile")) { nauth++; if (!u) return err(8, "No such profile"); if (strcmp(u->pin, js_str(q, "pin", "?"))) return err(54, "Incorrect PIN."); if (u != &U[0]) snprintf(u->key, sizeof u->key, "key%d", ++keyN); cJSON *r = cJSON_CreateObject(); cJSON_AddStringToObject(r, "authKey", u == &U[0] ? "spare" : u->key); return res(r); }
  if (strstr(p, "createProfile")) { ncreate++; int n = 0; for (int i = 0; i < nu; i++) n += !U[i].gone; if (n >= plan) return err(60, "Limit reached"); Usr *c = mk(js_str(q, "name", ""), js_str(q, "pin", NULL)); if (js_bool(q, "cloneAddons", 0)) { cJSON_Delete(c->addons); c->addons = cJSON_Duplicate(U[0].addons, 1); } return okay(); }
  if (strstr(p, "updateProfile")) { if (!u) return err(8, "No such profile"); const char *n = js_str(q, "name", NULL), *pn = js_str(q, "pin", NULL); if (n) snprintf(u->name, sizeof u->name, "%s", n); if (pn) snprintf(u->pin, sizeof u->pin, "%s", pn); return okay(); }
  if (strstr(p, "deleteProfile")) { if (!u) return err(8, "No such profile"); u->gone = 1; return okay(); }
  return err(99, "Unknown"); }
/* answers come later, as on a network: kept, given by pump() */
typedef struct { char *body; NetCb cb; void *ud; int st; } Ans; static Ans Q[64]; static int nq, hold;
unsigned net_post_json(const char *url, const char *json, NetCb cb, void *ud) { const char *p = strstr(url, "/api/"); cJSON *q = cJSON_Parse(json), *a = offline ? NULL : serve(p ? p + 5 : "", q); cJSON_Delete(q);
  if (nq < 64) { Q[nq].body = a ? cJSON_PrintUnformatted(a) : NULL; Q[nq].cb = cb; Q[nq].ud = ud; Q[nq++].st = a ? 200 : 0; } cJSON_Delete(a); return 1; }
cJSON *net_json(const unsigned char *b) { return b ? cJSON_Parse((const char *)b) : NULL; }
void net_json_free(cJSON *j) { cJSON_Delete(j); }
static void deliver(void) { Ans a[64]; int n = nq; memcpy(a, Q, sizeof a); nq = 0; for (int i = 0; i < n; i++) { if (a[i].cb) a[i].cb(a[i].st, (const unsigned char *)a[i].body, a[i].body ? strlen(a[i].body) : 0, a[i].ud); free(a[i].body); } }
static void step(void) { clk += 100; if (!hold) deliver(); profiles_tick(); stprof_tick(); if (profiles_switching()) usleep(2000); }
static void run(int n) { for (int i = 0; i < n; i++) step(); }

/* ---- the app around it ---- */
static int signedOut;
const char *sb_auth_key(void) { return store_root_get("authKey", NULL); }
int sb_signed_in(void) { return sb_auth_key() != NULL; }
const char *sb_user_id(void) { return js_str(store_root_node("user"), "_id", ""); }
int sb_session_check(const cJSON *j) { if (js_num(cJSON_GetObjectItemCaseSensitive(j, "error"), "code", 0) != 1) return 0; signedOut++; store_root_remove("authKey"); return 1; }
int sb_hidden_id(const char *id) { return id && profcarry_ours(id); }
void sb_push_newer(const char *key, const cJSON *lib) { snprintf(pushKey, sizeof pushKey, "%s", key); cJSON_Delete(pushed); pushed = cJSON_Duplicate(lib, 1); }
static int why; static char whyId[PROF_ID]; static void on_fail(const char *id, int w) { why = w; snprintf(whyId, sizeof whyId, "%s", id); }
static int movedN; static void on_moved(int n) { movedN += n; }
static int got = 99; static void on_r(int r, void *ud) { (void)ud; got = r; }
static char newId[PROF_ID]; static void on_id(int r, const char *id, void *ud) { (void)ud; got = r; snprintf(newId, sizeof newId, "%s", id ? id : ""); }

static void server(void) { for (int i = 0; i < nu; i++) cJSON_Delete(U[i].addons); nu = 0; plan = 6; offline = hold = nset = ncreate = nauth = 0; nq = 0; mk("Val", NULL); snprintf(U[0].key, sizeof U[0].key, "master");
  cJSON_AddItemToArray(U[0].addons, addon("com.torrents", "https://torrents/a")); cJSON_AddItemToArray(U[0].addons, addon("com.subs", "https://subs/a")); }
static void device(void) { stprof_forget(); store_person_attach(NULL, NULL); store_writes_wait(); char cmd[1300]; snprintf(cmd, sizeof cmd, "rm -rf %s && mkdir -p %s", dir, dir); if (system(cmd)) {} store_init(dir); signedOut = 0; movedN = 0; why = 0; cJSON_Delete(pushed); pushed = NULL; pushKey[0] = 0; }
/* a sign-in from before this version: the user as an old build kept it (no profiles in it) */
static void sign_in(int old) { cJSON *u = user_json(); if (old) { cJSON_DeleteItemFromObjectCaseSensitive(u, "premiumPrefs"); cJSON_DeleteItemFromObjectCaseSensitive(u, "features"); } store_root_set_node("user", u); store_root_set("authKey", "master"); store_root_set_node("addons", cJSON_Duplicate(U[0].addons, 1)); profiles_account_enter(MASTER); }
static void use(const char *id) { profiles_use(id); for (int i = 0; i < 400 && profiles_switching(); i++) step(); }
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

int main(void) {
  snprintf(dir, sizeof dir, "%s/sb-stprof-test-%d", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp", (int)getpid()); setenv("SB_PROFSYNC", "0", 1);
  profiles_on_fail(on_fail); stprof_on_moved(on_moved);
  test_list(); test_pin(); test_make(); test_move(); test_main_name(); test_match(); test_cannot(); test_edges();
  char cmd[1300]; snprintf(cmd, sizeof cmd, "rm -rf %s", dir); if (system(cmd)) {}
  printf(fails ? "%d of %d checks FAILED\n" : "all ok (%d checks)\n", fails ? fails : checks, checks); return fails ? 1 : 0; }
