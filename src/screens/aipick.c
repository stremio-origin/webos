/* Mood (Discover > Mood): the same Discover, asked in a mood — "short & intense", "mind-bending", "cozy & funny",
   and the rest — by the AI, from the Library and the taste marks; its titles as posters, each with the one line that
   says why. The moods are chips at the top: 1-click, no typing (the phone has the free-text box). Nothing is asked
   unless a mood is picked, and nothing at all without a key (Settings > Keys). */
#include "screens/aipick.h"
#include "core/keys.h"
#include "core/i18n.h"
#include "core/ai.h"
#include "core/taste.h"
#include "ui/gfx.h"
#include "ui/text.h"
#include "ui/widgets.h"
#include "ui/img.h"
#include "ui/sound.h"
#include "core/hit.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define COLS 6
#define CHIP_H 52.0f
#define ROWH (CARD_H + 64.0f)
static struct {
  int mood, idx, loading, empty, gen, zone; /* zone: 0 the posters, 1 the chips */
  unsigned tok;
  AiPickList picks;
  char err[160];
  Tween gridY;
  Timer1 fade;
  Nudge nudge;
  float chipX[AI_MOOD_N], chipW[AI_MOOD_N], chipY;
} A;

static const Item *focused(void) { return A.idx < A.picks.n ? &A.picks.picks[A.idx].item : NULL; }

static void on_picks(int ok, const AiPickList *l, void *ud) {
  if ((unsigned)(uintptr_t)ud != (unsigned)A.gen) return;
  A.loading = 0; A.tok = 0;
  if (ok && l) { A.picks = *l; A.empty = l->n == 0; }
  else { A.picks.n = 0; A.empty = 1; snprintf(A.err, sizeof A.err, "%s", l && l->err[0] ? l->err : T("AI request failed")); }
  A.idx = 0; timer_start(&A.fade, 0.3f);
}

/* the mood asked: the posters come back with it */
static void ask(int mood) {
  if (mood < 0 || mood >= AI_MOOD_N) return;
  A.mood = mood; A.loading = 1; A.empty = 0; A.picks.n = 0; A.err[0] = 0; A.gen++;
  if (A.tok) { ai_cancel(A.tok); A.tok = 0; }
  if (!ai_enabled()) { A.loading = 0; A.empty = 1; snprintf(A.err, sizeof A.err, "%s", T("Add an AI key in Settings")); return; }
  A.tok = ai_discover(ai_mood_prompt(mood), on_picks, (void *)(uintptr_t)A.gen);
}

static void open_it(const Item *it) { if (!it || !it->id[0]) return; DetailParams p; memset(&p, 0, sizeof p); p.it = *it; app_go(SCR_DETAIL, &p, 0); }

static void leave(void) { if (A.tok) { ai_cancel(A.tok); A.tok = 0; } A.gen++; }
static void enter(const void *pp) {
  const AiPickParams *ap = pp;
  bg_clear(); if (A.tok) { ai_cancel(A.tok); A.tok = 0; } A.gen++; A.idx = 0; A.zone = ap && ap->mood >= 0 ? 0 : 1; A.picks.n = 0; A.loading = 0; A.empty = 0; A.mood = -1; A.err[0] = 0;
  tween_set(&A.gridY, 0);
  if (ap && ap->mood >= 0) ask(ap->mood); else { A.mood = 0; timer_start(&A.fade, 0.2f); }
}

static int key(int k) {
  if (k == K_BACK) return 0;
  if (A.zone == 1) {
    if (k == K_LEFT) { if (A.mood > 0) { A.mood--; sound_focus(); } else nudge_start(&A.nudge, k); }
    else if (k == K_RIGHT) { if (A.mood + 1 < AI_MOOD_N) { A.mood++; sound_focus(); } else nudge_start(&A.nudge, k); }
    else if (k == K_DOWN) { if (A.picks.n) { A.zone = 0; A.idx = 0; sound_focus(); } else nudge_start(&A.nudge, k); }
    else if (k == K_OK) { if (A.mood >= 0) { ask(A.mood); A.zone = 0; } }
    return 1;
  }
  int i0 = A.idx;
  if (k == K_RIGHT) { if (A.idx + 1 < A.picks.n) A.idx++; else nudge_start(&A.nudge, k); }
  else if (k == K_LEFT) { if (A.idx > 0) A.idx--; else nudge_start(&A.nudge, k); }
  else if (k == K_DOWN) { int n = A.idx + COLS; if (n < A.picks.n) A.idx = n; else nudge_start(&A.nudge, k); }
  else if (k == K_UP) { int n = A.idx - COLS; if (n >= 0) A.idx = n; else { A.zone = 1; A.mood = A.mood >= 0 ? A.mood : 0; sound_focus(); } }
  else if (k == K_OK) { open_it(focused()); return 1; }
  if (A.idx != i0) sound_focus();
  return 1;
}

static void tick(float dt) {
  timer_tick(&A.fade, dt); tween_tick(&A.gridY, dt); nudge_tick(&A.nudge, dt);
  int row = A.idx / COLS; float y = row > 1 ? (row - 1) * ROWH : 0; tween_to(&A.gridY, -y, 0.3f, EASE_OUT);
}

static int origin(float *x, float *y) {
  if (A.zone == 1) { int m = A.mood >= 0 ? A.mood : 0; *x = A.chipX[m] + A.chipW[m] / 2; *y = 120 + A.chipY + CHIP_H / 2; return 1; }
  if (A.idx >= A.picks.n) return 0;
  int row = A.idx / COLS, rtl = app_rtl(); float cx = 48 + 14 + (A.idx % COLS) * (CARD_W + CARD_GAP); if (rtl) cx = SB_W - cx - CARD_W;
  *x = cx + CARD_W / 2; *y = 120 + 176 + A.gridY.v + 16 + row * ROWH + CARD_H / 2; return 1;
}

static void chip_focus(int i, int b) { (void)b; if (i < 0 || i >= AI_MOOD_N) return; A.zone = 1; A.mood = i; sound_focus(); }
static void card_focus(int i, int b) { (void)b; if (i < 0 || i >= A.picks.n) return; A.zone = 0; A.idx = i; }

static void draw(void) {
  int rtl = app_rtl();
  text_draw(T("Mood"), rtl ? SB_W - 48 : 48, 120, 44, 800, WHITE_A(255), -0.8f, SB_W - 96, rtl ? ALIGN_RIGHT : ALIGN_LEFT);
  text_draw(A.mood >= 0 ? ai_mood_label(A.mood) : T("Pick a mood: the AI finds films and shows from your taste"), rtl ? SB_W - 48 : 48, 120 + 58, 24, 600, WHITE_A(180), 0, SB_W - 96, rtl ? ALIGN_RIGHT : ALIGN_LEFT);
  if (!ai_enabled()) { text_draw(T("Add an AI key in Settings"), rtl ? SB_W - 48 : 48, 120 + 104, 26, 500, WHITE_A(150), 0, SB_W - 96, rtl ? ALIGN_RIGHT : ALIGN_LEFT); return; }
  /* the moods: one row of chips, the one asked lit */
  float tot = 0, w[AI_MOOD_N];
  for (int i = 0; i < AI_MOOD_N; i++) { w[i] = text_width(ai_mood_label(i), 22, 700, 0) + 44; tot += w[i] + (i ? 12 : 0); }
  float x = SB_W / 2 - tot / 2, cy = 120 + 112;
  A.chipY = 112;
  for (int i = 0; i < AI_MOOD_N; i++) {
    int on = i == A.mood, foc = A.zone == 1 && on;
    A.chipX[i] = x; A.chipW[i] = w[i];
    gfx_rrect(x, cy, w[i], CHIP_H, CHIP_H / 2, on ? col_alpha(ACC2, foc ? 0.95f : 0.75f) : WHITE_A(foc ? 26 : 14));
    gfx_ring(x, cy, w[i], CHIP_H, CHIP_H / 2, 1.2f, on ? col_alpha(ACC2, 0.9f) : WHITE_A(34));
    text_draw(ai_mood_label(i), x + w[i] / 2, cy + (CHIP_H - text_line_height(22)) / 2, 22, 700, on ? ACC_FG : WHITE_A(220), 0, w[i] - 16, ALIGN_CENTER);
    hit_add(x, cy, w[i], CHIP_H, chip_focus, NULL, i, 0);
    x += w[i] + 12;
  }
  float top = 120 + 176 + 34;
  /* the answer: what it is doing, or the posters with their reasons */
  if (A.loading) {
    text_draw(T("Asking the AI\u2026"), SB_W / 2, top + 60, 26, 500, WHITE_A(170), 0, 0, ALIGN_CENTER);
    return;
  }
  if (A.empty) {
    text_draw(A.err[0] ? A.err : T("Nothing found."), SB_W / 2, top + 60, 26, 500, WHITE_A(175), 0, SB_W - 200, ALIGN_CENTER);
    return;
  }
  gfx_clip_push(34, top - 28, SB_W - 34, SB_H - top + 28);
  float fa = A.fade.on ? 1 - powf(1 - timer_x(&A.fade), 2) : 1; gfx_opacity_push(fa);
  gfx_offset_push(nudge_x(&A.nudge), nudge_y(&A.nudge) + top + A.gridY.v);
  int fi = A.zone == 0 && A.idx < A.picks.n ? A.idx : -1;
  for (int pass = 0; pass < 2; pass++) for (int i = 0; i < A.picks.n; i++) {
    if ((i == fi) != pass) continue;
    int row = i / COLS; float y = 16 + row * ROWH; if (y + A.gridY.v > SB_H - top || y + CARD_H + A.gridY.v < 0) continue;
    float cx = 48 + 14 + (i % COLS) * (CARD_W + CARD_GAP); if (rtl) cx = SB_W - cx - CARD_W;
    if (i == fi) { gfx_rrect(cx - 4, y - 4, CARD_W + 8, CARD_H + 8, CARD_R + 4, WHITE_A(20)); gfx_ring(cx - 4, y - 4, CARD_W + 8, CARD_H + 8, CARD_R + 4, 2.5f, col_alpha(ACC2, 0.95f)); }
    card_draw(&A.picks.picks[i].item, cx, y, 0, 1, abs(row - A.idx / COLS) <= 2);
    if (A.picks.picks[i].reason[0]) text_draw_wrapped(A.picks.picks[i].reason, cx + 2, y + CARD_H + 10, CARD_W - 4, 2, 19, 500, WHITE_A(165), 0, ALIGN_LEFT, 26);
    hit_add(cx, y, CARD_W, CARD_H, card_focus, NULL, i, 0);
  }
  gfx_offset_pop(); gfx_opacity_pop(); gfx_clip_pop();
  if (A.zone == 0 && A.picks.n < 10) { /* the AI's word: not gospel */
    (void)0;
  }
}

Screen aiScreen = { enter, leave, key, tick, draw, focused, open_it, NULL, origin };

/* ---- the recap card: "Previously on..." over a title page, only when asked ---- */
static struct { int open, loading; char title[160], text[2048]; unsigned gen, tok; Timer1 in; } RT;
static Screen rtScreen;
static void rt_finish(void) { RT.open = 0; RT.gen++; if (RT.tok) { ai_cancel(RT.tok); RT.tok = 0; } if (app_overlay == &rtScreen) app_overlay = NULL; }
static int rt_key(int k) { (void)k; rt_finish(); return 1; }
static void rt_reply(int ok, const char *text, void *ud) {
  if ((unsigned)(uintptr_t)ud != RT.gen || !RT.open) return;
  RT.loading = 0;
  snprintf(RT.text, sizeof RT.text, "%s", (!ok && (!text || !*text)) ? T("AI request failed") : (text ? text : ""));
}
static void rt_tick(float dt) { if (RT.open) timer_tick(&RT.in, dt); }
static void rt_draw(void) {
  if (!RT.open) return;
  float a = RT.in.on ? 1 - powf(1 - timer_x(&RT.in), 2) : 1;
  gfx_opacity_push(a);
  gfx_rect(0, 0, SB_W, SB_H, BLACK_A(120));
  float w = 980, h = 620, x = SB_W / 2 - w / 2, y = SB_H / 2 - h / 2;
  gfx_shadow(x, y + 26, w, h, 30, 70, BLACK_A(150));
  gfx_rrect(x, y, w, h, 30, RGB(0x16, 0x14, 0x1e)); gfx_ring(x, y, w, h, 30, 1, WHITE_A(30));
  text_draw(T("Previously on"), x + 44, y + 38, 22, 800, ACC2, 1.2f, w - 88, ALIGN_LEFT);
  text_draw(RT.title, x + 44, y + 70, 36, 800, WHITE_A(250), -0.5f, w - 88, ALIGN_LEFT);
  if (RT.loading) { text_draw(T("Asking the AI\u2026"), x + 44, y + 150, 24, 500, WHITE_A(170), 0, w - 88, ALIGN_LEFT); }
  else {
    /* as large as the card holds, so a long recap never runs under the foot line */
    float tw = w - 88, room = h - 192; int fs = 26, lh = 38, nl = text_wrap_count(RT.text, tw, 40, fs, 500, 0);
    if (nl * lh > room) { fs = 23; lh = 34; nl = text_wrap_count(RT.text, tw, 40, fs, 500, 0); }
    if (nl * lh > room) { fs = 20; lh = 30; nl = text_wrap_count(RT.text, tw, 40, fs, 500, 0); }
    int maxL = (int)(room / lh); if (maxL < 2) maxL = 2;
    text_draw_wrapped(RT.text, x + 44, y + 136, tw, maxL, fs, 500, WHITE_A(232), 0, ALIGN_LEFT, lh);
  }
  text_draw(T("Spoiler-free: only what you have already seen"), x + 44, y + h - 42, 18, 500, WHITE_A(110), 0, w - 200, ALIGN_LEFT);
  text_draw(T("Back to close"), x + w - 44, y + h - 42, 18, 600, WHITE_A(140), 0, 0, ALIGN_RIGHT);
  gfx_opacity_pop();
  hit_shield(0, 0, SB_W, SB_H);
}
static Screen rtScreen = { NULL, NULL, rt_key, rt_tick, rt_draw, NULL, NULL, NULL };

void aipick_recap_show(const char *title, const char *id, int sn, int ep) {
  if (!RT.open) { RT.open = 1; RT.loading = 1; RT.text[0] = 0; RT.gen++; timer_start(&RT.in, 0.24f); app_overlay = &rtScreen; }
  if (sn > 0 && ep > 0) snprintf(RT.title, sizeof RT.title, "%s  \xc2\xb7  S%d E%d", title ? title : "", sn, ep); /* (a film: its name alone, never "S0 E0") */
  else snprintf(RT.title, sizeof RT.title, "%s", title ? title : "");
  if (RT.tok) { ai_cancel(RT.tok); RT.tok = 0; }
  RT.loading = 1; RT.text[0] = 0; RT.gen++;
  RT.tok = ai_recap(title, id, sn, ep, rt_reply, (void *)(uintptr_t)RT.gen);
}
