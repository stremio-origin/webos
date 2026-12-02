/* Leaving the app asks first. Back pressed again and again on the first page brought "Press again to
   exit" and then closed the app with no question (a fast hand did it by mistake). Now a card in the look of the others
   asks: Exit or Cancel, the focus on Cancel; Back is Cancel, so no run of Back presses ever closes it. Left / Right
   move between the buttons, OK presses the lit one. */
#include "screens/exitcard.h"
#include "core/app.h"
#include "core/i18n.h"
#include "core/keys.h"
#include "core/hit.h"
#include "ui/gfx.h"
#include "ui/text.h"
#include "ui/glass.h"
#include "ui/sound.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

static struct { int open, sel; double at, outAt; } C; static SGlass glass; /* sel: 0 Exit, 1 Cancel */
#define CW 900.0f
#define CH 300.0f
#define BW 300.0f
#define BH 72.0f
static void close_card(void) { if (!C.open) return; C.open = 0; C.outAt = app_now(); }
static void choose(int i) {
  if (!C.open) return;
  close_card();
  if (i == 0) { fprintf(stderr, "[exit] the viewer chose to leave\n"); app_quit(); }
}
static int key(int k) {
  if (!C.open) { app_overlay = NULL; app_key(app_mirror_key(k), 1, 0); return 1; } /* on its way out: the key is the page's */
  if (k == K_LEFT || k == K_RIGHT || k == K_UP || k == K_DOWN) { C.sel = !C.sel; sound_play(SND_FOCUS); return 1; }
  if (k == K_OK) { choose(C.sel); return 1; }
  if (k == K_BACK) { choose(1); return 1; }
  return 1;
}
static void tick(float dt) {
  sglass_tick(&glass, dt);
  if (!C.open && app_now() - C.outAt >= 0.32 && app_overlay == &exitCard) app_overlay = NULL;
}
static void on_btn(int a, int b) { (void)b; choose(a); }
static void on_shield(int a, int b) { (void)a; (void)b; }
static float ease_q(float x) { return x <= 0 ? 0 : x >= 1 ? 1 : 1 - powf(1 - x, 4); }
static void draw(void) {
  float op, dy, sc;
  if (C.open) { float k = ease_q((float)(app_now() - C.at) / 0.3f); op = k; dy = 18 * (1 - k); sc = 0.97f + 0.03f * k; }
  else { float t = (float)(app_now() - C.outAt), k = ease_q(t / 0.22f), o = t / 0.18f; o = o > 1 ? 1 : o; op = 1 - (o < 0.5f ? 2 * o * o : 1 - powf(-2 * o + 2, 2) / 2); dy = 14 * k; sc = 1 - 0.03f * k; }
  if (op <= 0.001f) return;
  int rtl = app_rtl();
  float x = SB_W / 2 - CW / 2, y = SB_H / 2 - CH / 2, P = 56, cx = SB_W / 2;
  if (C.open) { hit_shield(0, 0, SB_W, SB_H); hit_act(x, y, CW, CH, on_shield, 0, 0); }
  gfx_opacity_push(op);
  gfx_rect(0, 0, SB_W, SB_H, BLACK_A(110)); /* the page behind, dimmed */
  gfx_offset_push(0, dy); gfx_scale_push(sc, sc, cx, y + CH / 2);
  if (glass.ok && glass.a.v >= 0.999f) gfx_shadow_under(x, y + 30, CW, CH, 32, 80, BLACK_A(150), x, y, CW, CH, 32); else gfx_shadow(x, y + 30, CW, CH, 32, 80, BLACK_A(150));
  sglass_draw(&glass, x, y, CW, CH, 32); gfx_ring(x, y, CW, CH, 32, 1, WHITE_A(22));
  text_draw(T("Exit the app?"), cx, y + P, 40, 700, WHITE_A(255), -0.5f, CW - 2 * P, ALIGN_CENTER);
  { const char *lb[2] = { T("Exit"), T("Cancel") }; float by = y + CH - P - BH, gap = 24, total = 2 * BW + gap, bx0 = cx - total / 2;
    for (int i = 0; i < 2; i++) {
      int vis = rtl ? 1 - i : i; float bx = bx0 + vis * (BW + gap); int f = C.sel == i;
      if (C.open) hit_act(bx, by, BW, BH, on_btn, i, 0);
      if (f) { gfx_rrect(bx, by, BW, BH, BH / 2, acc_a(0.95f)); gfx_ring(bx, by, BW, BH, BH / 2, 2, WHITE_A(120)); }
      else { gfx_rrect(bx, by, BW, BH, BH / 2, WHITE_A(26)); gfx_ring(bx, by, BW, BH, BH / 2, 1, WHITE_A(40)); }
      text_draw(lb[i], bx + BW / 2, by + BH / 2 - text_line_height(26) / 2.0f, 26, 600, f ? ACC_FG : WHITE_A(220), 0, BW - 30, ALIGN_CENTER); } }
  gfx_scale_pop(); gfx_offset_pop(); gfx_opacity_pop();
}
Screen exitCard = { NULL, NULL, key, tick, draw, NULL, NULL, NULL };
int exitcard_open(void) { return C.open; }
void exitcard_show(void) {
  if (C.open) return;
  if (app_overlay && app_overlay != &exitCard) return; /* another card is up: Back is its own */
  C.sel = 1; C.at = app_now(); C.open = 1; /* (the focus on Cancel) */
  sglass_bake(&glass, SB_W / 2 - CW / 2, SB_H / 2 - CH / 2, CW, CH);
  app_overlay = &exitCard;
}
