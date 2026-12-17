/* Stremio Claude: the profiles of its versions before 1.6 (core/profiles.c then kept a list of numbered profiles in the
   store's "profiles" node, each one's library, notices and kept streams in "profile-<n>-lib" and the like) brought into
   Stremio Origin's profiles once: each becomes a profile of this account (its name, a child's one kept so, its daily
   limit and bedtime), and its library, notices and streams go to that person's own file. A TV that already lost the
   old list (an older start of this version parked it) still keeps the libraries: each gets a profile of its own,
   "Profile <n>", to rename. Logs carry numbers only, never a name. */
#include "core/oldprof.h"
#include "core/profiles.h"
#include "core/store.h"
#include "cJSON.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* before profiles_account_enter: an old list taken out of its way (it would be taken for another account's) */
void oldprof_take(void) {
  cJSON *p = store_root_node("profiles"); cJSON *l = cJSON_GetObjectItemCaseSensitive(p, "list"), *e;
  if (!cJSON_IsArray(l)) return; int old = 0;
  cJSON_ArrayForEach(e, l) if (cJSON_IsNumber(cJSON_GetObjectItemCaseSensitive(e, "id"))) old = 1;
  if (!old) return;
  store_root_set_node("oldProfiles", cJSON_Duplicate(l, 1)); store_root_remove("profiles"); store_flush();
  fprintf(stderr, "[oldprof] the old list of profiles kept aside (%d)\n", cJSON_GetArraySize(l));
}
static const char *const KEYS[] = { "lib", "notifs", "streams", "cwHide", "upHide", "twHide", "twPbDrop" };
#define NKEYS (int)(sizeof KEYS / sizeof KEYS[0])
static int has_data(int n) { char k[64]; for (int i = 0; i < NKEYS; i++) { snprintf(k, sizeof k, "profile-%d-%s", n, KEYS[i]); if (store_root_node(k)) return 1; } return 0; }
/* one old profile: made in the new list, its data moved to its own file */
static void bring(int n, const char *name, int kids, int limit, int bed) {
  char nm[64], id[12]; if (name && *name) profiles_short(name, nm, sizeof nm); else snprintf(nm, sizeof nm, "Perfil %d", n);
  if (!profiles_add(nm, 0x5c1a0000u + (unsigned)n * 2654435761u, n % 20, id, sizeof id)) { fprintf(stderr, "[oldprof] profile %d not made (the list full, or no room)\n", n); return; }
  if (kids) profiles_set_kids(id, 1);
  if (limit > 0) profiles_set_kids_int(id, "Limit", limit);
  if (bed > 0) profiles_set_kids_int(id, "Bed", bed);
  char f[1200]; profiles_file_of(id, f, sizeof f); int bad = 0; cJSON *t = store_read_json(f, &bad); if (!cJSON_IsObject(t)) { cJSON_Delete(t); t = cJSON_CreateObject(); }
  int moved = 0; char k[64];
  for (int i = 0; i < NKEYS; i++) { snprintf(k, sizeof k, "profile-%d-%s", n, KEYS[i]); cJSON *v = store_root_node(k); if (!v) continue;
    cJSON_DeleteItemFromObjectCaseSensitive(t, KEYS[i]); cJSON_AddItemToObject(t, KEYS[i], cJSON_Duplicate(v, 1)); moved++; }
  if (moved && store_write_json(f, t)) for (int i = 0; i < NKEYS; i++) { snprintf(k, sizeof k, "profile-%d-%s", n, KEYS[i]); store_root_remove(k); }
  cJSON_Delete(t);
  fprintf(stderr, "[oldprof] profile %d brought over (%s, %d of its own kept)\n", n, kids ? "a child's" : "an adult's", moved);
}
/* after profiles_account_enter (the account's list there): what was kept aside, and libraries no list names */
void oldprof_bring(void) {
  if (!profiles_on()) return;
  int done[64] = { 0 };
  cJSON *l = store_root_node("oldProfiles"), *e;
  if (cJSON_IsArray(l)) { cJSON_ArrayForEach(e, l) { const cJSON *id = cJSON_GetObjectItemCaseSensitive(e, "id"); if (!cJSON_IsNumber(id)) continue; int n = (int)id->valuedouble; if (n <= 1 || n >= 64) continue; /* (1: the default one, the account's main) */
      const cJSON *nm = cJSON_GetObjectItemCaseSensitive(e, "name"), *k = cJSON_GetObjectItemCaseSensitive(e, "kids"), *li = cJSON_GetObjectItemCaseSensitive(e, "limit"), *bd = cJSON_GetObjectItemCaseSensitive(e, "bed");
      bring(n, cJSON_IsString(nm) ? nm->valuestring : NULL, cJSON_IsTrue(k) || (cJSON_IsNumber(k) && k->valuedouble != 0), cJSON_IsNumber(li) ? (int)li->valuedouble : 0, cJSON_IsNumber(bd) ? (int)bd->valuedouble : 0); done[n] = 1; }
    store_root_remove("oldProfiles"); store_flush(); }
  for (int n = 2; n < 64; n++) if (!done[n] && has_data(n)) bring(n, NULL, 0, 0, 0); /* (its list lost: the library kept, under a name to change) */
  store_flush();
}
