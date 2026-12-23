/* The account's Stremio profiles (see stprof.h). */
#include "core/stprof.h"
#include "core/profiles.h"
#include "core/profcarry.h"
#include "core/stremio.h"
#include "core/store.h"
#include "core/net.h"
#include "core/json.h"
#include <SDL2/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>

static unsigned gen = 1;      /* the account's turn: an answer from before it left is dropped */
static int fresh;             /* the list was read since this account came in */
static Uint32 freshAt, nextTry, since;
static const cJSON *user(void) { const cJSON *u = store_root_node("user"); return cJSON_IsObject(u) ? u : NULL; }
static int is_master(void) { return user() && !js_str(user(), "parent_id", NULL); }
const cJSON *stprof_map(void) { return is_master() ? js_obj(js_obj(user(), "premiumPrefs"), "userProfiles") : NULL; }
int stprof_known(void) { return fresh && stprof_map() != NULL; }
static int premium(void) { const char *e = js_str(user(), "premium_expire", NULL); if (!e) return 0; char now[40]; time_t t = time(NULL); struct tm tm; gmtime_r(&t, &tm); strftime(now, sizeof now, "%Y-%m-%dT%H:%M:%S", &tm); return strcmp(e, now) > 0; }
static int limit(void) { const cJSON *f = js_obj(user(), "features"), *n = cJSON_GetObjectItemCaseSensitive(f, "profiles"); return cJSON_IsNumber(n) ? (int)n->valuedouble : premium() ? 6 : 1; } /* (as Stremio's own apps reckon it) */
int stprof_can_add(void) { if (!is_master()) return 0; int n = cJSON_GetArraySize(stprof_map()); if (n < 1) n = 1; return n < limit() && n < PROF_MAX; }
static const char *uid(const char *id) { return strcmp(id, PROF_MAIN) ? id : sb_user_id(); }

/* ---- asking ---- */
typedef struct { unsigned g; StCb cb; StIdCb icb; StKeyCb kcb; StAddonsCb acb; void *ud; char id[PROF_ID], pin[8], name[64], key[256]; cJSON *a, *b; unsigned seq; } Ask;
static Ask *ask(void *ud) { Ask *x = calloc(1, sizeof *x); if (!x) abort(); x->g = gen; x->ud = ud; return x; }
static void done(Ask *x) { cJSON_Delete(x->a); cJSON_Delete(x->b); free(x); }
static cJSON *with_key(const char *key) { cJSON *o = cJSON_CreateObject(); cJSON_AddStringToObject(o, "authKey", key); return o; }
static void add_opt(cJSON *o, const char *k, const char *v) { if (v) cJSON_AddStringToObject(o, k, v); else cJSON_AddNullToObject(o, k); }
static void post(const char *path, cJSON *o, NetCb cb, void *ud) { char url[120]; snprintf(url, sizeof url, "%s/api/%s", STREMIO_API, path); char *t = cJSON_PrintUnformatted(o); cJSON_Delete(o); net_post_json(url, t, cb, ud); free(t); }
/* what an answer says; *res its result. own: asked with the account's session (ended: the app signs out as anywhere else) */
static int verdict(int st, const cJSON *j, const cJSON **res, int own) {
  if (res) *res = NULL; if (!j) return st >= 400 && st < 500 ? ST_NO : ST_NET;
  const cJSON *e = cJSON_GetObjectItemCaseSensitive(j, "error"); if (e && !cJSON_IsNull(e)) { if (own && sb_session_check(j)) return ST_NO; return js_num(e, "code", 0) == 54 || strstr(js_str(e, "message", ""), "PIN") ? ST_PIN : ST_NO; }
  const cJSON *r = cJSON_GetObjectItemCaseSensitive(j, "result"); if (!r || cJSON_IsNull(r)) return ST_NO; if (res) *res = r; return ST_OK; }

/* ---- the list ---- */
static struct { StCb cb; void *ud; } waiting[8]; static int nwaiting, asking; static unsigned listSeq; /* (the last one asked: only it settles those waiting, an earlier one may be from before what they wait for) */
static void tell(int r) { int n = nwaiting; nwaiting = 0; for (int i = 0; i < n; i++) if (waiting[i].cb) waiting[i].cb(r, waiting[i].ud); }
static void on_user(int st, const unsigned char *b, size_t n, void *ud) { (void)n; Ask *x = ud; cJSON *j = st == 200 ? net_json(b) : NULL; const cJSON *r;
  if (x->g != gen || x->seq != listSeq) { net_json_free(j); done(x); return; } asking = 0;
  int v = verdict(st, j, &r, 1); if (v == ST_OK && (!cJSON_IsObject(r) || strcmp(js_str(r, "_id", ""), sb_user_id()))) v = ST_NO; /* (never another account's) */
  if (v == ST_OK) { store_root_set_node("user", cJSON_Duplicate(r, 1)); fresh = 1; freshAt = SDL_GetTicks(); profiles_user_changed(); }
  else nextTry = SDL_GetTicks() + 30000;
  net_json_free(j); done(x); tell(v); }
void stprof_refresh(StCb cb, void *ud) {
  if (!sb_auth_key()) { if (cb) cb(ST_NO, ud); return; }
  if (cb) { if (nwaiting == 8) { cb(ST_NET, ud); return; } waiting[nwaiting].cb = cb; waiting[nwaiting++].ud = ud; }
  if (asking) return; asking = 1; Ask *x = ask(NULL); x->seq = ++listSeq; post("getUser", with_key(sb_auth_key()), on_user, x); }
void stprof_refresh_soon(void) { if (fresh && SDL_GetTicks() - freshAt > 20000) stprof_refresh(NULL, NULL); }
/* a change Stremio took shows at once, before the list is read again */
static void patch(const char *id, const char *name, const char *pin4, int gone) { cJSON *m = (cJSON *)(uintptr_t)stprof_map(), *e = m ? cJSON_GetObjectItemCaseSensitive(m, uid(id)) : NULL; if (!e) return;
  if (gone) cJSON_DeleteItemFromObjectCaseSensitive(m, uid(id));
  else { if (name) { cJSON_DeleteItemFromObjectCaseSensitive(e, "name"); cJSON_AddStringToObject(e, "name", name); } if (pin4) { cJSON_DeleteItemFromObjectCaseSensitive(e, "hasPin"); cJSON_AddBoolToObject(e, "hasPin", *pin4 != 0); } }
  store_root_set_node("user", store_root_node("user")); profiles_user_changed(); }

/* ---- one profile ---- */
static void on_auth(int st, const unsigned char *b, size_t n, void *ud) { (void)n; Ask *x = ud; cJSON *j = st == 200 ? net_json(b) : NULL; const cJSON *r = NULL;
  int v = x->g != gen ? ST_NET : verdict(st, j, &r, 1); const char *k = js_str(r, "authKey", NULL); if (v == ST_OK && (!k || !*k)) v = ST_NO;
  x->kcb(v, v == ST_OK ? k : NULL, x->ud); net_json_free(j); done(x); }
void stprof_auth(const char *id, const char *pin, StKeyCb cb, void *ud) {
  if (!sb_auth_key()) { cb(ST_NO, NULL, ud); return; } cJSON *o = with_key(sb_auth_key()); cJSON_AddStringToObject(o, "profileId", uid(id)); cJSON_AddStringToObject(o, "pin", pin ? pin : "");
  Ask *x = ask(ud); x->kcb = cb; post("premiumPrefs/authenticateProfile", o, on_auth, x); }
static void on_pin(int r, const char *key, void *ud) { Ask *x = ud;
  if (x->g != gen) r = ST_NET;
  else if (r == ST_OK) { profiles_keep_pin(x->id, x->pin); profiles_give_key(x->id, key); }
  else if (r == ST_NET) { int k = profiles_kept_pin(x->id, x->pin); r = k > 0 ? ST_OK : k == 0 ? ST_PIN : ST_NET; }
  x->cb(r, x->ud); done(x); }
void stprof_pin(const char *id, const char *pin4, StCb cb, void *ud) { const Profile *p = profiles_get(id);
  if (!p || !p->hasPin) { cb(profiles_check_pin(id, pin4) ? ST_OK : ST_PIN, ud); return; }
  Ask *x = ask(ud); x->cb = cb; snprintf(x->id, sizeof x->id, "%s", id); snprintf(x->pin, sizeof x->pin, "%.7s", pin4); stprof_auth(id, pin4, on_pin, x); }

static void on_made_list(int r, void *ud) { Ask *x = ud; const cJSON *e; const char *id = NULL;
  if (x->g != gen) r = ST_NET; else if (r == ST_OK) { cJSON_ArrayForEach(e, stprof_map()) if (e->string && !cJSON_GetObjectItemCaseSensitive(x->a, e->string) && !strcmp(js_str(e, "name", ""), x->name) && profiles_is_st(e->string)) { id = e->string; break; } if (!id) r = ST_NO; }
  char keep[PROF_ID]; snprintf(keep, sizeof keep, "%s", id ? id : ""); if (r == ST_OK && x->pin[0]) profiles_keep_pin(keep, x->pin);
  x->icb(r, r == ST_OK ? keep : NULL, x->ud); done(x); }
static void on_made(int st, const unsigned char *b, size_t n, void *ud) { (void)n; Ask *x = ud; cJSON *j = st == 200 ? net_json(b) : NULL; int v = x->g != gen ? ST_NET : verdict(st, j, NULL, 1); net_json_free(j);
  if (v != ST_OK) { x->icb(v, NULL, x->ud); done(x); return; }
  asking = 0; /* (one already on its way was asked for before it was made) */ stprof_refresh(on_made_list, x); }
void stprof_create(const char *name, const char *pin4, int clone, StIdCb cb, void *ud) {
  if (!sb_auth_key()) { cb(ST_NO, NULL, ud); return; } cJSON *o = with_key(sb_auth_key()); cJSON_AddStringToObject(o, "name", name); cJSON_AddBoolToObject(o, "cloneAddons", clone); add_opt(o, "pin", pin4);
  cJSON_AddBoolToObject(o, "canManageAddons", 1); add_opt(o, "avatar", NULL); add_opt(o, "gravatarHash", NULL);
  Ask *x = ask(ud); x->icb = cb; snprintf(x->name, sizeof x->name, "%s", name); snprintf(x->pin, sizeof x->pin, "%.7s", pin4 ? pin4 : "");
  x->a = cJSON_CreateObject(); const cJSON *e; cJSON_ArrayForEach(e, stprof_map()) if (e->string) cJSON_AddTrueToObject(x->a, e->string); /* (those there before: the new one is not among them) */
  post("premiumPrefs/createProfile", o, on_made, x); }
static void on_changed(int st, const unsigned char *b, size_t n, void *ud) { (void)n; Ask *x = ud; cJSON *j = st == 200 ? net_json(b) : NULL; int v = x->g != gen ? ST_NET : verdict(st, j, NULL, 1); net_json_free(j);
  if (v == ST_OK) { int pin = cJSON_IsTrue(x->b), gone = cJSON_IsNull(x->b); if (gone) { profiles_gone(x->id); profcarry_gone(x->id); } patch(x->id, x->name[0] ? x->name : NULL, pin ? x->pin : NULL, gone); if (pin) profiles_keep_pin(x->id, x->pin[0] ? x->pin : NULL); stprof_refresh(NULL, NULL); }
  if (x->cb) x->cb(v, x->ud); done(x); }
void stprof_update(const char *id, const char *name, const char *pin4, StCb cb, void *ud) {
  if (!sb_auth_key()) { cb(ST_NO, ud); return; } cJSON *o = with_key(sb_auth_key()); cJSON_AddStringToObject(o, "profileId", uid(id)); add_opt(o, "name", name); add_opt(o, "pin", pin4); add_opt(o, "canManageAddons", NULL); add_opt(o, "avatar", NULL); add_opt(o, "gravatarHash", NULL);
  Ask *x = ask(ud); x->cb = cb; snprintf(x->id, sizeof x->id, "%s", id); snprintf(x->name, sizeof x->name, "%s", name ? name : ""); if (pin4) { snprintf(x->pin, sizeof x->pin, "%.7s", pin4); x->b = cJSON_CreateTrue(); } else x->b = cJSON_CreateFalse();
  post("premiumPrefs/updateProfile", o, on_changed, x); }
void stprof_delete(const char *id, StCb cb, void *ud) {
  if (!sb_auth_key() || !strcmp(id, PROF_MAIN) || !profiles_is_st(id)) { cb(ST_NO, ud); return; } cJSON *o = with_key(sb_auth_key()); cJSON_AddStringToObject(o, "profileId", id);
  Ask *x = ask(ud); x->cb = cb; snprintf(x->id, sizeof x->id, "%s", id); x->b = cJSON_CreateNull(); post("premiumPrefs/deleteProfile", o, on_changed, x); }
void stprof_end(const char *key) { if (key && *key) post("logout", with_key(key), NULL, NULL); }

/* ---- a profile's addons ---- */
static const char *akey(const cJSON *a) { const char *id = js_str(js_obj(a, "manifest"), "id", NULL); return id && *id ? id : js_str(a, "transportUrl", ""); } /* (as sb_addon_key: what its switch, adOn_, is named by) */
static int has(const cJSON *l, const cJSON *a) { const cJSON *e; cJSON_ArrayForEach(e, l) if (!strcmp(akey(e), akey(a)) || !strcmp(js_str(e, "transportUrl", ""), js_str(a, "transportUrl", ""))) return 1; return 0; } /* (the same one set up otherwise is there: the profile's own stays) */
static void on_added(int st, const unsigned char *b, size_t n, void *ud) { (void)n; Ask *x = ud; cJSON *j = st == 200 ? net_json(b) : NULL; int v = x->g != gen ? ST_NET : verdict(st, j, NULL, 0); net_json_free(j);
  fprintf(stderr, "[stprof] addons kept through the move: %s\n", v == ST_OK ? "taken" : v == ST_NET ? "no answer, again later" : "refused");
  cJSON *l = v == ST_OK ? x->a : x->b; if (v == ST_OK) x->a = NULL; else x->b = NULL; x->acb(l, v != ST_NET, x->ud); done(x); } /* (refused, as for a profile that may not change its addons: not asked again) */
static void on_addons(int st, const unsigned char *b, size_t n, void *ud) { (void)n; Ask *x = ud; cJSON *j = st == 200 ? net_json(b) : NULL; const cJSON *r = NULL; int v = x->g != gen ? ST_NET : verdict(st, j, &r, 0);
  const cJSON *got = v == ST_OK ? js_arr(r, "addons") : NULL, *e; if (!got) { net_json_free(j); x->acb(NULL, 0, x->ud); done(x); return; } /* (never written over what could not be read) */
  cJSON *l = cJSON_Duplicate(got, 1); net_json_free(j); int add = 0; cJSON *want = x->a; x->a = NULL;
  if (want) { x->b = cJSON_Duplicate(l, 1); cJSON_ArrayForEach(e, want) if (!has(l, e)) { cJSON_AddItemToArray(l, cJSON_Duplicate(e, 1)); add++; } }
  int asked = want != NULL; cJSON_Delete(want); if (!add) { x->acb(l, asked, x->ud); done(x); return; }
  x->a = l; cJSON *o = with_key(x->key); cJSON_AddItemToObject(o, "addons", cJSON_Duplicate(l, 1)); fprintf(stderr, "[stprof] %d addons to add to the profile's own\n", add); post("addonCollectionSet", o, on_added, x); }
void stprof_addons(const char *key, const cJSON *join, StAddonsCb cb, void *ud) {
  Ask *x = ask(ud); x->acb = cb; snprintf(x->key, sizeof x->key, "%s", key);
  if (join) { x->a = cJSON_CreateArray(); const cJSON *e; char k[320]; cJSON_ArrayForEach(e, store_root_node("addons")) { snprintf(k, sizeof k, "adOn_%.299s", akey(e)); if (strcmp(js_str(join, k, "true"), "false")) cJSON_AddItemToArray(x->a, cJSON_Duplicate(e, 1)); } }
  cJSON *o = with_key(key); cJSON_AddBoolToObject(o, "update", 1); post("addonCollectionGet", o, on_addons, x); }

/* ---- the move of this app's own profiles ---- */
static struct { int on; char from[PROF_ID], pin[8], to[PROF_ID]; int adds; char wantId[PROF_ID], wantPin[8]; char tried[24][PROF_ID]; int ntried, moved; } MG;
static void (*movedHook)(int); void stprof_on_moved(void (*f)(int)) { movedHook = f; }
int stprof_tried(const char *id) { for (int i = 0; i < MG.ntried; i++) if (!strcmp(MG.tried[i], id)) return 1; return 0; }
void stprof_unlocked(const char *id, const char *pin4) { const Profile *p = profiles_get(id); if (!p || p->st || p->to[0] || !p->pin[0] || !strcmp(id, PROF_MAIN) || stprof_tried(id)) return; snprintf(MG.wantId, sizeof MG.wantId, "%s", id); snprintf(MG.wantPin, sizeof MG.wantPin, "%.7s", pin4); }
static void mg_end(void) { MG.on = 0; memset(MG.pin, 0, sizeof MG.pin); }
static void mg_joined(cJSON *list, int joined, void *ud) { cJSON_Delete(list); if ((unsigned)(uintptr_t)ud != gen) return; if (joined) profiles_adds_done(MG.to); mg_end(); }
static void mg_key(int r, const char *key, void *ud) { if ((unsigned)(uintptr_t)ud != gen) return;
  if (r != ST_OK && MG.pin[0] && MG.adds) { fprintf(stderr, "[stprof] %s stays: the Stremio profile of its name has another PIN\n", MG.from); mg_end(); return; } /* (two people's perhaps: never joined) */
  if (!profiles_link(MG.from, MG.to, MG.adds)) { mg_end(); return; } MG.moved++;
  if (r != ST_OK) { mg_end(); return; } /* (linked: its data go in when it is opened) */
  char k[256]; snprintf(k, sizeof k, "%s", key); if (MG.pin[0]) profiles_keep_pin(MG.to, MG.pin); profiles_give_key(MG.to, k);
  cJSON *t = profiles_absorb_now(MG.to); if (!t) { mg_end(); return; } /* (in use: the switch to its new self does it) */
  if (cJSON_IsObject(cJSON_GetObjectItemCaseSensitive(t, "lib"))) sb_push_newer(k, cJSON_GetObjectItemCaseSensitive(t, "lib")); /* (its library in the other Stremio apps now, not only once it is opened here) */
  if (MG.adds) stprof_addons(k, t, mg_joined, ud); else mg_end(); cJSON_Delete(t); }
static void mg_auth(void) { stprof_auth(MG.to, MG.pin, mg_key, (void *)(uintptr_t)gen); }
static void mg_pinned(int r, void *ud) { if ((unsigned)(uintptr_t)ud != gen) return; if (r == ST_OK) mg_auth(); else mg_end(); }
static void mg_made(int r, const char *id, void *ud) { if ((unsigned)(uintptr_t)ud != gen) return; if (r != ST_OK) { fprintf(stderr, "[stprof] %s not moved: no Stremio profile made (%d)\n", MG.from, r); mg_end(); return; } snprintf(MG.to, sizeof MG.to, "%s", id); mg_auth(); }
static void mg_start(const Profile *p, const char *pin4) {
  void *g = (void *)(uintptr_t)gen; MG.on = 1; MG.adds = 0; MG.to[0] = 0; snprintf(MG.from, sizeof MG.from, "%s", p->id); snprintf(MG.pin, sizeof MG.pin, "%.7s", pin4); if (MG.ntried < 24) snprintf(MG.tried[MG.ntried++], sizeof MG.tried[0], "%s", p->id);
  const Profile *m = NULL; for (int i = 0; i < profiles_count() && !m; i++) { const Profile *q = profiles_at(i); if (q->st && strcmp(q->id, PROF_MAIN) && !strcasecmp(q->name, p->name) && !profiles_older_self(q->id)) m = q; }
  if (m) { MG.adds = 1; snprintf(MG.to, sizeof MG.to, "%s", m->id);
    if (!MG.pin[0] && m->hasPin) { if (profiles_link(MG.from, MG.to, 1)) MG.moved++; mg_end(); return; } /* (its PIN is asked when it is opened: all of it goes in then) */
    if (MG.pin[0] && !m->hasPin) stprof_update(MG.to, NULL, MG.pin, mg_pinned, g); else mg_auth(); /* (what was behind a lock stays behind one) */
    return; }
  if (!stprof_can_add()) { fprintf(stderr, "[stprof] %s stays as it is: no room for another Stremio profile\n", MG.from); mg_end(); return; }
  char nm[64]; snprintf(nm, sizeof nm, "%s", p->name); stprof_create(nm, MG.pin[0] ? MG.pin : NULL, 1, mg_made, g); } /* (its addons were the account's: it starts with them, each still on or off as it was here) */

/* ---- the session of the one in use ---- */
static Uint32 renewAt; static int renewing; static char renewId[PROF_ID]; static void (*sessionHook)(void);
void stprof_on_session(void (*f)(void)) { sessionHook = f; }
static int st_in_use(void) { return store_person_on() && store_get("pKey", NULL) != NULL; }
void stprof_session_ended(void) { if (!st_in_use() || !*store_get("pKey", "")) return; fprintf(stderr, "[stprof] the session of the profile in use has ended\n"); store_set("pKey", ""); renewAt = 0; }
static void on_renew(int r, const char *key, void *ud) { if ((unsigned)(uintptr_t)ud != gen) return; renewing = 0; if (r != ST_OK) { renewAt = SDL_GetTicks() + 60000; return; }
  if (st_in_use() && !strcmp(profiles_active(), renewId)) { profiles_give_key(renewId, key); if (sessionHook) sessionHook(); } }

void stprof_forget(void) { gen++; fresh = asking = renewing = 0; tell(ST_NET); nextTry = renewAt = 0; memset(&MG, 0, sizeof MG); }
void stprof_tick(void) {
  if (!sb_signed_in() || !sb_user_id()[0]) { since = 0; return; } Uint32 now = SDL_GetTicks();
  if (!since) { since = now ? now : 1; nextTry = now + 400; }
  if (!fresh && !asking && now >= nextTry) stprof_refresh(NULL, NULL);
  if (!fresh || profiles_switching()) return;
  if (st_in_use() && !*store_get("pKey", "") && !profiles_locked(profiles_active()) && !renewing && now >= renewAt) { renewing = 1; snprintf(renewId, sizeof renewId, "%s", profiles_active()); stprof_auth(profiles_active(), "", on_renew, (void *)(uintptr_t)gen); }
  if (MG.on || !is_master() || (!profcarry_settled() && now - since < 30000)) return; /* (the account's other devices may have moved some already: their word first) */
  if (MG.wantId[0]) { const Profile *p = profiles_get(MG.wantId); char pin[8]; snprintf(pin, sizeof pin, "%s", MG.wantPin); MG.wantId[0] = 0; memset(MG.wantPin, 0, sizeof MG.wantPin); if (p && !p->del && !p->to[0] && !p->st) { mg_start(p, pin); return; } }
  const Profile *p = profiles_to_move(0); if (p) { mg_start(p, ""); return; }
  if (MG.moved) { int n = MG.moved; MG.moved = 0; if (movedHook) movedHook(n); } }
