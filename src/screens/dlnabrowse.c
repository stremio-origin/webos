/* The DLNA browser: an overlay over the page, the size of the screen. Level 0 lists the servers found (plus "Search
   again" and "Add a server by IP"); deeper levels are a server's folders. Up / Down move (held: faster), OK or Right
   opens a folder or plays a file, Left or Back goes up, Back on the server list closes it. A video plays in the app's
   own player (id "dlna:..." keeps it out of the library, Continue Watching and Trakt); Back from the film comes back
   here, in the same folder at the same row. */
#include "screens/dlnabrowse.h"
#include "screens/player.h"
#include "core/app.h"
#include "core/dlna.h"
#include "core/i18n.h"
#include "core/keys.h"
#include "core/hit.h"
#include "core/store.h"
#include "core/stremio.h"
#include "ui/gfx.h"
#include "ui/text.h"
#include "ui/icon.h"
#include "ui/img.h"
#include "ui/osk.h"
#include "ui/widgets.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define DEPTH 24
#define ROWH 84.0f
#define LX 160.0f
#define LW (1920.0f - 2 * 160.0f)
#define LY 250.0f
#define VISROWS 9
typedef struct { int server; char obj[256], title[160]; int sel, top; } Level;
static struct {
  int open; double at, outAt; Level lv[DEPTH]; int depth; /* depth 0: the servers */
  DlnaEntry *ents; int n, loading, failed; unsigned tok; unsigned seen;
  int ipMode; Osk osk; char ip[64];
} B;
static struct { int on, idx; double at, keyAt; } V; /* the picture viewer (below) */

static Level *cur(void) { return &B.lv[B.depth]; }
static int rows(void) { return B.depth == 0 ? dlna_server_count() + 2 : B.n; } /* level 0: the servers, then Search again, Add by IP */
static int entry_kind(const DlnaEntry *e) { /* 0 folder, 1 video, 2 audio, 3 picture, 4 other */
  if (e->container) return 0;
  if (strstr(e->cls, "videoItem") || !strncasecmp(e->mime, "video/", 6)) return 1;
  if (strstr(e->cls, "audioItem") || !strncasecmp(e->mime, "audio/", 6)) return 2;
  if (strstr(e->cls, "imageItem") || !strncasecmp(e->mime, "image/", 6)) return 3;
  return 4;
}
static void on_list(int ok, DlnaEntry *list, int n, void *ud) {
  (void)ud; B.tok = 0; B.loading = 0;
  free(B.ents); B.ents = list; B.n = ok ? n : 0; B.failed = !ok;
  if (cur()->sel >= B.n) cur()->sel = B.n > 0 ? B.n - 1 : 0;
  if (cur()->top > cur()->sel) cur()->top = cur()->sel;
}
static void load_level(void) {
  if (B.tok) { dlna_cancel(B.tok); B.tok = 0; }
  V.on = 0; /* (its folder's list goes) */
  free(B.ents); B.ents = NULL; B.n = 0; B.failed = 0;
  if (B.depth == 0) { B.loading = 0; return; }
  B.loading = 1; B.tok = dlna_browse(cur()->server, cur()->obj, on_list, NULL);
}
static void go_in(int server, const char *obj, const char *title) {
  if (B.depth + 1 >= DEPTH) return;
  B.depth++; Level *l = cur(); memset(l, 0, sizeof *l); l->server = server; snprintf(l->obj, sizeof l->obj, "%s", obj); snprintf(l->title, sizeof l->title, "%s", title);
  load_level();
}
static void go_up(void) {
  if (B.depth == 0) return;
  B.depth--; load_level(); /* (the row it was on is kept in its level) */
}
static void play_entry(const DlnaEntry *e) {
  if (!e->url[0]) { toast(T("This file can’t be played"), 2000, NULL); return; }
  Stream s; memset(&s, 0, sizeof s);
  snprintf(s.url, sizeof s.url, "%s", e->url); snprintf(s.name, sizeof s.name, "%s", e->title); snprintf(s.title, sizeof s.title, "%s", e->title);
  snprintf(s.addon, sizeof s.addon, "DLNA"); s.size = e->size;
  char id[SB_ID]; snprintf(id, sizeof id, "dlna:%.*s", (int)sizeof id - 6, e->id);
  fprintf(stderr, "[dlna] play %s (%s)\n", e->title, e->mime);
  player_next_subs(NULL, NULL, 0); player_next_art(e->title, e->art, e->art, "");
  player_play_at(&s, "movie", id, id, 0);
}
/* ---- the picture viewer: a folder's pictures full screen, fitted whole on black; Left / Right the one before or
   after it in the folder (other kinds skipped), OK or Back back to the list on the picture last shown. Decoded at
   1080 x 1080 cover (a landscape picture 1920 wide at most, a portrait one 1080 high), its neighbours fetched ahead */
#define PIC_W 1080
#define PIC_H 1080
static int pic_step(int from, int d) { for (int i = from + d; i >= 0 && i < B.n; i += d) if (entry_kind(&B.ents[i]) == 3 && B.ents[i].url[0]) return i; return -1; }
static void pic_ahead(void) { for (int d = -1; d <= 1; d += 2) { int j = pic_step(V.idx, d); if (j >= 0) img_prefetch(B.ents[j].url, PIC_W, PIC_H); } }
static void pic_open(int i) {
  if (!B.ents[i].url[0]) { toast(T("This picture can’t be shown"), 2000, NULL); return; }
  V.on = 1; V.idx = i; V.at = V.keyAt = app_now(); pic_ahead(); fprintf(stderr, "[dlna] picture %s (%s)\n", B.ents[i].title, B.ents[i].mime); }
static void pic_close(void) { if (!V.on) return; V.on = 0; Level *l = cur(); l->sel = V.idx;
  if (l->sel < l->top) l->top = l->sel; if (l->sel >= l->top + VISROWS) l->top = l->sel - VISROWS + 1; }
static int pic_key(int k) {
  V.keyAt = app_now();
  if (k == K_LEFT || k == K_RIGHT) { int d = app_mirror_key(k) == K_RIGHT ? 1 : -1, j = pic_step(V.idx, d); if (j >= 0) { V.idx = j; V.at = app_now(); pic_ahead(); } return 1; }
  if (k == K_OK || k == K_BACK || k == K_UP || k == K_DOWN) { pic_close(); return 1; }
  return 1;
}
static void pic_draw(void) {
  gfx_rect(0, 0, SB_W, SB_H, RGBA(0, 0, 0, 255)); hit_shield(0, 0, SB_W, SB_H);
  const DlnaEntry *e = &B.ents[V.idx]; float a = 0; GLuint t = img_get(e->url, PIC_W, PIC_H, &a);
  if (t && a > 0) { float sa = (float)SB_W / SB_H, w = a > sa ? SB_W : SB_H * a, h = a > sa ? SB_W / a : SB_H;
    gfx_image(t, (SB_W - w) / 2, (SB_H - h) / 2, w, h, 0, WHITE_A(255), 0, 0, 1, 1); }
  else if (img_failed(e->url)) text_draw(T("This picture can’t be shown"), SB_W / 2, SB_H / 2 - 20, 30, 600, WHITE_A(210), 0, 0, ALIGN_CENTER);
  else text_draw(T("Loading the picture…"), SB_W / 2, SB_H / 2 - 20, 30, 500, WHITE_A(170), 0, 0, ALIGN_CENTER);
  /* its name, where it sits in the folder and the keys: for a few seconds after a key, then only the picture */
  float since = (float)(app_now() - V.keyAt), op = since < 3 ? 1 : since < 3.5f ? 1 - (since - 3) / 0.5f : 0;
  if (op > 0) { gfx_opacity_push(op); int rtl = app_rtl();
    gfx_rrect_v(0, SB_H - 200, SB_W, 200, 0, BLACK_A(0), BLACK_A(170));
    int pos = 0, tot = 0; for (int i = 0; i < B.n; i++) if (entry_kind(&B.ents[i]) == 3) { tot++; if (i <= V.idx) pos++; }
    char cnt[32]; snprintf(cnt, sizeof cnt, "%d / %d", pos, tot);
    text_draw(e->title, rtl ? SB_W - 80 : 80, SB_H - 120, 30, 600, WHITE_A(240), 0, SB_W - 400, rtl ? ALIGN_RIGHT : ALIGN_LEFT);
    text_draw(cnt, rtl ? 80 : SB_W - 80, SB_H - 116, 26, 500, WHITE_A(170), 0, 0, rtl ? ALIGN_LEFT : ALIGN_RIGHT);
    float hx = rtl ? SB_W - 80 : 80; hx += (rtl ? -1 : 1) * (key_hint(hx, SB_H - 64, K_RIGHT, T("Previous / next"), WHITE_A(190), rtl) + 40);
    key_hint(hx, SB_H - 64, K_BACK, T("Back"), WHITE_A(190), rtl);
    gfx_opacity_pop(); }
}

static void activate(int i) {
  if (B.depth == 0) {
    int ns = dlna_server_count();
    if (i < ns) { const DlnaServer *s = dlna_server(i); go_in(i, "0", s->name); }
    else if (i == ns) { dlna_discover(); toast(T("Looking for servers on your network…"), 1500, NULL); }
    else { B.ipMode = 1; snprintf(B.ip, sizeof B.ip, "%s", store_get("dlnaHost", "")); osk_open(&B.osk); }
    return;
  }
  if (i < 0 || i >= B.n) return;
  const DlnaEntry *e = &B.ents[i]; int k = entry_kind(e);
  if (k == 0) go_in(cur()->server, e->id, e->title);
  else if (k == 3) pic_open(i);
  else play_entry(e);
}
static void move_sel(int d) {
  int n = rows(); if (n <= 0) return; Level *l = cur();
  int j = l->sel + d; if (j < 0) j = 0; if (j >= n) j = n - 1; l->sel = j;
  if (l->sel < l->top) l->top = l->sel; if (l->sel >= l->top + VISROWS) l->top = l->sel - VISROWS + 1;
}
static void close_br(void) { if (!B.open) return; B.open = 0; V.on = 0; B.outAt = app_now(); if (B.tok) { dlna_cancel(B.tok); B.tok = 0; } }
static int key(int k) {
  if (!B.open) { app_overlay = NULL; app_key(k, 1, 0); return 1; }
  if (B.ipMode) {
    if (k == K_BACK) { B.ipMode = 0; osk_close(&B.osk); return 1; }
    int r = osk_key(&B.osk, k, B.ip, sizeof B.ip);
    if (r == 2) { B.ipMode = 0; osk_close(&B.osk); if (B.ip[0]) { dlna_add_manual(B.ip); toast(T("Looking for servers on your network…"), 1500, NULL); } }
    return 1;
  }
  if (V.on) return pic_key(k);
  if (k == K_UP) move_sel(-1);
  else if (k == K_DOWN) move_sel(1);
  else if (k == K_CH_UP) move_sel(-VISROWS);
  else if (k == K_CH_DOWN) move_sel(VISROWS);
  else if (k == K_OK || k == K_RIGHT) activate(cur()->sel);
  else if (k == K_LEFT) go_up();
  else if (k == K_BACK) { if (B.depth > 0) go_up(); else close_br(); }
  return 1;
}
static void tick(float dt) {
  dlna_tick(); if (B.ipMode) osk_tick(&B.osk, dt);
  if (B.depth == 0 && cur()->sel >= rows()) cur()->sel = rows() - 1;
  if (!B.open && app_now() - B.outAt >= 0.3 && app_overlay == &dlnaBrowse) app_overlay = NULL;
}
static void on_row(int a, int b) { (void)b; if (!B.open || B.ipMode || V.on) return; cur()->sel = a; activate(a); }
static void fmt_dur(double s, char *out, size_t cap) { int t = (int)(s + 0.5); if (t >= 3600) snprintf(out, cap, "%d:%02d:%02d", t / 3600, t / 60 % 60, t % 60); else snprintf(out, cap, "%d:%02d", t / 60, t % 60); }
static void draw(void) {
  float op;
  if (B.open) { float k = (float)(app_now() - B.at) / 0.25f; op = k > 1 ? 1 : k; }
  else { float k = (float)(app_now() - B.outAt) / 0.25f; op = k > 1 ? 0 : 1 - k; }
  if (op <= 0.001f) return;
  if (V.on && B.open) { gfx_opacity_push(op); pic_draw(); gfx_opacity_pop(); return; } /* a picture, full screen */
  int rtl = app_rtl(), al = rtl ? ALIGN_RIGHT : ALIGN_LEFT;
  gfx_opacity_push(op);
  gfx_rect(0, 0, SB_W, SB_H, RGBA(12, 11, 17, 246));
  if (B.open) hit_shield(0, 0, SB_W, SB_H);
  float tx = rtl ? LX + LW : LX;
  /* the heading: where we are */
  const char *head = B.depth == 0 ? T("Home network") : cur()->title;
  icon_draw("set_net", rtl ? tx - 56 : tx, 92, 56, ACC2);
  text_draw(head, rtl ? tx - 76 : tx + 76, 96, 44, 700, WHITE_A(255), -0.5f, LW - 90, al);
  { char sub[256];
    if (B.depth == 0) snprintf(sub, sizeof sub, "%s", dlna_searching() ? T("Looking for servers on your network…") : dlna_server_count() ? T("DLNA servers on your network") : T("No servers found yet"));
    else { const DlnaServer *s = dlna_server(cur()->server); char path[200] = ""; for (int i = 1; i < B.depth && strlen(path) < 150; i++) { strncat(path, B.lv[i].title, sizeof path - strlen(path) - 4); strcat(path, " › "); }
      snprintf(sub, sizeof sub, "%s%s%s", s ? s->name : "", path[0] ? " › " : "", path); size_t l = strlen(sub); if (l > 3 && !strcmp(sub + l - 5, " › ")) sub[l - 5] = 0; }
    text_draw(sub, rtl ? tx - 76 : tx + 76, 96 + text_line_height(44) + 4, 24, 500, WHITE_A(150), 0, LW - 90, al); }
  Level *l = cur(); int n = rows();
  if (B.depth > 0 && B.loading) text_draw(T("Loading…"), tx, LY + 20, 28, 500, WHITE_A(170), 0, 0, al);
  else if (B.depth > 0 && B.failed) text_draw(T("The server did not answer. Back to try again"), tx, LY + 20, 28, 500, WHITE_A(200), 0, LW, al);
  else if (B.depth > 0 && !n) text_draw(T("This folder is empty"), tx, LY + 20, 28, 500, WHITE_A(170), 0, 0, al);
  else {
    gfx_clip_push(LX - 20, LY - 10, LW + 40, VISROWS * ROWH + 20);
    for (int i = l->top; i < n && i < l->top + VISROWS; i++) {
      float y = LY + (i - l->top) * ROWH; int f = i == l->sel && !B.ipMode;
      if (B.open) hit_add(LX, y, LW, ROWH - 8, NULL, on_row, i, 0);
      if (f) gfx_rrect(LX - 16, y, LW + 32, ROWH - 8, 18, acc_a(0.9f)); else if (i % 2 == 0) gfx_rrect(LX - 16, y, LW + 32, ROWH - 8, 18, WHITE_A(8));
      uint32_t tc = f ? ACC_FG : WHITE_A(230), sc = f ? col_alpha(ACC_FG, 0.75f) : WHITE_A(140);
      const char *ic, *lb; char right[64] = "", lbb[300];
      if (B.depth == 0) {
        int ns = dlna_server_count();
        if (i < ns) { const DlnaServer *s = dlna_server(i); ic = "set_net"; snprintf(lbb, sizeof lbb, "%s", s->name); lb = lbb; snprintf(right, sizeof right, "%s", s->host); }
        else if (i == ns) { ic = "restart"; lb = T("Search again"); }
        else { ic = "plus"; lb = T("Add a server by IP"); { const char *h = store_get("dlnaHost", ""); if (*h) snprintf(right, sizeof right, "%s", h); } }
      } else {
        const DlnaEntry *e = &B.ents[i]; int k = entry_kind(e);
        ic = k == 0 ? "dlna_folder" : k == 1 ? "dlna_film" : k == 2 ? "dlna_music" : k == 3 ? "dlna_photo" : "info"; lb = e->title;
        if (k == 0 && e->children >= 0) snprintf(right, sizeof right, "%d", e->children);
        else if (e->dur > 0) fmt_dur(e->dur, right, sizeof right);
        else if (e->size > 0) snprintf(right, sizeof right, "%.1f GB", e->size / 1e9);
      }
      float cy = y + (ROWH - 8) / 2;
      icon_draw(ic, rtl ? LX + LW - 40 : LX + 4, cy - 20, 40, f ? ACC_FG : WHITE_A(200));
      float rw = right[0] ? text_width(right, 24, 500, 0) + 20 : 0;
      text_draw(lb, rtl ? LX + LW - 64 : LX + 64, cy - text_line_height(28) / 2.0f, 28, 600, tc, 0, LW - 80 - rw, al);
      if (right[0]) text_draw(right, rtl ? LX : LX + LW, cy - text_line_height(24) / 2.0f, 24, 500, sc, 0, 0, rtl ? ALIGN_LEFT : ALIGN_RIGHT);
    }
    gfx_clip_pop();
    if (n > VISROWS) { float th = VISROWS * ROWH - 8, bh = th * VISROWS / n, by = LY + th * l->top / n; float sx = rtl ? LX - 40 : LX + LW + 30; gfx_rrect(sx, LY, 6, th, 3, WHITE_A(20)); gfx_rrect(sx, by, 6, bh, 3, WHITE_A(120)); }
  }
  /* the keys */
  { float hy = SB_H - 70, hx = rtl ? LX + LW : LX;
    hx += (rtl ? -1 : 1) * (key_hint(hx, hy, K_OK, B.depth == 0 ? T("Open") : T("Open / Play / View"), WHITE_A(190), rtl) + 40);
    key_hint(hx, hy, K_BACK, B.depth == 0 ? T("Close") : T("Back"), WHITE_A(190), rtl); }
  if (B.ipMode) { /* the address: typed with the keyboard under it */
    float bx = SB_W / 2 - 520, by = 300; gfx_rrect(bx - 40, by - 40, 1120, 160 + osk_height() + 40, 28, RGBA(28, 26, 38, 250)); gfx_ring(bx - 40, by - 40, 1120, 160 + osk_height() + 40, 28, 1, WHITE_A(30));
    text_draw(T("Server IP address (e.g. 192.168.1.20)"), bx, by, 28, 600, WHITE_A(220), 0, 1040, ALIGN_LEFT);
    gfx_rrect(bx, by + 50, 1040, 70, 16, WHITE_A(20)); text_draw(B.ip[0] ? B.ip : "_", bx + 24, by + 50 + 35 - text_line_height(30) / 2.0f, 30, 600, WHITE_A(255), 0, 990, ALIGN_LEFT);
    osk_draw(&B.osk, bx, by + 150, 1040); }
  gfx_opacity_pop();
}
Screen dlnaBrowse = { NULL, NULL, key, tick, draw, NULL, NULL, NULL };
void dlnabrowse_show(void) {
  if (!B.open && B.depth == 0) memset(B.lv, 0, sizeof B.lv);
  B.open = 1; B.at = app_now(); B.ipMode = 0;
  app_overlay = &dlnaBrowse;
  if (!dlna_server_count() && !dlna_searching()) dlna_discover();
  if (B.depth > 0 && !B.n && !B.loading) load_level();
}
