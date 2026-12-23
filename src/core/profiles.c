/* Profiles: the shared half (see profiles.h). The list lives in state.json under "profiles" only once a second
   profile exists: { "acct", "ctr", "active", "ask", "list":[records] }. Each extra profile's own keys live in
   profile-<pacct>-<id>.json beside it, read only while it is in use.
   The account's Stremio profiles (its user's "premiumPrefs", core/stprof.c) are laid over that list each time it is read,
   never written into it: they are Stremio's, the same on every device already. What this device alone knows of them (a
   face chosen here, the last right PIN's hash) is under "off", beside the list. */
#include "core/profiles.h"
#include "core/stprof.h"
#include "core/stremio.h"
#include "core/store.h"
#include "platform/plat.h"
#include "sha256.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <dirent.h>
#include <pthread.h>
#include <unistd.h>
#include <sys/stat.h>

#define ST_MAX (PROF_MAX - 1)
static char pacct[12];
static Profile pr[16 + ST_MAX]; static int npr, nall; /* the list's records, deleted ones too (npr); after them the Stremio profiles (nall) */
static int live[16 + ST_MAX], nlive;     /* indexes of the ones shown, in their order */
static unsigned listHash;

static cJSON *pl(void) { cJSON *p = store_root_node("profiles"); return cJSON_IsObject(p) ? p : NULL; }
static const char *pjs(const cJSON *o, const char *k, const char *d) { const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k); return cJSON_IsString(v) && v->valuestring ? v->valuestring : d; }
static double pjn(const cJSON *o, const char *k, double d) { const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k); return cJSON_IsNumber(v) ? v->valuedouble : d; }

const char *profiles_device(void) { static char dev[12]; const char *c = store_root_get("castId", ""); /* (read each time: one lookup) */
  if (strlen(c) >= 8) { snprintf(dev, sizeof dev, "%.8s", c); return dev; }
  if (!dev[0]) snprintf(dev, sizeof dev, "dev00000"); return dev; }

#include "core/sbrand.h"
static int rnd(unsigned char *b, size_t n) { return sb_random(b, n); } /* (the system's source only: without it, no new id and no lock code) */

static void rec_from(Profile *p, const cJSON *o) { memset(p, 0, sizeof *p);
  snprintf(p->id, sizeof p->id, "%s", pjs(o, "id", "")); snprintf(p->name, sizeof p->name, "%s", pjs(o, "name", "")); snprintf(p->by, sizeof p->by, "%s", pjs(o, "by", ""));
  const cJSON *f = cJSON_GetObjectItemCaseSensitive(o, "face"); p->seed = (unsigned)pjn(f, "s", 0); p->pal = (int)pjn(f, "p", 0);
  snprintf(p->pin, sizeof p->pin, "%s", pjs(o, "pin", "")); p->ord = (int)pjn(o, "ord", 0); p->del = (int)pjn(o, "del", 0); p->kids = (int)pjn(o, "kids", 0); p->r = (long long)pjn(o, "r", 0); snprintf(p->to, sizeof p->to, "%s", pjs(o, "to", "")); }
static cJSON *rec_json(const Profile *p) { cJSON *o = cJSON_CreateObject(); cJSON_AddStringToObject(o, "id", p->id); cJSON_AddStringToObject(o, "name", p->own[0] ? p->own : p->name); /* (main's own, never Stremio's in its place) */
  cJSON *f = cJSON_AddObjectToObject(o, "face"); cJSON_AddNumberToObject(f, "s", (double)p->seed); cJSON_AddNumberToObject(f, "p", p->pal);
  if (p->pin[0]) cJSON_AddStringToObject(o, "pin", p->pin); cJSON_AddNumberToObject(o, "ord", p->ord); cJSON_AddNumberToObject(o, "r", (double)p->r); cJSON_AddStringToObject(o, "by", p->by);
  if (p->del) cJSON_AddNumberToObject(o, "del", 1); if (p->kids) cJSON_AddNumberToObject(o, "kids", 1); if (p->to[0]) cJSON_AddStringToObject(o, "to", p->to); return o; }
static int ord_cmp(const void *a, const void *b) { const Profile *x = &pr[*(const int *)a], *y = &pr[*(const int *)b]; if (!strcmp(x->id, PROF_MAIN)) return -1; if (!strcmp(y->id, PROF_MAIN)) return 1; if (x->st != y->st) return y->st - x->st; if (x->st) return strcmp(x->id, y->id); /* (Stremio's as its apps order them, then this app's own) */ return x->ord != y->ord ? x->ord - y->ord : strcmp(x->id, y->id); }
/* ---- the Stremio profiles over the list ---- */
static unsigned hstr(unsigned h, const char *s) { for (; s && *s; s++) h = (h ^ (unsigned char)*s) * 16777619u; return (h ^ '|') * 16777619u; }
static const cJSON *off_of(const char *id) { return cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(pl(), "off"), id); }
static cJSON *off_make(const char *id) { cJSON *p = pl(); if (!p) return NULL; cJSON *o = cJSON_GetObjectItemCaseSensitive(p, "off"); if (!cJSON_IsObject(o)) { cJSON_DeleteItemFromObjectCaseSensitive(p, "off"); o = cJSON_AddObjectToObject(p, "off"); }
  cJSON *e = cJSON_GetObjectItemCaseSensitive(o, id); if (!cJSON_IsObject(e)) { cJSON_DeleteItemFromObjectCaseSensitive(o, id); e = cJSON_AddObjectToObject(o, id); } return e; }
static int st_id_ok(const char *id) { size_t n = id ? strlen(id) : 0; if (n < 11 || n >= PROF_ID) return 0; for (; *id; id++) if (!((*id >= '0' && *id <= '9') || (*id >= 'a' && *id <= 'z') || (*id >= 'A' && *id <= 'Z'))) return 0; return 1; } /* (it names files: letters and digits only; longer than any of this app's own) */
static void st_pic(const cJSON *e, char *out, size_t cap) { out[0] = 0; const char *g = pjs(e, "gravatar", ""); double a = pjn(e, "avatar", -1); /* (as Stremio's apps: the Gravatar first, else one of its own twelve) */
  if (!strncmp(g, "https://", 8) && strlen(g) < 160) snprintf(out, cap, "%s%s", g, strchr(g, '?') ? "" : "?s=256&r=g&d=404"); else if (a >= 0 && a <= 99) snprintf(out, cap, "https://www.stremio.com/images/avatars/avatar-%d.png", (int)a); }
static void overlay(void) {
  nall = npr; const cJSON *m = stprof_map(), *e; const char *me = sb_user_id(); if (!m || !me || !*me) return;
  cJSON_ArrayForEach(e, m) { if (!e->string || !cJSON_IsObject(e)) continue; const char *nm = pjs(e, "name", ""); int pin = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(e, "hasPin"));
    if (!strcmp(e->string, me)) { for (int i = 0; i < npr; i++) if (!strcmp(pr[i].id, PROF_MAIN)) { Profile *p = &pr[i]; p->st = 1; p->hasPin = pin; snprintf(p->own, sizeof p->own, "%s", p->name); p->noName = !*nm || !strcasecmp(nm, "Master Profile"); if (!p->noName) snprintf(p->name, sizeof p->name, "%.63s", nm); /* (what Stremio calls it until it is named there: the name it has here stays) */ if (!p->seed && !p->pal) st_pic(e, p->pic, sizeof p->pic); } continue; } /* (main: its Stremio picture until a face was chosen) */
    if (!st_id_ok(e->string) || nall >= npr + ST_MAX) continue;
    Profile *p = &pr[nall++]; memset(p, 0, sizeof *p); snprintf(p->id, sizeof p->id, "%s", e->string); snprintf(p->name, sizeof p->name, "%.63s", *nm ? nm : "Profile"); p->st = 1; p->hasPin = pin; p->paused = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(e, "locked"));
    /* its face: the one chosen on this device; its Stremio picture; the one it had here before it moved; one drawn from its id */
    unsigned h = hstr(2166136261u, p->id); p->seed = h % 9973u; p->pal = (int)((h >> 8) % PROF_PALETTES);
    const cJSON *f = cJSON_GetObjectItemCaseSensitive(off_of(p->id), "face"); if (f) { p->seed = (unsigned)pjn(f, "s", 0); p->pal = (int)pjn(f, "p", 0); continue; }
    for (int i = 0; i < npr; i++) if (!pr[i].del && !strcmp(pr[i].to, p->id)) { p->seed = pr[i].seed; p->pal = pr[i].pal; break; }
    st_pic(e, p->pic, sizeof p->pic); } }
static void reread(void) { npr = nlive = nall = 0; cJSON *p = pl(); const cJSON *l = p ? cJSON_GetObjectItemCaseSensitive(p, "list") : NULL, *e;
  if (cJSON_IsArray(l)) cJSON_ArrayForEach(e, l) if (npr < 16) { rec_from(&pr[npr], e); if (pr[npr].id[0]) npr++; }
  overlay();
  for (int i = 0; i < nall; i++) if (!pr[i].del && !pr[i].to[0]) live[nlive++] = i; qsort(live, (size_t)nlive, sizeof *live, ord_cmp); /* (one moved to Stremio: that one shows, not it) */
  { int max = nall - npr + PROF_LOCAL; if (max > PROF_MAX) max = PROF_MAX; if (nlive > max) { static int warned; if (!warned++) fprintf(stderr, "[profiles] %d on the account: the first %d shown (two devices added at once); the rest come back when one goes\n", nlive, max); nlive = max; } } /* (5 an account across every device: the same 5 everywhere, main and then the order they were made in; none deleted for it) */
  unsigned h = 2166136261u; char *t = p ? cJSON_PrintUnformatted(cJSON_GetObjectItemCaseSensitive(p, "list")) : NULL; for (const char *c = t ? t : ""; *c; c++) h = (h ^ (unsigned char)*c) * 16777619u; free(t);
  for (int i = 0; i < nall; i++) if (pr[i].st) { char x[24]; snprintf(x, sizeof x, "%d%d%u,%d", pr[i].hasPin, pr[i].paused, pr[i].seed, pr[i].pal); h = hstr(hstr(hstr(hstr(h, pr[i].id), pr[i].name), pr[i].pic), x); } listHash = h; }
static void save(void) { cJSON *p = pl(); if (!p) return; cJSON *l = cJSON_CreateArray(); for (int i = 0; i < npr; i++) cJSON_AddItemToArray(l, rec_json(&pr[i]));
  cJSON_DeleteItemFromObjectCaseSensitive(p, "list"); cJSON_AddItemToObject(p, "list", l); store_root_set_node("profiles", p); reread(); }

long long profiles_next_rev(void) { cJSON *p = pl(); long long c = p ? (long long)pjn(p, "ctr", 0) : 0; c++; if (p) { cJSON_DeleteItemFromObjectCaseSensitive(p, "ctr"); cJSON_AddNumberToObject(p, "ctr", (double)c); } return c; }
void profiles_saw_rev(long long r) { cJSON *p = pl(); if (!p || (long long)pjn(p, "ctr", 0) >= r) return; cJSON_DeleteItemFromObjectCaseSensitive(p, "ctr"); cJSON_AddNumberToObject(p, "ctr", (double)r); }

int profiles_count(void) { return nlive ? nlive : 1; }
int profiles_on(void) { return nlive >= 1; } /* (the owner, 2026-11-18: like Netflix, every account has its profiles, one at least) */
const Profile *profiles_at(int i) { static Profile mainOnly; if (!nlive) { if (i) return NULL; memset(&mainOnly, 0, sizeof mainOnly); snprintf(mainOnly.id, sizeof mainOnly.id, PROF_MAIN); return &mainOnly; } return i >= 0 && i < nlive ? &pr[live[i]] : NULL; }
const Profile *profiles_get(const char *id) { if (!id) return NULL; for (int i = 0; i < nall; i++) if (!strcmp(pr[i].id, id)) return &pr[i]; return !strcmp(id, PROF_MAIN) ? profiles_at(0) : NULL; }
static Profile *rec(const char *id) { for (int i = 0; i < npr; i++) if (!strcmp(pr[i].id, id)) return &pr[i]; return NULL; }
const char *profiles_active(void) { cJSON *p = pl(); const char *a = p ? pjs(p, "active", PROF_MAIN) : PROF_MAIN; const Profile *r = profiles_get(a); return r && !r->del ? a : PROF_MAIN; }
int profiles_is_main(void) { return !strcmp(profiles_active(), PROF_MAIN); }
int profiles_ask_at_start(void) { cJSON *p = pl(); return p ? strcmp(pjs(p, "ask", "true"), "false") != 0 : 0; }
void profiles_set_ask_at_start(int on) { cJSON *p = pl(); if (!p) return; cJSON_DeleteItemFromObjectCaseSensitive(p, "ask"); cJSON_AddStringToObject(p, "ask", on ? "true" : "false"); store_root_set_node("profiles", p); }

const char *profiles_file_of(const char *id, char *out, size_t cap) { snprintf(out, cap, "%s/profile-%s-%s.json", store_data_dir(), pacct[0] ? pacct : "none", id); return out; }
static void file_for(const char *base, const char *a, char *out, size_t cap) {
  if (!strcmp(a, PROF_MAIN)) { snprintf(out, cap, "%s", base); return; }
  const char *dot = strrchr(base, '.'), *sl = strrchr(base, '/'); if (!dot || (sl && dot < sl)) { snprintf(out, cap, "%s-%s", base, a); return; }
  snprintf(out, cap, "%.*s-%s%s", (int)(dot - base), base, a, dot); }
void profiles_person_file(const char *base, char *out, size_t cap) { file_for(base, profiles_active(), out, cap); }
/* the files beside the store that are a person's (their Trakt link and marks): gone with the person */
static const char *const PFILES[] = { "trakt.auth", "trakt-watched.json", NULL };
static void person_files_remove(const char *id) { if (!id || !strcmp(id, PROF_MAIN)) return;
  for (int i = 0; PFILES[i]; i++) { char nm[200], f[1400]; file_for(PFILES[i], id, nm, sizeof nm); snprintf(f, sizeof f, "%s/%s", store_data_dir(), nm); store_remove_file(f); } }

/* ---- the lock: a salted hash, a soft lock ---- */
static void hexs(const unsigned char *b, size_t n, char *o) { static const char *h = "0123456789abcdef"; for (size_t i = 0; i < n; i++) { o[i * 2] = h[b[i] >> 4]; o[i * 2 + 1] = h[b[i] & 15]; } o[n * 2] = 0; }
static void pin_hash(const char *salt, const char *pin, char *out) { SHA256_CTX c; unsigned char d[32]; sha256_init(&c); sha256_update(&c, (const unsigned char *)salt, strlen(salt)); sha256_update(&c, (const unsigned char *)"|", 1); sha256_update(&c, (const unsigned char *)pin, strlen(pin)); sha256_final(&c, d); hexs(d, 16, out); }
static int pin_ok_form(const char *p) { if (!p || strlen(p) != 4) return 0; for (int i = 0; i < 4; i++) if (p[i] < '0' || p[i] > '9') return 0; return 1; }
int profiles_locked(const char *id) { const Profile *p = profiles_get(id); return p && (p->pin[0] || p->hasPin); }
static int pin_same(const char *kept, const char *pin4) { if (!pin_ok_form(pin4)) return 0;
  const char *d = strchr(kept, '$'); if (!d) return 0; char salt[40]; snprintf(salt, sizeof salt, "%.*s", (int)(d - kept), kept); char h[40]; pin_hash(salt, pin4, h); return !strcmp(h, d + 1); }
static int pin_make(const char *pin4, char *out, size_t cap) { if (!pin_ok_form(pin4)) return 0; unsigned char b[6]; if (!rnd(b, 6)) return 0; char salt[16]; hexs(b, 6, salt); char h[40]; pin_hash(salt, pin4, h); snprintf(out, cap, "%s$%s", salt, h); return 1; }
/* (the app's own lock: a Stremio PIN is checked by Stremio, stprof_pin) */
int profiles_check_pin(const char *id, const char *pin4) { const Profile *p = profiles_get(id); if (!p) return 1; if (!p->pin[0]) return !p->hasPin; return pin_same(p->pin, pin4); }
void profiles_keep_pin(const char *id, const char *pin4) { char k[80]; if (!profiles_is_st(id)) return;
  if (!pin4) { cJSON *o = (cJSON *)(uintptr_t)off_of(id); if (o && cJSON_GetObjectItemCaseSensitive(o, "pin")) { cJSON_DeleteItemFromObjectCaseSensitive(o, "pin"); store_root_set_node("profiles", pl()); } return; }
  if (!pin_make(pin4, k, sizeof k)) return; const char *was = pjs(off_of(id), "pin", ""); if (*was && pin_same(was, pin4)) return;
  cJSON *o = off_make(id); if (!o) return; cJSON_DeleteItemFromObjectCaseSensitive(o, "pin"); cJSON_AddStringToObject(o, "pin", k); store_root_set_node("profiles", pl()); }
int profiles_kept_pin(const char *id, const char *pin4) { const char *k = pjs(off_of(id), "pin", ""); return *k ? pin_same(k, pin4) : -1; }
static int wrongN; static double closedUntil;
static double now_s(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec / 1e9; }
double profiles_pin_wait(void) { double w = closedUntil - now_s(); return w > 0 ? w : 0; }
void profiles_pin_wrong(void) { if (++wrongN >= 5) { wrongN = 0; closedUntil = now_s() + 30; } }
void profiles_pin_right(void) { wrongN = 0; }

/* ---- changes made here ---- */
static int name_ok(const char *n) { size_t l = n ? strlen(n) : 0; if (!l || l > 60) return 0; { int seen = 0; for (const char *c = n; *c; c++) if (!(*c == ' ' || *c == '\t' || (unsigned char)*c < 0x20)) seen = 1; if (!seen) return 0; } /* (blank: refused) */ size_t cps = 0; for (const char *c = n; *c; c++) if (((unsigned char)*c & 0xc0) != 0x80) cps++; return cps >= 1 && cps <= PROF_NAME_MAX; }
/* a name cut to PROF_NAME_MAX characters (whole characters: never half of one) */
void profiles_short(const char *in, char *out, size_t cap) { size_t i = 0, n = 0; if (!cap) return; while (in && in[i]) { if (((unsigned char)in[i] & 0xc0) != 0x80) { if (n == PROF_NAME_MAX) break; n++; } i++; } if (i >= cap) i = cap - 1; while (i && ((unsigned char)in[i] & 0xc0) == 0x80) i--; memcpy(out, in ? in : "", i); out[i] = 0; }
void profiles_label(const char *in, char *out, size_t cap) { profiles_short(in, out, cap); size_t l = strlen(out); if (!in || !strcmp(in, out) || !l) return; do l--; while (l && ((unsigned char)out[l] & 0xc0) == 0x80); while (l && out[l - 1] == ' ') l--; snprintf(out + l, cap - l, "\xe2\x80\xa6"); }
static void stamp(Profile *p) { p->r = profiles_next_rev(); snprintf(p->by, sizeof p->by, "%s", profiles_device()); }
/* the preferences a new person starts with, copied from someone's */
static const char *const PREFS[] = { "seekStep", "bingeWatch", "enableNextVideo", "nextCard", "showChapters", "seekPreviews", "seekPreviewsWait", "skipIntro", "aspectMode", "trailerPlace", "bgTrailer", "bgTrailerVol", "subsLang", "subsMode", "subtitleSize", "subsFont", "subsFontAr", "subsColor", "subsOutlineColor", "subsBgStyle", "subsBright", "subsPosPct", "subsPosition", "subsAssStyle", "defaultAudioTrack", "enableDefaultAudioTrack", "uiSound", "accent", "clockFormat", "spoilers", "ssDelay", "uiLang", "libSort", "homeLayout", "homeScale", "homeStyle", NULL };
/* the first extra profile: the list made, main's record in it (named from the account, as on the account's page) */
static void list_begin(void) { if (pl()) return; cJSON *p = cJSON_CreateObject(); cJSON_AddStringToObject(p, "acct", pacct); cJSON_AddNumberToObject(p, "ctr", 0); cJSON_AddStringToObject(p, "active", PROF_MAIN); cJSON_AddItemToObject(p, "list", cJSON_CreateArray());
  store_root_set_node("profiles", p); reread();
  Profile m; memset(&m, 0, sizeof m); snprintf(m.id, sizeof m.id, PROF_MAIN); const cJSON *u = store_root_node("user"); const char *e = pjs(u, "email", ""); const char *fn = pjs(u, "fullname", "");
  { char t[64]; if (*fn) snprintf(t, sizeof t, "%.*s", (int)strcspn(fn, " "), fn); /* (a full name: its first word) */ else { size_t k = strcspn(e, "@"); if (k > 60) k = 60; snprintf(t, sizeof t, "%.*s", (int)k, e); if (t[0] >= 'a' && t[0] <= 'z') t[0] -= 32; } /* (the email: what is before the @) */
    profiles_short(t, m.name, sizeof m.name); }
  if (!m.name[0]) snprintf(m.name, sizeof m.name, "1"); m.seed = 0; m.pal = 0; /* (the cat on cream: the first character) */ stamp(&m); pr[npr++] = m; save(); }
int profiles_add(const char *name, unsigned seed, int pal, char *outId, size_t cap) {
  { int own = 0; for (int i = 0; i < nlive; i++) own += !pr[live[i]].st || !strcmp(pr[live[i]].id, PROF_MAIN); if (!name_ok(name) || own >= PROF_LOCAL || profiles_count() >= PROF_MAX || npr >= 15) return 0; }
  long long fb = store_free_bytes(); if (fb >= 0 && fb < 4LL * 1024 * 1024) { fprintf(stderr, "[profiles] not added: too little room\n"); return 0; }
  list_begin();
  Profile p; memset(&p, 0, sizeof p); static const char a32[] = "abcdefghijklmnopqrstuvwxyz234567";
  for (int tries = 0; tries < 20; tries++) { unsigned char b[8]; if (!rnd(b, 8)) return 0; for (int i = 0; i < 8; i++) p.id[i] = a32[b[i] & 31]; p.id[8] = 0; if (!rec(p.id) && strcmp(p.id, PROF_MAIN)) break; }
  snprintf(p.name, sizeof p.name, "%s", name); p.seed = seed; p.pal = ((pal % PROF_PALETTES) + PROF_PALETTES) % PROF_PALETTES; int mo = 0; for (int i = 0; i < npr; i++) if (pr[i].ord > mo) mo = pr[i].ord; p.ord = mo + 1; stamp(&p);
  /* its file: a copy of the preferences of the one in use (its language and subtitles right from the first second), an empty library */
  cJSON *t = cJSON_CreateObject();
  for (int i = 0; PREFS[i]; i++) { const char *v = store_kept(PREFS[i], NULL); /* (never a value the studio only previews) */ if (v) cJSON_AddStringToObject(t, PREFS[i], v); }
  { const cJSON *e; cJSON_ArrayForEach(e, store_tree(0)) if (e->string && !strncmp(e->string, "adOn_", 5) && cJSON_IsString(e)) cJSON_AddStringToObject(t, e->string, e->valuestring); } /* (its addons on and off as its maker's) */
  cJSON_AddStringToObject(t, "adOnFrom", profiles_active()); /* (made with them: no taking main's later) */
  char f[1200]; profiles_file_of(p.id, f, sizeof f); int ok = store_write_json(f, t); cJSON_Delete(t);
  if (!ok) { fprintf(stderr, "[profiles] not added: its file could not be written\n"); return 0; }
  pr[npr++] = p; save(); if (outId) snprintf(outId, cap, "%s", p.id); fprintf(stderr, "[profiles] added %s (%d now)\n", p.id, profiles_count()); return 1; }
/* (these three change the list's records: a Stremio profile has none, but for the face kept here) */
int profiles_rename(const char *id, const char *name) { Profile *p = rec(id); if (!p || p->del || !name_ok(name)) return 0; if (!strcmp(p->own[0] ? p->own : p->name, name)) return 1; snprintf(p->name, sizeof p->name, "%s", name); p->own[0] = 0; stamp(p); save(); return 1; }
int profiles_set_face(const char *id, unsigned seed, int pal) {
  if (strcmp(id, PROF_MAIN) && profiles_is_st(id)) { cJSON *o = off_make(id); if (!o) return 0; cJSON_DeleteItemFromObjectCaseSensitive(o, "face"); cJSON *f = cJSON_AddObjectToObject(o, "face"); cJSON_AddNumberToObject(f, "s", (double)seed); cJSON_AddNumberToObject(f, "p", ((pal % PROF_PALETTES) + PROF_PALETTES) % PROF_PALETTES); store_root_set_node("profiles", pl()); reread(); return 1; }
  Profile *p = rec(id); if (!p || p->del) return 0; p->seed = seed; p->pal = ((pal % PROF_PALETTES) + PROF_PALETTES) % PROF_PALETTES; stamp(p); save(); return 1; }
int profiles_set_pin(const char *id, const char *pin4) { Profile *p = rec(id); if (!p || p->del) return 0;
  if (!pin4) p->pin[0] = 0; else if (!pin_make(pin4, p->pin, sizeof p->pin)) return 0;
  stamp(p); save(); fprintf(stderr, "[profiles] %s %s\n", id, pin4 ? "locked" : "unlocked"); return 1; }
static void use_main_now(void);
int profiles_delete(const char *id) { Profile *p = rec(id); if (!p || p->del || !strcmp(id, PROF_MAIN)) return 0;
  int wasActive = !strcmp(profiles_active(), id); if (wasActive) use_main_now();
  p->del = 1; p->name[0] = 0; p->pin[0] = 0; stamp(p); save();
  char f[1200]; profiles_file_of(id, f, sizeof f); store_remove_file(f); person_files_remove(id); fprintf(stderr, "[profiles] deleted %s\n", id); return 1; }

/* ---- switching ---- */
static void (*hooks[16])(void); static int nhooks;
void profiles_on_switch(void (*h)(void)) { if (nhooks < 16) hooks[nhooks++] = h; }
/* the steps of a switch: the file read (its thread), then, for a Stremio profile without them, its session and its
   addons asked for; the person in use stays until everything is there */
enum { SW_READ, SW_KEY, SW_ADDONS, SW_DONE };
static struct { pthread_mutex_t mu; int busy, ready, stage, merged, wrote, cancel; unsigned gen; char id[PROF_ID]; char olds[8][12]; int nolds; cJSON *tree; } SWT = { .mu = PTHREAD_MUTEX_INITIALIZER };
static void (*failHook)(const char *, int);
void profiles_on_fail(void (*h)(const char *, int)) { failHook = h; }
static void set_active(const char *id) { cJSON *p = pl(); if (!p) return; cJSON_DeleteItemFromObjectCaseSensitive(p, "active"); cJSON_AddStringToObject(p, "active", id); store_root_set_node("profiles", p); }
static void run_hooks(void) { for (int i = 0; i < nhooks; i++) hooks[i](); }
static void use_main_now(void) { if (!store_person_on() && profiles_is_main()) return; store_person_attach(NULL, NULL); set_active(PROF_MAIN); fprintf(stderr, "[profiles] in use: main\n"); run_hooks(); }
static cJSON *read_person(const char *id) { char f[1200]; profiles_file_of(id, f, sizeof f); int bad = 0; cJSON *t = store_read_json(f, &bad); if (!t || !cJSON_IsObject(t)) { cJSON_Delete(t); t = cJSON_CreateObject(); } return t; } /* (absent or unreadable: an empty profile, never another person's data) */

/* ---- the sessions of the Stremio profiles: in each one's own file (pKey), and here from the moment one is given until
   its profile opens ---- */
static struct { char id[PROF_ID], key[256]; } fresh[PROF_MAX];
static const char *fresh_key(const char *id) { for (int i = 0; i < PROF_MAX; i++) if (fresh[i].key[0] && !strcmp(fresh[i].id, id)) return fresh[i].key; return NULL; }
static void fresh_done(const char *id) { for (int i = 0; i < PROF_MAX; i++) if (!strcmp(fresh[i].id, id)) memset(&fresh[i], 0, sizeof fresh[i]); }
static void set_str(cJSON *o, const char *k, const char *v) { cJSON_DeleteItemFromObjectCaseSensitive(o, k); cJSON_AddStringToObject(o, k, v); }
void profiles_give_key(const char *id, const char *key) { if (!key || !*key || strlen(key) >= sizeof fresh[0].key || !strcmp(id, PROF_MAIN) || !profiles_is_st(id)) return;
  if (store_person_on() && !strcmp(profiles_active(), id)) { store_set("pKey", key); return; }
  fresh_done(id); for (int i = 0; i < PROF_MAX; i++) if (!fresh[i].key[0]) { snprintf(fresh[i].id, sizeof fresh[i].id, "%s", id); snprintf(fresh[i].key, sizeof fresh[i].key, "%s", key); return; } }
/* signing out: each profile's session ended with the account's, none left in its file */
static void keys_drop(void) { store_writes_wait(); DIR *d = opendir(store_data_dir()); struct dirent *de; char pre[40]; snprintf(pre, sizeof pre, "profile-%s-", pacct); size_t n = strlen(pre);
  while (d && (de = readdir(d))) { if (strncmp(de->d_name, pre, n) || strcspn(de->d_name + n, ".") <= 10 || strcmp(de->d_name + n + strcspn(de->d_name + n, "."), ".json")) continue; /* (only theirs: the long ids) */
    char f[1400]; snprintf(f, sizeof f, "%s/%s", store_data_dir(), de->d_name); cJSON *t = store_read_json(f, NULL); const char *k = pjs(t, "pKey", ""); if (*k) { stprof_end(k); set_str(t, "pKey", ""); store_write_json(f, t); } cJSON_Delete(t); }
  if (d) closedir(d); }

/* ---- one of this app's own profiles, moved into the Stremio one it became ---- */
int profiles_is_st(const char *id) { const Profile *p = profiles_get(id); return p && p->st; }
const char *profiles_resolve(const char *id) { const Profile *p = profiles_get(id); return p && p->to[0] && profiles_is_st(p->to) ? p->to : id; }
const char *profiles_moved(void) { const Profile *p = profiles_get(profiles_active()), *t = p && p->to[0] ? profiles_get(p->to) : NULL; return t && t->st && !t->paused ? t->id : NULL; }
const Profile *profiles_to_move(int locked) { const Profile *b = NULL; for (int i = 0; i < npr; i++) { const Profile *p = &pr[i]; if (p->del || p->to[0] || !p->name[0] || !strcmp(p->id, PROF_MAIN) || !!p->pin[0] != !!locked || stprof_tried(p->id)) continue; if (!b || p->ord < b->ord) b = p; } return b; }
int profiles_link(const char *id, const char *to, int adds) { Profile *p = rec(id); if (!p || p->del || p->to[0] || !strcmp(id, PROF_MAIN) || !profiles_is_st(to)) return 0; snprintf(p->to, sizeof p->to, "%s", to); stamp(p); if (adds) { cJSON *o = off_make(to); if (o) { cJSON_DeleteItemFromObjectCaseSensitive(o, "adds"); cJSON_AddTrueToObject(o, "adds"); } } save(); fprintf(stderr, "[profiles] %s is now the Stremio profile %s\n", id, to); return 1; }
/* its addons were the account's, which the Stremio profile it was matched with (one that existed already) may lack: "adds",
   until they were added to that one's own, once (never again: one removed there later stays removed) */
void profiles_adds_done(const char *id) { cJSON *o = off_make(id); if (o && cJSON_GetObjectItemCaseSensitive(o, "adds")) { cJSON_DeleteItemFromObjectCaseSensitive(o, "adds"); store_root_set_node("profiles", pl()); } }
static int olds_of(const char *id, char (*out)[12]) { int n = 0; for (int i = 0; i < npr && n < 8; i++) if (!pr[i].del && !strcmp(pr[i].to, id)) snprintf(out[n++], sizeof out[0], "%.11s", pr[i].id); return n; }
/* x's data into y: a title goes in when y lacks it or has it older; any other key only when y lacks it */
static int absorb(cJSON *y, const cJSON *x) { int n = 0; const cJSON *e, *it; if (!cJSON_IsObject(x)) return 0;
  cJSON_ArrayForEach(e, x) { if (!e->string || !strcmp(e->string, "pKey") || !strcmp(e->string, "addons")) continue; cJSON *mine = cJSON_GetObjectItemCaseSensitive(y, e->string);
    if (!mine) { cJSON_AddItemToObject(y, e->string, cJSON_Duplicate(e, 1)); n++; continue; }
    if (strcmp(e->string, "lib") || !cJSON_IsObject(mine)) continue;
    cJSON_ArrayForEach(it, e) { if (!it->string) continue; const cJSON *m = cJSON_GetObjectItemCaseSensitive(mine, it->string); if (m && strcmp(pjs(m, "_mtime", ""), pjs(it, "_mtime", "")) >= 0) continue;
      char k[200]; if (strlen(it->string) >= sizeof k) continue; snprintf(k, sizeof k, "%s", it->string); cJSON_DeleteItemFromObjectCaseSensitive(mine, k); cJSON_AddItemToObject(mine, k, cJSON_Duplicate(it, 1)); n++; } }
  return n; }
static int absorb_files(cJSON *y, char (*olds)[12], int n) { int got = 0; for (int i = 0; i < n; i++) { char f[1200]; profiles_file_of(olds[i], f, sizeof f); cJSON *x = store_read_json(f, NULL); if (x) { got++; absorb(y, x); cJSON_Delete(x); } } return got; }
/* its data is in the new one's file, written: the old file goes, its Trakt link and marks take the new one's name (the
   later written wins), its values keep their revisions */
static void olds_settle(const char *id) { char olds[8][12]; int n = olds_of(id, olds);
  for (int i = 0; i < n; i++) { char f[1200]; profiles_file_of(olds[i], f, sizeof f); struct stat a, b; if (!stat(f, &a)) store_remove_file(f);
    for (int k = 0; PFILES[k]; k++) { char nf[200], nt[200], from[1400], to[1400]; file_for(PFILES[k], olds[i], nf, sizeof nf); file_for(PFILES[k], id, nt, sizeof nt); snprintf(from, sizeof from, "%s/%s", store_data_dir(), nf); snprintf(to, sizeof to, "%s/%s", store_data_dir(), nt);
      if (stat(from, &a)) continue; if (!stat(to, &b) && b.st_mtime >= a.st_mtime) store_remove_file(from); else rename(from, to); }
    cJSON *rv = cJSON_GetObjectItemCaseSensitive(pl(), "rev"), *o = cJSON_GetObjectItemCaseSensitive(rv, olds[i]);
    if (o) { if (cJSON_GetObjectItemCaseSensitive(rv, id)) cJSON_DeleteItemFromObjectCaseSensitive(rv, olds[i]); else cJSON_AddItemToObject(rv, id, cJSON_DetachItemFromObjectCaseSensitive(rv, olds[i])); store_root_set_node("profiles", pl()); } } }
/* a Stremio profile opened here the first time, with nothing of an older self: main's preferences (its language and
   subtitles right from the first second); its addons are its own, all on */
static int seed_new(cJSON *t) { if (cJSON_GetObjectItemCaseSensitive(t, "adOnFrom")) return 0;
  for (int i = 0; PREFS[i]; i++) { const char *v = pjs(store_tree(1), PREFS[i], NULL); if (v && !cJSON_GetObjectItemCaseSensitive(t, PREFS[i])) cJSON_AddStringToObject(t, PREFS[i], v); }
  cJSON_AddStringToObject(t, "adOnFrom", PROF_MAIN); return 1; }
cJSON *profiles_absorb_now(const char *id) {
  if (!strcmp(id, PROF_MAIN) || !profiles_is_st(id) || SWT.busy || !strcmp(profiles_active(), id) || !strcmp(profiles_resolve(profiles_active()), id)) return NULL; /* (in use, or its older self is: done when it opens) */
  store_writes_wait(); cJSON *t = read_person(id); char olds[8][12]; int n = olds_of(id, olds), got = absorb_files(t, olds, n); const char *k = fresh_key(id); if (k) set_str(t, "pKey", k); seed_new(t);
  char f[1200]; profiles_file_of(id, f, sizeof f); if (!store_write_json(f, t)) { cJSON_Delete(t); return NULL; }
  fresh_done(id); if (got) olds_settle(id); return t; }
const char *profiles_settled(const char *id) { const Profile *p = rec(id), *t = p && p->to[0] && strcmp(id, PROF_MAIN) ? profiles_get(p->to) : NULL; char f[1200];
  if (!t || !t->st || !strcmp(t->id, PROF_MAIN) || SWT.busy || !strcmp(profiles_active(), id) || !access(profiles_file_of(id, f, sizeof f), F_OK)) return NULL;
  return !strcmp(profiles_active(), t->id) || !access(profiles_file_of(t->id, f, sizeof f), F_OK) ? t->id : NULL; }
int profiles_session(const char *id, char *out, size_t cap) { out[0] = 0; if (!strcmp(id, PROF_MAIN) || !profiles_is_st(id)) return 0; const char *k = fresh_key(id);
  if (store_person_on() && !strcmp(profiles_active(), id)) snprintf(out, cap, "%s", store_get("pKey", "")); else if (k) snprintf(out, cap, "%s", k);
  else { store_writes_wait(); cJSON *t = read_person(id); snprintf(out, cap, "%s", pjs(t, "pKey", "")); cJSON_Delete(t); } return out[0] != 0; }
int profiles_older_self(const char *id) { char o[8][12]; return olds_of(id, o) > 0; }
void profiles_user_changed(void) { if (!pl()) return; char was[PROF_ID]; snprintf(was, sizeof was, "%s", pjs(pl(), "active", PROF_MAIN)); reread();
  const Profile *a = profiles_get(was); if (store_person_on() && (!a || a->del || a->paused)) { fprintf(stderr, "[profiles] the one in use is no longer there on Stremio\n"); use_main_now(); } } /* (its file stays: this app deletes only what was deleted in it) */
void profiles_gone(const char *id) { if (!strcmp(id, PROF_MAIN)) return; if (!strcmp(profiles_active(), id)) use_main_now();
  char f[1200]; profiles_file_of(id, f, sizeof f); store_remove_file(f); person_files_remove(id); fresh_done(id); cJSON_DeleteItemFromObjectCaseSensitive(cJSON_GetObjectItemCaseSensitive(pl(), "off"), id);
  for (int i = 0; i < npr; i++) if (!pr[i].del && !strcmp(pr[i].to, id)) { pr[i].del = 1; pr[i].name[0] = pr[i].pin[0] = 0; stamp(&pr[i]); } /* (its older self too: gone from the devices that still show it) */
  save(); }

static void *switch_run(void *a) { (void)a; plat_thread_background(5); char id[PROF_ID], olds[8][12]; pthread_mutex_lock(&SWT.mu); snprintf(id, sizeof id, "%s", SWT.id); int n = SWT.nolds; memcpy(olds, SWT.olds, sizeof olds); pthread_mutex_unlock(&SWT.mu);
  store_writes_wait(); cJSON *t = read_person(id); /* (its file as last written: a switch away a moment ago queues that write, and a switch straight back read the file before it, losing what was just set) */
  int m = n ? absorb_files(t, olds, n) : 0;
  pthread_mutex_lock(&SWT.mu); SWT.tree = t; SWT.merged = m; SWT.ready = 1; pthread_mutex_unlock(&SWT.mu); return NULL; }
int profiles_switching(void) { return SWT.busy; }
static void sw_fail(int why) { char id[PROF_ID]; snprintf(id, sizeof id, "%s", SWT.id); cJSON_Delete(SWT.tree); SWT.tree = NULL; SWT.busy = SWT.ready = 0; SWT.gen++; fprintf(stderr, "[profiles] %s not opened (%s)\n", id, why == PF_NET ? "no answer" : why == PF_PIN ? "its PIN is needed" : "refused"); if (failHook) failHook(id, why); }
void profiles_use_cancel(void) { if (!SWT.busy) return; if (SWT.stage == SW_READ && !SWT.tree) { SWT.cancel = 1; return; } /* (its thread is reading: let go of when it is done) */ cJSON_Delete(SWT.tree); SWT.tree = NULL; SWT.busy = SWT.ready = 0; SWT.gen++; }
int profiles_use(const char *id0) {
  const char *id = strcmp(id0, profiles_active()) ? profiles_resolve(id0) : id0; const Profile *p = profiles_get(id); if (!p || p->del || p->paused || SWT.busy) return 0;
  if (!strcmp(id, profiles_active()) && (store_person_on() == !!strcmp(id, PROF_MAIN))) return 1;
  if (!strcmp(id, PROF_MAIN)) { use_main_now(); return 1; }
  store_flush(); SWT.busy = 1; SWT.ready = 0; SWT.stage = SW_READ; SWT.merged = SWT.wrote = SWT.cancel = 0; SWT.gen++; snprintf(SWT.id, sizeof SWT.id, "%s", id); SWT.nolds = p->st ? olds_of(id, SWT.olds) : 0;
  pthread_t th; if (pthread_create(&th, NULL, switch_run, NULL)) { store_writes_wait(); SWT.tree = read_person(id); SWT.merged = SWT.nolds ? absorb_files(SWT.tree, SWT.olds, SWT.nolds) : 0; SWT.ready = 1; } else pthread_detach(th); return 1; }
static void on_key(int r, const char *key, void *ud) { if (!SWT.busy || SWT.stage != SW_KEY || (unsigned)(uintptr_t)ud != SWT.gen) return; /* (given up, or another switch since) */
  if (r != ST_OK) { sw_fail(r == ST_NET ? PF_NET : r == ST_PIN ? PF_PIN : PF_REFUSED); return; } set_str(SWT.tree, "pKey", key); SWT.stage = SW_ADDONS; SWT.ready = 1; }
static void on_addons(cJSON *list, int joined, void *ud) { if (!SWT.busy || SWT.stage != SW_ADDONS || (unsigned)(uintptr_t)ud != SWT.gen) { cJSON_Delete(list); return; }
  if (joined) profiles_adds_done(SWT.id);
  if (!list) list = cJSON_Duplicate(store_root_node("addons"), 1); /* (not answered: main's until the next sync brings its own) */
  if (list) { cJSON_DeleteItemFromObjectCaseSensitive(SWT.tree, "addons"); cJSON_AddItemToObject(SWT.tree, "addons", list); } SWT.stage = SW_DONE; SWT.ready = 1; }
void profiles_tick(void) { if (!SWT.busy) return;
  pthread_mutex_lock(&SWT.mu); int r = SWT.ready; pthread_mutex_unlock(&SWT.mu); if (!r) return;
  if (SWT.cancel) { cJSON_Delete(SWT.tree); SWT.tree = NULL; SWT.busy = SWT.ready = SWT.cancel = 0; return; } /* (given up while its file was read) */
  const char *id = SWT.id; const Profile *p = profiles_get(id); if (!p || p->del) { cJSON_Delete(SWT.tree); SWT.tree = NULL; SWT.busy = SWT.ready = 0; use_main_now(); return; }
  void *g = (void *)(uintptr_t)SWT.gen; int join = p->st && cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(off_of(id), "adds"));
  if (p->st && SWT.stage == SW_READ) { const char *k = fresh_key(id); if (k) { set_str(SWT.tree, "pKey", k); SWT.wrote = 1; }
    if (*pjs(SWT.tree, "pKey", "")) SWT.stage = SW_ADDONS; else if (p->hasPin) { sw_fail(PF_PIN); return; } else { SWT.stage = SW_KEY; SWT.ready = 0; SWT.wrote = 1; stprof_auth(id, "", on_key, g); return; } }
  if (p->st && SWT.stage == SW_ADDONS) { if (!join && cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(SWT.tree, "addons"))) SWT.stage = SW_DONE;
    else { SWT.ready = 0; SWT.wrote = 1; stprof_addons(pjs(SWT.tree, "pKey", ""), join ? SWT.tree : NULL, on_addons, g); return; } }
  cJSON *t = SWT.tree; SWT.tree = NULL; SWT.busy = SWT.ready = 0; SWT.gen++;
  char f[1200]; profiles_file_of(id, f, sizeof f);
  if (p->st) { const Profile *a = profiles_get(profiles_active());
    if (a && store_person_on() && !strcmp(a->to, id)) { absorb(t, store_tree(0)); SWT.merged = 1; } /* (its older self was in use meanwhile: what it did since, too) */
    if (seed_new(t) || SWT.merged || SWT.wrote) store_write_json(f, t); }
  else if (!cJSON_GetObjectItemCaseSensitive(t, "adOnFrom")) { int n = 0; const cJSON *e; /* addons on and off became a person's (2026-11-26): a profile made before, on its first use, starts with main's (the device's until then) */
    cJSON_ArrayForEach(e, store_tree(1)) if (e->string && !strncmp(e->string, "adOn_", 5) && cJSON_IsString(e) && !cJSON_GetObjectItemCaseSensitive(t, e->string)) { cJSON_AddStringToObject(t, e->string, e->valuestring); n++; }
    cJSON_AddStringToObject(t, "adOnFrom", PROF_MAIN); store_write_json(f, t); fprintf(stderr, "[profiles] %s: addons on and off taken from main (%d)\n", id, n); }
  store_person_attach(t, f); if (SWT.merged) olds_settle(id); fresh_done(id);
  set_active(id); fprintf(stderr, "[profiles] in use: %s\n", id); run_hooks(); }

/* ---- the merge ---- */
int profiles_merge(const cJSON *list) { if (!cJSON_IsArray(list)) return 0; int ch = 0; const cJSON *e;
  cJSON_ArrayForEach(e, list) { Profile in; rec_from(&in, e); if (!in.id[0] || strlen(in.id) > 10) continue; profiles_saw_rev(in.r);
    if (!pl()) { if (!strcmp(in.id, PROF_MAIN) && cJSON_GetArraySize(list) < 2) continue; list_begin(); }
    Profile *l = rec(in.id);
    if (!l) { if (npr >= 15) continue; pr[npr++] = in; ch++; continue; }
    if (!in.to[0]) snprintf(in.to, sizeof in.to, "%s", l->to); /* (an older version, which knows nothing of the move, renamed it: moved it stays) */
    else if (!l->to[0] && in.r == l->r && !strcmp(in.by, l->by)) { snprintf(l->to, sizeof l->to, "%s", in.to); ch++; continue; } /* (the same change, passed on before by one of those) */
    if (in.r > l->r || (in.r == l->r && strcmp(in.by, l->by) > 0)) { if (memcmp(l, &in, sizeof in)) { int gone = in.del && !l->del; *l = in; ch++;
        if (gone) { char f[1200]; profiles_file_of(in.id, f, sizeof f); if (!store_person_on() || strcmp(pjs(pl(), "active", ""), in.id)) store_remove_file(f); person_files_remove(in.id); } } } } /* (deleted elsewhere: its files go here too) */
  if (ch) { save(); const char *ra = pjs(pl(), "active", PROF_MAIN); const Profile *a = profiles_get(ra);
    if (store_person_on() && (!a || a->del)) { char was[PROF_ID]; snprintf(was, sizeof was, "%s", ra); use_main_now(); char f[1200]; profiles_file_of(was, f, sizeof f); if (!a || a->del) store_remove_file(f); } /* (the one in use deleted elsewhere: main takes over) */
    fprintf(stderr, "[profiles] merged: %d changed\n", ch); }
  return ch; }
cJSON *profiles_list_json(void) { cJSON *l = cJSON_CreateArray(); for (int i = 0; i < npr; i++) cJSON_AddItemToArray(l, rec_json(&pr[i])); return l; }
unsigned profiles_list_hash(void) { return listHash; }

/* ---- accounts: parking ---- */
static void park_name(const char *a, char *out, size_t cap) { snprintf(out, cap, "%s/profiles-park-%s.json", store_data_dir(), a); }
void profiles_account_enter(const char *a) {
  snprintf(pacct, sizeof pacct, "%.8s", a ? a : "");
  cJSON *p = pl();
  if (p && strcmp(pjs(p, "acct", ""), pacct)) { fprintf(stderr, "[profiles] a list of another account at start: parked\n"); char was[12]; snprintf(was, sizeof was, "%s", pjs(p, "acct", "")); char keep[12]; snprintf(keep, sizeof keep, "%s", pacct); snprintf(pacct, sizeof pacct, "%s", was); profiles_account_leave(); snprintf(pacct, sizeof pacct, "%s", keep); p = NULL; }
  if (!p && pacct[0]) { char f[1200]; park_name(pacct, f, sizeof f); int bad = 0; cJSON *j = store_read_json(f, &bad);
    if (j && cJSON_IsObject(j)) { cJSON_DeleteItemFromObjectCaseSensitive(j, "parkedAt"); store_root_set_node("profiles", j); store_remove_file(f); fprintf(stderr, "[profiles] this account's profiles back\n"); } else cJSON_Delete(j);
    if (bad) { /* the parked list did not read: rebuilt from the profile files present, never reduced to main alone */
      DIR *d = opendir(store_data_dir()); struct dirent *de; char pre[40]; snprintf(pre, sizeof pre, "profile-%s-", pacct); size_t pl0 = strlen(pre);
      while (d && (de = readdir(d))) if (!strncmp(de->d_name, pre, pl0) && strstr(de->d_name, ".json") && !strstr(de->d_name, ".bad")) { char id[PROF_ID]; snprintf(id, sizeof id, "%.*s", (int)(strcspn(de->d_name + pl0, ".")), de->d_name + pl0);
        list_begin(); if (strlen(id) <= 10 && !rec(id) && npr < 15) /* (a Stremio profile's file: Stremio lists it) */ { Profile q; memset(&q, 0, sizeof q); snprintf(q.id, sizeof q.id, "%s", id); snprintf(q.name, sizeof q.name, "%d", npr + 1); q.seed = (unsigned)npr * 7919u; q.pal = npr % 12; q.ord = npr; stamp(&q); pr[npr++] = q; save(); } }
      if (d) closedir(d); } }
  reread();
  /* every account has its profiles: one made for it the first time (an existing user: their main, named from the account) */
  if (!pl() && pacct[0]) { list_begin(); fprintf(stderr, "[profiles] the account's first profile made\n"); }
  /* the person last in use, back (read now: a cold start, the splash covers it) */
  const char *act = profiles_active();
  /* a locked person never comes back by itself: the start is main's, and their code is asked when they are chosen (else
     Back on Who's watching, a phone's play or a home-screen card at the start left them in use without it) */
  if (strcmp(act, PROF_MAIN) && profiles_locked(act) && !profiles_locked(PROF_MAIN)) { fprintf(stderr, "[profiles] the person last in use is locked: the start is main's\n"); set_active(PROF_MAIN); act = PROF_MAIN; }
  if (strcmp(act, PROF_MAIN)) { char f[1200]; profiles_file_of(act, f, sizeof f); cJSON *t = read_person(act); char olds[8][12]; int on = profiles_is_st(act) ? olds_of(act, olds) : 0; if (on && absorb_files(t, olds, on) && store_write_json(f, t)) olds_settle(act); /* (its older self's data come from another device since) */
    if (profiles_is_st(act) && !cJSON_GetObjectItemCaseSensitive(t, "pKey")) cJSON_AddStringToObject(t, "pKey", ""); /* (a Stremio profile without its session: asked for again, core/stprof.c) */ store_person_attach(t, f); fprintf(stderr, "[profiles] in use: %s\n", act); }
  else store_person_attach(NULL, NULL);
}
void profiles_account_leave(void) {
  cJSON *p = pl(); profiles_use_cancel(); store_person_attach(NULL, NULL); stprof_forget(); memset(fresh, 0, sizeof fresh);
  if (p && pacct[0]) { keys_drop();
    cJSON *c = cJSON_Duplicate(p, 1); cJSON_DeleteItemFromObjectCaseSensitive(c, "active"); cJSON_AddStringToObject(c, "active", PROF_MAIN);
    { struct timespec tw; clock_gettime(CLOCK_REALTIME, &tw); static double lastAt; double at = tw.tv_sec + tw.tv_nsec / 1e9; if (at <= lastAt) at = lastAt + 0.001; lastAt = at; cJSON_AddNumberToObject(c, "parkedAt", at); } /* (to the millisecond, never two alike: the oldest is always the one parked first) */ char f[1200]; park_name(pacct, f, sizeof f); store_write_json(f, c); cJSON_Delete(c);
    fprintf(stderr, "[profiles] this account's profiles parked\n");
    /* two parked accounts at most: the oldest goes, with its profiles' files */
    for (;;) { DIR *d = opendir(store_data_dir()); struct dirent *de; int n = 0; double oldest = 0; char old[12] = "";
      while (d && (de = readdir(d))) { if (strncmp(de->d_name, "profiles-park-", 14) || !strstr(de->d_name, ".json")) continue; n++; char ff[1200]; snprintf(ff, sizeof ff, "%s/%s", store_data_dir(), de->d_name); cJSON *j = store_read_json(ff, NULL); double at = pjn(j, "parkedAt", 0); cJSON_Delete(j);
        if (!old[0] || at < oldest) { oldest = at; snprintf(old, sizeof old, "%.*s", (int)strcspn(de->d_name + 14, "."), de->d_name + 14); } }
      if (d) closedir(d); if (n <= 2 || !old[0]) break;
      char f2[1200]; park_name(old, f2, sizeof f2); unlink(f2); DIR *d2 = opendir(store_data_dir()); char pre[40]; snprintf(pre, sizeof pre, "profile-%s-", old);
      while (d2 && (de = readdir(d2))) if (!strncmp(de->d_name, pre, strlen(pre))) { char ff[1200]; snprintf(ff, sizeof ff, "%s/%s", store_data_dir(), de->d_name); unlink(ff);
        char pid[PROF_ID]; snprintf(pid, sizeof pid, "%.*s", (int)strcspn(de->d_name + strlen(pre), "."), de->d_name + strlen(pre)); person_files_remove(pid); } /* (and their Trakt files) */
      if (d2) closedir(d2); fprintf(stderr, "[profiles] the oldest parked account's profiles let go\n"); } }
  store_root_remove("profiles"); npr = nlive = nall = 0; listHash = 0; pacct[0] = 0;
}
