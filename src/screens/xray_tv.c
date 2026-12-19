/* X-Ray 2.5 TV Hub overlay (webOS, player mode 8). Extracted from screens/player.c. */
#include "screens/xray_tv.h"
#include "core/ai.h"
#include "core/app.h"
#include "core/credits.h"
#include "core/i18n.h"
#include "core/keys.h"
#include "core/anim.h"
#include "core/store.h"
#include "core/tmdb.h"
#include "core/video.h"
#include "ui/gfx.h"
#include "ui/glass.h"
#include "ui/icon.h"
#include "ui/img.h"
#include "ui/osk.h"
#include "ui/text.h"
#include "ui/widgets.h"
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static XrayTvHost H;

static struct {
  Tween a, x, tabX;
  int idx, n, tab, zone;
  int personOn, personTid, workIdx, workN, confirm, confirmBtn;
  char pName[96], pRole[96], pImg[300];
  struct { char text[2048]; int mode, on, busy, failed; unsigned tok, sess; } ai;
} XR;

typedef struct { char src[200], up[200]; unsigned lg; } XrUpper;
static const char *xr_upper(XrUpper *u, const char *s) {
  unsigned g = i18n_gen();
  if (u->lg != g || strcmp(u->src, s)) {
    u->lg = g;
    snprintf(u->src, sizeof u->src, "%s", s);
    snprintf(u->up, sizeof u->up, "%s", s);
    text_upper(u->up, sizeof u->up);
  }
  return u->up;
}

static struct {
  float x, y, w, h, cx, cy, cr, bx, by, bw, bh;
  float tabX[5], tabW[5], tabY, tabH;
  float cardX[32], chipY[32], chipW[32], cardY, cardW, cardH;
  float follX[3], follW[3], follY, follH; int follMode[3], nfoll;
  float okX, okY, okW, okH, cnX, cnY, cnW, cnH;
  int n, ntab;
} XRZ;
static int xrFollIdx;

static char xrCNames[12][96], xrCRoles[12][96], xrCImgs[12][300];
static int xrCKinds[12], xrCTids[12];
static double xrSTimes[32];
static char xrSNames[32][96];
static int xrSKinds[32], xrSN, xrSCur;
static Osk xrOsk;
static int xrQuoteOn;
static char xrQuoteQ[64];
static unsigned xrJumpTok;

static int xr_in_box(float x, float y, float bx, float by, float bw, float bh) {
  return x >= bx && x <= bx + bw && y >= by && y <= by + bh;
}

static float clock_ph(double p) { return (float)(fmod(app_now(), p) / p); }

static void xr_fmt_time(double t, char *out, size_t cap) {
  int s = (int)(t < 0 ? 0 : t);
  if (s >= 3600) snprintf(out, cap, "%d:%02d:%02d", s / 3600, (s / 60) % 60, s % 60);
  else snprintf(out, cap, "%d:%02d", s / 60, s % 60);
}

static const char *xr_playing_tag(void) {
  static char now[32];
  static unsigned lg;
  if (lg != i18n_gen()) {
    lg = i18n_gen();
    snprintf(now, sizeof now, "%s", T("Playing"));
    text_upper(now, sizeof now);
  }
  return now;
}

static uint32_t pg_col(int lvl) {
  if (!strcmp(store_get("pgColors", "severity"), "accent")) return lvl > 0 ? ACC2 : WHITE_A(120);
  switch (lvl) {
    case PG_SEVERE: return RGB(0xf8, 0x71, 0x71);
    case PG_MODERATE: return RGB(0xfb, 0x92, 0x3c);
    case PG_MILD: return RGB(0xf5, 0xc5, 0x42);
    default: return RGB(0x6e, 0xe7, 0xb7);
  }
}

static void pg_meter(float x, float y, float w, int lvl, float score, uint32_t col) {
  const char *m = store_get("pgMeter", "segments");
  if (!strcmp(m, "dots")) { for (int d = 0; d < 4; d++) gfx_circle(x + 7 + d * 18, y + 4, 5, d < lvl ? col : WHITE_A(42)); return; }
  if (!strcmp(m, "bar")) { gfx_rrect(x, y, w, 8, 4, WHITE_A(38)); float f = score / 10.0f; if (f > 0.02f) gfx_rrect(x, y, w * f, 8, 4, col); return; }
  float seg = (w - 3 * 6) / 4.0f;
  for (int d = 0; d < 4; d++) gfx_rrect(x + d * (seg + 6), y, seg, 8, 4, d < lvl ? col : WHITE_A(38));
}

static void xray_initials_tv(const char *name, char *out, size_t cap) {
  out[0] = 0;
  if (!name || !*name) return;
  const char *p = name;
  while (*p == ' ') p++;
  size_t o = 0;
  if (*p && o + 1 < cap) out[o++] = (char)((*p >= 'a' && *p <= 'z') ? *p - 32 : *p);
  const char *sp = strrchr(p, ' ');
  if (sp && sp[1] && o + 1 < cap) out[o++] = (char)((sp[1] >= 'a' && sp[1] <= 'z') ? sp[1] - 32 : sp[1]);
  out[o] = 0;
}

typedef struct { unsigned tok; char type[16], name[128], year[8], poster[240]; int tmdbId; } XrJumpReq;

static void on_xray_jump_imdb(const char *imdbId, void *ud) {
  XrJumpReq *r = ud;
  if (!r) return;
  if (r->tok == xrJumpTok && H.is_open && H.is_open()) {
    char idBuf[48];
    if (imdbId && imdbId[0]) snprintf(idBuf, sizeof idBuf, "%s", imdbId);
    else if (r->tmdbId > 0) snprintf(idBuf, sizeof idBuf, "tmdb:%d", r->tmdbId);
    else { toast(T("Title details unavailable"), 2200, NULL); free(r); return; }
    XR.personOn = 0; XR.confirm = 0; tween_set(&XR.a, 0);
    if (H.jump_title) H.jump_title(r->type, idBuf, r->name, r->poster);
  }
  free(r);
}

static void xray_open_work(void) {
  const CreditPerson *cp = NULL;
  if (credits_person_info(XR.personTid, &cp) != 1 || !cp || XR.workIdx < 0 || XR.workIdx >= cp->nworks) return;
  const PersonWork *wk = &cp->works[XR.workIdx];
  if (wk->tmdbId <= 0) { toast(T("Title details unavailable"), 2000, NULL); return; }
  XrJumpReq *r = calloc(1, sizeof *r);
  if (!r) return;
  r->tok = ++xrJumpTok;
  snprintf(r->type, sizeof r->type, "%s", wk->isSeries ? "series" : "movie");
  snprintf(r->name, sizeof r->name, "%s", wk->title);
  snprintf(r->year, sizeof r->year, "%s", wk->year);
  snprintf(r->poster, sizeof r->poster, "%s", wk->poster);
  r->tmdbId = wk->tmdbId;
  XR.confirm = 0;
  toast(T1("Opening {title}\xe2\x80\xa6", "title", wk->title), 1800, NULL);
  credits_title_imdb(wk->tmdbId, wk->isSeries, on_xray_jump_imdb, r);
}

static void ai_reply(int ok, const char *text, void *ud) {
  if (!H.is_open || !H.is_open() || (unsigned)(uintptr_t)ud != XR.ai.sess) return;
  XR.ai.busy = 0; XR.ai.on = 1; XR.ai.failed = !ok;
  snprintf(XR.ai.text, sizeof XR.ai.text, "%s", (!ok && (!text || !*text)) ? T("AI request failed") : (text ? text : ""));
}

static void ai_ask(int mode) {
  if (mode < 0 || mode >= AI_XR_N) mode = 0;
  if (!ai_enabled()) {
    XR.ai.mode = mode; XR.ai.busy = 0; XR.ai.on = 1; XR.ai.failed = 1;
    snprintf(XR.ai.text, sizeof XR.ai.text, "%s", T("Add an AI key in Settings"));
    return;
  }
  if (XR.ai.on && !XR.ai.failed && XR.ai.mode == mode && XR.ai.text[0]) return;
  if (XR.ai.tok) { ai_cancel(XR.ai.tok); XR.ai.tok = 0; }
  XR.ai.mode = mode; XR.ai.on = 0; XR.ai.busy = 1; XR.ai.failed = 0; XR.ai.text[0] = 0; XR.ai.sess++;
  const char *type = "", *id = "", *vid = "", *name = "", *year = "", *epTitle = "", *genre = "";
  int season = 0, episode = 0; double duration = 0; const cJSON *meta = NULL, *videos = NULL;
  if (H.meta_info) H.meta_info(&type, &id, &vid, &name, &year, &epTitle, &season, &episode, &genre, &duration, &meta, &videos);
  XR.ai.tok = ai_xray(name, type, id, season, episode, (int)(video_time() / 60), mode, ai_reply, (void *)(uintptr_t)XR.ai.sess);
}

static void xray_open_actor(int idx) {
  if (idx < 0 || idx >= XR.n || idx >= 12) return;
  XR.personOn = 1; XR.personTid = xrCTids[idx]; XR.workIdx = 0; XR.confirm = 0; XR.confirmBtn = 0; XR.zone = 0;
  tween_set(&XR.x, 0);
  snprintf(XR.pName, sizeof XR.pName, "%s", xrCNames[idx]);
  snprintf(XR.pRole, sizeof XR.pRole, "%s", xrCRoles[idx]);
  snprintf(XR.pImg, sizeof XR.pImg, "%s", xrCImgs[idx]);
}

static void xray_jump_scene(int idx) {
  if (idx < 0 || idx >= xrSN) return;
  double to = xrSTimes[idx];
  if (H.seek_to) H.seek_to(to);
  char ft[24], msg[140];
  xr_fmt_time(to, ft, sizeof ft);
  snprintf(msg, sizeof msg, "%s  \xc2\xb7  %s", xrSNames[idx], ft);
  toast(msg, 2000, NULL);
  xray_tv_close();
}

void xray_tv_bind(const XrayTvHost *host) { if (host) H = *host; }

void xray_tv_open(void) {
  XR.idx = 0; XR.tab = 0; XR.zone = 0; XR.personOn = 0; XR.personTid = 0;
  XR.workIdx = 0; XR.confirm = 0; XR.confirmBtn = 0;
  xrQuoteOn = 0; xrQuoteQ[0] = 0;
  tween_set(&XR.x, 0); tween_set(&XR.tabX, 0); tween_to(&XR.a, 1, .28f, EASE_OUT);
  if (H.on_open) H.on_open();
}

void xray_tv_close(void) {
  XR.personOn = 0; XR.confirm = 0; xrQuoteOn = 0;
  tween_to(&XR.a, 0, .20f, EASE_CSS_EASE);
  if (H.on_close) H.on_close();
}

void xray_tv_hide_instant(void) {
  XR.personOn = 0; XR.confirm = 0; xrQuoteOn = 0;
  tween_set(&XR.a, 0);
}

void xray_tv_reset(void) {
  xrJumpTok++;
  if (XR.ai.tok) ai_cancel(XR.ai.tok);
  XR.ai.text[0] = 0; XR.ai.mode = 0; XR.ai.on = 0; XR.ai.busy = 0; XR.ai.failed = 0; XR.ai.tok = 0; XR.ai.sess++;
  XR.personOn = 0; XR.confirm = 0; xrQuoteOn = 0; xrQuoteQ[0] = 0; xrFollIdx = 0;
  tween_set(&XR.a, 0); tween_set(&XR.x, 0); tween_set(&XR.tabX, 0);
}

void xray_tv_tick(float dt) {
  tween_tick(&XR.a, dt);
  tween_tick(&XR.x, dt);
  tween_tick(&XR.tabX, dt);
}

void xray_tv_key(int k) {
  if (xrQuoteOn) {
    int r = osk_key(&xrOsk, k, xrQuoteQ, sizeof xrQuoteQ);
    if (r == 2 || r == 3 || k == K_BACK) { xrQuoteOn = 0; XR.idx = 0; XR.zone = 0; tween_set(&XR.x, 0); }
    return;
  }
  if (XR.tab == 1 && k == K_YELLOW && H.has_subs && H.has_subs()) {
    xrQuoteOn = 1; osk_open(&xrOsk);
    return;
  }
  if (XR.personOn) {
    if (XR.confirm) {
      if (k == K_BACK) { XR.confirm = 0; return; }
      if (k == K_LEFT || k == K_RIGHT) { XR.confirmBtn = 1 - XR.confirmBtn; return; }
      if (k == K_OK) { if (XR.confirmBtn == 0) xray_open_work(); else XR.confirm = 0; return; }
      return;
    }
    if (k == K_BACK || k == K_UP) { XR.personOn = 0; tween_set(&XR.x, 0); return; }
    if (k == K_LEFT) { if (XR.workIdx > 0) XR.workIdx--; else if (H.nudge) H.nudge(k); return; }
    if (k == K_RIGHT) { if (XR.workIdx + 1 < XR.workN) XR.workIdx++; else if (H.nudge) H.nudge(k); return; }
    if (k == K_OK) { if (XR.workN > 0) { XR.confirm = 1; XR.confirmBtn = 0; } else { XR.personOn = 0; tween_set(&XR.x, 0); } return; }
    return;
  }
  if (k == K_BACK) { xray_tv_close(); return; }
  if (XR.zone == 1) {
    if (k == K_LEFT) { if (XR.tab > 0) { XR.tab--; XR.idx = 0; tween_set(&XR.x, 0); } else if (H.nudge) H.nudge(k); }
    else if (k == K_RIGHT) { if (XR.tab < 4) { XR.tab++; XR.idx = 0; tween_set(&XR.x, 0); } else if (H.nudge) H.nudge(k); }
    else if (k == K_DOWN || k == K_OK) { if (XR.tab != 2) XR.zone = 0; }
    else if (k == K_UP) xray_tv_close();
    return;
  }
  if (XR.tab == 4 && XR.zone == 2) {
    if (k == K_UP) { XR.zone = 0; return; }
    if (k == K_DOWN) { xray_tv_close(); return; }
    if (k == K_LEFT) { if (xrFollIdx > 0) xrFollIdx--; else if (H.nudge) H.nudge(k); return; }
    if (k == K_RIGHT) { if (xrFollIdx + 1 < XRZ.nfoll) xrFollIdx++; else if (H.nudge) H.nudge(k); return; }
    if (k == K_OK && xrFollIdx >= 0 && xrFollIdx < XRZ.nfoll) {
      int m = XRZ.follMode[xrFollIdx]; XR.idx = m; XR.zone = 0; ai_ask(m); return;
    }
    return;
  }
  int cnt = XR.tab == 0 ? XR.n : XR.tab == 1 ? xrSN : XR.tab == 3 ? PG_CATS : XR.tab == 4 ? AI_XR_N : 0;
  if (k == K_UP) { XR.zone = 1; return; }
  if (k == K_DOWN) {
    if (XR.tab == 4 && XRZ.nfoll > 0) { XR.zone = 2; xrFollIdx = 0; return; }
    xray_tv_close(); return;
  }
  if (k == K_LEFT) { if (XR.idx > 0) XR.idx--; else if (H.nudge) H.nudge(k); }
  else if (k == K_RIGHT) { if (XR.idx + 1 < cnt) XR.idx++; else if (H.nudge) H.nudge(k); }
  else if (k == K_OK) {
    if (XR.tab == 0 && XR.idx >= 0 && XR.idx < XR.n) xray_open_actor(XR.idx);
    else if (XR.tab == 1 && XR.idx >= 0 && XR.idx < xrSN) xray_jump_scene(XR.idx);
    else if (XR.tab == 3 && XR.idx >= 0 && XR.idx < PG_CATS) {
      unsigned *rev = NULL;
      if (H.pg_state) H.pg_state(NULL, NULL, NULL, NULL, NULL, NULL, &rev);
      if (rev) *rev ^= 1u << XR.idx;
    } else if (XR.tab == 4 && XR.idx >= 0 && XR.idx < AI_XR_N) ai_ask(XR.idx);
    else xray_tv_close();
  }
}

void xray_tv_ptr(float x, float y, int down) {
  if (XRZ.h <= 0) return;
  if (down && hypotf(x - XRZ.cx, y - XRZ.cy) <= XRZ.cr + 8) { xray_tv_close(); return; }
  if (XR.personOn && XR.confirm) {
    if (XRZ.okH > 0 && xr_in_box(x, y, XRZ.okX, XRZ.okY, XRZ.okW, XRZ.okH)) { XR.confirmBtn = 0; if (down) xray_open_work(); return; }
    if (XRZ.cnH > 0 && xr_in_box(x, y, XRZ.cnX, XRZ.cnY, XRZ.cnW, XRZ.cnH)) { XR.confirmBtn = 1; if (down) XR.confirm = 0; return; }
    if (down) XR.confirm = 0;
    return;
  }
  if (XR.personOn && down && XRZ.bh > 0 && xr_in_box(x, y, XRZ.bx, XRZ.by, XRZ.bw, XRZ.bh)) { XR.personOn = 0; tween_set(&XR.x, 0); return; }
  if (xr_in_box(x, y, XRZ.x, XRZ.y, XRZ.w, XRZ.h)) {
    if (!XR.personOn && XRZ.ntab && y >= XRZ.tabY && y <= XRZ.tabY + XRZ.tabH) {
      for (int i = 0; i < XRZ.ntab; i++) if (x >= XRZ.tabX[i] && x <= XRZ.tabX[i] + XRZ.tabW[i]) {
        XR.zone = 1;
        if (down && XR.tab != i) { XR.tab = i; XR.idx = 0; tween_set(&XR.x, 0); }
        return;
      }
    }
    if (XR.tab == 4 && !XR.personOn && XRZ.nfoll > 0 && y >= XRZ.follY && y <= XRZ.follY + XRZ.follH) {
      for (int i = 0; i < XRZ.nfoll; i++) if (x >= XRZ.follX[i] && x <= XRZ.follX[i] + XRZ.follW[i]) {
        XR.zone = 2; xrFollIdx = i;
        if (down) { int m = XRZ.follMode[i]; XR.idx = m; XR.zone = 0; ai_ask(m); }
        return;
      }
    }
    if (y >= XRZ.cardY && y <= XRZ.cardY + XRZ.cardH && (XR.tab == 4 || (x >= XRZ.x + 34 && x <= XRZ.x + XRZ.w - 34))) {
      for (int i = 0; i < XRZ.n; i++) {
        if (XRZ.cardX[i] < -5000.0f) continue;
        float cw2 = (XR.tab == 4 && XRZ.chipW[i] > 0) ? XRZ.chipW[i] : XRZ.cardW;
        float cy2 = (XR.tab == 4 && XRZ.chipY[i] > 0) ? XRZ.chipY[i] : XRZ.cardY;
        float ch2 = XR.tab == 4 ? 46 : XRZ.cardH;
        if (x < XRZ.cardX[i] || x > XRZ.cardX[i] + cw2 || y < cy2 || y > cy2 + ch2) continue;
        XR.zone = 0;
        if (XR.personOn) { XR.workIdx = i; if (down) { XR.confirm = 1; XR.confirmBtn = 0; } }
        else {
          XR.idx = i;
          if (down) {
            if (XR.tab == 0) xray_open_actor(i);
            else if (XR.tab == 1) xray_jump_scene(i);
            else if (XR.tab == 3) {
              unsigned *rev = NULL;
              if (H.pg_state) H.pg_state(NULL, NULL, NULL, NULL, NULL, NULL, &rev);
              if (rev) *rev ^= 1u << i;
            } else if (XR.tab == 4) ai_ask(i);
          }
        }
        return;
      }
    }
    return;
  }
  if (down) xray_tv_close();
}

void xray_tv_draw(void) {
  float a = XR.a.v;
  if (a <= 0.004f) { XRZ.h = 0; return; }
  const char *pType = "", *pId = "", *pVid = "", *pName = "", *pYear = "", *pEpTitle = "", *pGenre = "";
  int pSeason = 0, pEpisode = 0; double pDur = 0; const cJSON *pMeta = NULL, *pVideos = NULL;
  if (H.meta_info) H.meta_info(&pType, &pId, &pVid, &pName, &pYear, &pEpTitle, &pSeason, &pEpisode, &pGenre, &pDur, &pMeta, &pVideos);
  int active = H.is_active && H.is_active();

  const float W = 1520, Hh = 566, x = (SB_W - W) / 2, y = SB_H - 64 - Hh + 32 * (1 - a);
  XRZ.x = x; XRZ.y = y; XRZ.w = W; XRZ.h = Hh; XRZ.n = 0;
  gfx_opacity_push(a);
  gfx_offset_push((H.nudge_x ? H.nudge_x() : 0) * active, (H.nudge_y ? H.nudge_y() : 0) * active);
  gfx_shadow(x, y + 14, W, Hh, 28, 44, BLACK_A(155));
  lglass_shell(x, y, W, Hh, 28, RGBA(14, 12, 22, 226), 1);
  gfx_rrect_v(x, y, W, Hh, 28, WHITE_A(16), WHITE_A(3));
  gfx_ring(x, y, W, Hh, 28, 1.5f, WHITE_A(44));
  float pad = 34, hy = y + 26, icy = hy + 26;
  XRZ.ntab = 0; XRZ.bh = 0;

  XRZ.cr = 22; XRZ.cx = x + W - pad - XRZ.cr; XRZ.cy = icy;
  gfx_circle(XRZ.cx, XRZ.cy, XRZ.cr, WHITE_A(18));
  gfx_ring(XRZ.cx - XRZ.cr, XRZ.cy - XRZ.cr, 2 * XRZ.cr, 2 * XRZ.cr, XRZ.cr, 1.2f, WHITE_A(42));
  text_draw("\xc3\x97", XRZ.cx, XRZ.cy - text_line_height(28) / 2.0f - 1, 28, 700, WHITE_A(225), 0, 0, ALIGN_CENTER);

  /* ---- Actor Drill-Down view ---- */
  if (XR.personOn) {
    const char *bk = T("Back");
    float bw = text_width(bk, 21, 700, 0) + 46, bh = 44, bx = x + pad, by = icy - bh / 2;
    XRZ.bx = bx; XRZ.by = by; XRZ.bw = bw; XRZ.bh = bh;
    gfx_rrect(bx, by, bw, bh, bh / 2, WHITE_A(18));
    gfx_ring(bx, by, bw, bh, bh / 2, 1.2f, WHITE_A(46));
    text_draw("\xe2\x86\x90", bx + 16, icy - text_line_height(22) / 2.0f - 1, 22, 700, WHITE_A(235), 0, 0, ALIGN_LEFT);
    text_draw(bk, bx + 40, icy - text_line_height(21) / 2.0f, 21, 700, WHITE_A(240), 0, 0, ALIGN_LEFT);
    text_draw(XR.pName, bx + bw + 20, icy - text_line_height(30) / 2.0f, 30, 800, WHITE_A(255), -0.3f, XRZ.cx - XRZ.cr - (bx + bw + 40), ALIGN_LEFT);
    float divY = hy + 64; gfx_rect(x + pad, divY, W - 2 * pad, 1, WHITE_A(20));
    const CreditPerson *cp = NULL;
    int pst = credits_person_info(XR.personTid, &cp);
    float py0 = divY + 18, d = 112;
    if (!XR.pImg[0] && pId[0]) {
      const Credit *cc = NULL; int cn = credits_get(pType, pId, &cc);
      for (int ci = 0; ci < cn && cc; ci++) if (cc[ci].img[0] && !strcmp(cc[ci].name, XR.pName)) { snprintf(XR.pImg, sizeof XR.pImg, "%s", cc[ci].img); break; }
    }
    GLuint ptex = XR.pImg[0] ? img_get_shaped(XR.pImg, (int)d, (int)d, (int)(d / 2), 2) : 0;
    if (ptex) ph_picture(ptex, x + pad, py0, d, d, d / 2, WHITE_A(255));
    else {
      gfx_circle(x + pad + d / 2, py0 + d / 2, d / 2, col_alpha(ACC, 0.28f));
      char ini[4]; xray_initials_tv(XR.pName, ini, sizeof ini);
      text_draw(ini, x + pad + d / 2, py0 + d / 2 - text_line_height(34) / 2.0f, 34, 800, ACC2, 0, 0, ALIGN_CENTER);
    }
    gfx_ring(x + pad, py0, d, d, d / 2, 1.8f, col_alpha(ACC2, 0.72f));
    float bx2 = x + pad + d + 26, bw2 = W - 2 * pad - d - 26;
    char subLn[220] = "";
    if (XR.pRole[0]) snprintf(subLn, sizeof subLn, "%s", XR.pRole);
    if (cp && cp->birth[0]) { size_t o = strlen(subLn); snprintf(subLn + o, sizeof subLn - o, "%s%.4s%s%s", o ? "  \xc2\xb7  " : "", cp->birth, cp->place[0] ? " \xc2\xb7 " : "", cp->place); }
    if (subLn[0]) text_draw(subLn, bx2, py0 + 2, 22, 700, ACC2, 0, bw2, ALIGN_LEFT);
    const char *bioTxt = (cp && cp->bio[0]) ? cp->bio : credits_wiki_bio(XR.pName);
    if (bioTxt && bioTxt[0]) text_draw_wrapped(bioTxt, bx2, py0 + 34, bw2, 3, 21, 500, WHITE_A(212), 0, ALIGN_LEFT, 29);
    else if (pst < 0) text_draw(T("Loading biography\xe2\x80\xa6"), bx2, py0 + 38, 21, 500, WHITE_A(155), 0, bw2, ALIGN_LEFT);
    else text_draw(T("No biography available"), bx2, py0 + 38, 21, 500, WHITE_A(145), 0, bw2, ALIGN_LEFT);

    float kfY = divY + 150;
    static XrUpper kfU; const char *kfh = xr_upper(&kfU, T("Known for"));
    text_draw(kfh, x + pad, kfY, 19, 800, ACC2, 1.8f, 300, ALIGN_LEFT);
    if (cp && cp->nworks > 0 && !XR.confirm) text_draw(T("OK to open title"), x + W - pad, kfY, 18, 600, WHITE_A(135), 0, 360, ALIGN_RIGHT);
    float rowY = kfY + 34, cardW = 160, cardH = 264, gap = 16, vw = W - 2 * pad;
    XRZ.cardY = rowY; XRZ.cardW = cardW; XRZ.cardH = cardH;
    int nw = cp ? cp->nworks : 0; XR.workN = nw;
    if (nw > 0 && XR.workIdx >= nw) XR.workIdx = nw - 1;
    if (pst < 0) {
      float sx = x + W / 2, sy2 = rowY + cardH / 2;
      gfx_ring(sx - 18, sy2 - 18, 36, 36, 18, 3, WHITE_A(48));
      float ph = clock_ph(0.9) * 6.2832f; for (int q = 0; q <= 10; q++) { float an = ph - 2.356f + 1.5708f * q / 10; gfx_circle(sx + cosf(an) * 16.5f, sy2 + sinf(an) * 16.5f, 2, ACC2); }
    } else if (nw == 0) {
      text_draw(T("No filmography available"), x + pad, rowY + 32, 22, 500, WHITE_A(145), 0, vw, ALIGN_LEFT);
    } else {
      float totW = nw * (cardW + gap) - gap;
      float want = XR.workIdx * (cardW + gap) - (vw - cardW) / 2;
      if (want > totW - vw) want = totW - vw; if (want < 0) want = 0;
      tween_to(&XR.x, want, .24f, EASE_OUT);
      gfx_clip_push(x + pad, rowY - 6, vw, cardH + 18);
      XRZ.n = nw < 16 ? nw : 16;
      for (int i = 0; i < nw; i++) {
        const PersonWork *wk = &cp->works[i];
        float cx2 = x + pad + i * (cardW + gap) - XR.x.v;
        if (i < 16) XRZ.cardX[i] = cx2;
        if (cx2 + cardW < x + pad || cx2 > x + pad + vw) continue;
        int foc = active && i == XR.workIdx;
        gfx_rrect(cx2, rowY, cardW, cardH, 18, foc ? WHITE_A(28) : WHITE_A(10));
        gfx_ring(cx2, rowY, cardW, cardH, 18, foc ? 1.8f : 1, foc ? col_alpha(ACC2, 0.85f) : WHITE_A(22));
        float pw3 = cardW - 16, ph3 = 186, px3 = cx2 + 8, py3 = rowY + 8;
        GLuint pt = wk->poster[0] ? img_get_shaped(wk->poster, (int)pw3, (int)ph3, 12, 1) : 0;
        if (pt) ph_picture(pt, px3, py3, pw3, ph3, 12, WHITE_A(255));
        else gfx_rrect(px3, py3, pw3, ph3, 12, WHITE_A(14));
        if (wk->rating >= 1.0f) {
          char rt[12]; snprintf(rt, sizeof rt, "%.1f", wk->rating);
          float rw3 = text_width(rt, 16, 800, 0) + 18;
          gfx_rrect(px3 + pw3 - rw3 - 6, py3 + 6, rw3, 24, 12, RGBA(14, 12, 22, 200));
          text_draw(rt, px3 + pw3 - rw3 / 2 - 6, py3 + 6 + (24 - text_line_height(16)) / 2, 16, 800, RGB(0xf8, 0xd5, 0x52), 0, 0, ALIGN_CENTER);
        }
        text_draw(wk->title, cx2 + 10, py3 + ph3 + 10, 19, foc ? 800 : 700, WHITE_A(250), 0, cardW - 20, ALIGN_LEFT);
        if (wk->year[0]) text_draw(wk->year, cx2 + 10, py3 + ph3 + 10 + text_line_height(19) + 2, 17, 600, WHITE_A(160), 0, cardW - 20, ALIGN_LEFT);
      }
      if (XR.x.v > 4) gfx_rrect_h(x + pad, rowY - 4, 48, cardH + 10, 0, RGBA(14, 12, 22, 210), RGBA(14, 12, 22, 0));
      if (totW - XR.x.v > vw + 4) gfx_rrect_h(x + pad + vw - 48, rowY - 4, 48, cardH + 10, 0, RGBA(14, 12, 22, 0), RGBA(14, 12, 22, 210));
      gfx_clip_pop();
    }
    XRZ.okH = 0; XRZ.cnH = 0;
    if (XR.confirm && cp && XR.workIdx >= 0 && XR.workIdx < cp->nworks) {
      const PersonWork *wk = &cp->works[XR.workIdx];
      float bw3 = 760, bh3 = 148, bx3 = x + (W - bw3) / 2, by3 = y + Hh - bh3 - 26;
      gfx_shadow(bx3, by3 + 12, bw3, bh3, 24, 34, BLACK_A(170));
      gfx_rrect(bx3, by3, bw3, bh3, 24, RGBA(18, 16, 28, 244));
      gfx_rrect_v(bx3, by3, bw3, bh3, 24, WHITE_A(18), WHITE_A(0));
      gfx_ring(bx3, by3, bw3, bh3, 24, 1.5f, col_alpha(ACC2, 0.72f));
      char q[220]; snprintf(q, sizeof q, "%s", T1("Stop playback and open {title}?", "title", wk->title));
      text_draw(q, bx3 + bw3 / 2, by3 + 24, 24, 700, WHITE_A(250), 0, bw3 - 48, ALIGN_CENTER);
      const char *okL = T("Open details"), *cnL = T("Cancel");
      float okW = text_width(okL, 22, 800, 0) + 56, cnW = text_width(cnL, 22, 700, 0) + 52, btnH = 48, btnY = by3 + bh3 - btnH - 22;
      float totB = okW + 16 + cnW, bx0 = bx3 + (bw3 - totB) / 2;
      int f0 = XR.confirmBtn == 0, f1 = XR.confirmBtn == 1;
      XRZ.okX = bx0; XRZ.okY = btnY; XRZ.okW = okW; XRZ.okH = btnH;
      XRZ.cnX = bx0 + okW + 16; XRZ.cnY = btnY; XRZ.cnW = cnW; XRZ.cnH = btnH;
      gfx_rrect(XRZ.okX, btnY, okW, btnH, btnH / 2, f0 ? ACC : WHITE_A(18));
      gfx_ring(XRZ.okX, btnY, okW, btnH, btnH / 2, 1.4f, f0 ? WHITE_A(90) : WHITE_A(34));
      text_draw(okL, XRZ.okX + okW / 2, btnY + (btnH - text_line_height(22)) / 2, 22, 800, f0 ? ACC_FG : WHITE_A(230), 0, 0, ALIGN_CENTER);
      gfx_rrect(XRZ.cnX, btnY, cnW, btnH, btnH / 2, f1 ? ACC : WHITE_A(18));
      gfx_ring(XRZ.cnX, btnY, cnW, btnH, btnH / 2, 1.4f, f1 ? WHITE_A(90) : WHITE_A(34));
      text_draw(cnL, XRZ.cnX + cnW / 2, btnY + (btnH - text_line_height(22)) / 2, 22, 700, f1 ? ACC_FG : WHITE_A(225), 0, 0, ALIGN_CENTER);
    }
    gfx_offset_pop(); gfx_opacity_pop();
    return;
  }

  /* ---- Top Bar ---- */
  float icx = x + pad + 22;
  gfx_circle(icx, icy, 22, col_alpha(ACC, 0.24f));
  gfx_ring(icx - 22, icy - 22, 44, 44, 22, 1.2f, col_alpha(ACC2, 0.58f));
  icon_draw("info", icx - 12, icy - 12, 24, ACC2);
  const char *tLbl[5] = { T("Overview & Cast"), T("Scenes"), T("Stream"), T("Parents guide"), T("AI") };
  float tW[5], tX[5], tabsTot = 0, tH = 44, tY = icy - tH / 2;
  for (int i = 0; i < 5; i++) { tW[i] = text_width(tLbl[i], 21, 700, 0) + 40; tabsTot += tW[i] + (i ? 10 : 0); }
  float tabsX0 = XRZ.cx - XRZ.cr - 24 - tabsTot;
  float txCur = tabsX0;
  XRZ.ntab = 5; XRZ.tabY = tY; XRZ.tabH = tH;
  for (int i = 0; i < 5; i++) {
    tX[i] = txCur; XRZ.tabX[i] = txCur; XRZ.tabW[i] = tW[i];
    gfx_rrect(txCur, tY, tW[i], tH, tH / 2, WHITE_A(12)); gfx_ring(txCur, tY, tW[i], tH, tH / 2, 1.2f, WHITE_A(28));
    txCur += tW[i] + 10;
  }
  {
    int tf = XR.zone == 1;
    tween_to(&XR.tabX, tX[XR.tab] - tabsX0, .24f, EASE_OUT);
    float px3 = tabsX0 + XR.tabX.v, pw3 = tW[XR.tab];
    gfx_rrect(px3, tY, pw3, tH, tH / 2, tf ? ACC : WHITE_A(46));
    gfx_rrect_v(px3, tY, pw3, tH, tH / 2, WHITE_A(tf ? 42 : 18), WHITE_A(0));
    gfx_ring(px3, tY, pw3, tH, tH / 2, 1.5f, tf ? WHITE_A(90) : col_alpha(ACC2, 0.72f));
  }
  for (int i = 0; i < 5; i++) {
    int on = i == XR.tab, tf = XR.zone == 1;
    text_draw(tLbl[i], tX[i] + tW[i] / 2, icy - text_line_height(21) / 2.0f, 21, 700, on ? (tf ? ACC_FG : WHITE_A(255)) : WHITE_A(210), 0, 0, ALIGN_CENTER);
  }
  float tx = x + pad + 58, twMax = tabsX0 - tx - 22;
  char epLn[260] = "";
  if (pSeason > 0 || pEpisode > 0) {
    if (pSeason >= 0) snprintf(epLn, sizeof epLn, "S%d:E%d%s%s", pSeason, pEpisode, pEpTitle[0] ? "  \xc2\xb7  " : "", pEpTitle);
    else snprintf(epLn, sizeof epLn, "E%d%s%s", pEpisode, pEpTitle[0] ? "  \xc2\xb7  " : "", pEpTitle);
  } else if (pYear[0]) snprintf(epLn, sizeof epLn, "%s", pYear);
  text_draw(pName, tx, hy - 4, 29, 800, WHITE_A(255), -0.3f, twMax, ALIGN_LEFT);
  if (epLn[0]) text_draw(epLn, tx, hy + text_line_height(29) + 1, 20, 700, ACC2, 0, twMax, ALIGN_LEFT);
  float divY = hy + 68;
  gfx_rect(x + pad, divY, W - 2 * pad, 1, WHITE_A(20));

  /* ---- TAB 0: Overview & Cast ---- */
  if (XR.tab == 0) {
    float sy = divY + 14, mx = x + pad, ph2 = 34;
    char rating[24] = "", rtStr[40] = "", genStr[140] = "";
    if (pMeta) { const char *ir = js_str(pMeta, "imdbRating", ""); if (ir && *ir && strcmp(ir, "N/A")) snprintf(rating, sizeof rating, "%s", ir); }
    { if (pDur >= 60) { int m = (int)((pDur + 30) / 60); if (m >= 60) snprintf(rtStr, sizeof rtStr, "%dh %dm", m / 60, m % 60); else snprintf(rtStr, sizeof rtStr, "%d min", m); }
      else if (pMeta) { const char *rt = js_str(pMeta, "runtime", ""); if (rt && *rt) snprintf(rtStr, sizeof rtStr, "%s", rt); } }
    { const cJSON *ga = pMeta ? js_arr(pMeta, "genres") : NULL;
      if (ga && cJSON_GetArraySize(ga) > 0) { size_t o = 0; int k = 0; const cJSON *g; cJSON_ArrayForEach(g, ga) { if (!cJSON_IsString(g) || !g->valuestring[0] || k >= 3 || o + 1 >= sizeof genStr) continue; int w2 = snprintf(genStr + o, sizeof genStr - o, "%s%s", k ? "  \xc2\xb7  " : "", T(g->valuestring)); if (w2 <= 0) break; if ((size_t)w2 >= sizeof genStr - o) { o = sizeof genStr - 1; break; } o += (size_t)w2; k++; } }
      else if (pGenre[0]) snprintf(genStr, sizeof genStr, "%s", T(pGenre)); }
    if (rating[0]) {
      float rw = 18 + 8 + text_width(rating, 19, 800, 0) + 24;
      gfx_rrect(mx, sy, rw, ph2, ph2 / 2, RGBA(245, 197, 24, 38)); gfx_ring(mx, sy, rw, ph2, ph2 / 2, 1.2f, RGBA(245, 197, 24, 135));
      icon_draw("star", mx + 10, sy + ph2 / 2 - 9, 18, RGB(0xf5, 0xc5, 0x18));
      text_draw(rating, mx + 32, sy + (ph2 - text_line_height(19)) / 2, 19, 800, RGB(0xf8, 0xd5, 0x52), 0, 0, ALIGN_LEFT);
      mx += rw + 10;
    }
    if (rtStr[0]) {
      float rw = text_width(rtStr, 19, 700, 0) + 24;
      gfx_rrect(mx, sy, rw, ph2, ph2 / 2, WHITE_A(14)); gfx_ring(mx, sy, rw, ph2, ph2 / 2, 1, WHITE_A(28));
      text_draw(rtStr, mx + rw / 2, sy + (ph2 - text_line_height(19)) / 2, 19, 700, WHITE_A(230), 0, 0, ALIGN_CENTER);
      mx += rw + 10;
    }
    if (genStr[0]) {
      float gw = fminf(text_width(genStr, 19, 600, 0) + 24, 340);
      gfx_rrect(mx, sy, gw, ph2, ph2 / 2, WHITE_A(10)); gfx_ring(mx, sy, gw, ph2, ph2 / 2, 1, WHITE_A(22));
      text_draw(genStr, mx + gw / 2, sy + (ph2 - text_line_height(19)) / 2, 19, 600, WHITE_A(205), 0, gw - 20, ALIGN_CENTER);
      mx += gw + 10;
    }
    { int stg = tmdb_stingers(pType, pId);
      if (stg > 0 && mx + 120 < x + W - pad) {
        const char *sl = stg == 3 ? T("Mid & Post-credits scenes") : stg == 2 ? T("Post-credits scene") : T("Mid-credits scene");
        float sw = fminf(18 + 8 + text_width(sl, 18, 800, 0) + 26, (x + W - pad) - mx);
        gfx_rrect(mx, sy, sw, ph2, ph2 / 2, RGBA(245, 185, 40, 34)); gfx_ring(mx, sy, sw, ph2, ph2 / 2, 1.2f, RGBA(248, 200, 62, 145));
        icon_draw("star", mx + 10, sy + ph2 / 2 - 9, 18, RGB(0xfb, 0xc7, 0x3b));
        text_draw(sl, mx + 32, sy + (ph2 - text_line_height(18)) / 2, 18, 800, RGB(0xfd, 0xd8, 0x62), 0, sw - 40, ALIGN_LEFT);
        mx += sw + 10;
      } }
    { const char *aw = pMeta ? js_str(pMeta, "awards", "") : "";
      if (aw && *aw && strcmp(aw, "N/A") && mx + 120 < x + W - pad) {
        float maxAw = (x + W - pad) - mx;
        float awW = fminf(text_width(aw, 18, 700, 0) + 34, maxAw);
        gfx_rrect(mx, sy, awW, ph2, ph2 / 2, RGBA(245, 197, 24, 24)); gfx_ring(mx, sy, awW, ph2, ph2 / 2, 1.1f, RGBA(245, 197, 24, 110));
        text_draw(aw, mx + 16, sy + (ph2 - text_line_height(18)) / 2, 18, 700, RGB(0xf8, 0xd5, 0x52), 0, awW - 28, ALIGN_LEFT);
      } }
    const char *ov = NULL;
    if (pVideos && pVid[0]) {
      const cJSON *v; cJSON_ArrayForEach(v, pVideos) {
        if (!strcmp(js_str(v, "id", ""), pVid)) { const char *o = js_str(v, "overview", js_str(v, "description", "")); if (o && *o) ov = o; break; }
      }
    }
    if ((!ov || !*ov) && pMeta) ov = js_str(pMeta, "description", js_str(pMeta, "overview", ""));
    float ovY = sy + ((rating[0] || rtStr[0] || genStr[0]) ? 44 : 4);
    if (ov && *ov) text_draw_wrapped(ov, x + pad, ovY, W - 2 * pad, 2, 22, 500, WHITE_A(220), 0, ALIGN_LEFT, 30);
    else text_draw(T("No description available"), x + pad, ovY, 22, 500, WHITE_A(140), 0, W - 2 * pad, ALIGN_LEFT);

    int nc = 0;
    { const Credit *c = NULL; int n = pId[0] ? credits_get(pType, pId, &c) : 0;
      if (n > 0 && c) {
        for (int i = 0; i < n && nc < 12; i++) {
          if (!c[i].name[0]) continue;
          int dup = 0; for (int j = 0; j < nc && !dup; j++) dup = !strcmp(xrCNames[j], c[i].name);
          if (dup) continue;
          snprintf(xrCNames[nc], 96, "%s", c[i].name);
          if (c[i].role[0]) snprintf(xrCRoles[nc], 96, "%s", c[i].role);
          else snprintf(xrCRoles[nc], 96, "%s", c[i].kind == CRED_DIRECTOR ? T("Director") : c[i].kind == CRED_WRITER ? T("Writer") : "");
          snprintf(xrCImgs[nc], 300, "%s", c[i].img); xrCKinds[nc] = c[i].kind; xrCTids[nc] = c[i].tid; nc++;
        }
      } else if (n < 0) { nc = -1; }
      else if (pMeta) {
        const cJSON *dr = js_arr(pMeta, "director"), *e;
        if (dr) cJSON_ArrayForEach(e, dr) { if (nc >= 1 || !cJSON_IsString(e) || !e->valuestring[0]) continue; snprintf(xrCNames[nc], 96, "%s", e->valuestring); snprintf(xrCRoles[nc], 96, "%s", T("Director")); xrCImgs[nc][0] = 0; xrCKinds[nc] = CRED_DIRECTOR; xrCTids[nc] = 0; nc++; }
        const cJSON *ca = js_arr(pMeta, "cast");
        if (ca) cJSON_ArrayForEach(e, ca) { if (nc >= 12 || !cJSON_IsString(e) || !e->valuestring[0]) continue; snprintf(xrCNames[nc], 96, "%s", e->valuestring); xrCRoles[nc][0] = 0; xrCImgs[nc][0] = 0; xrCKinds[nc] = CRED_CAST; xrCTids[nc] = 0; nc++; }
      } }
    XR.n = nc > 0 ? nc : 0;
    if (XR.n > 0 && XR.idx >= XR.n) XR.idx = XR.n - 1;
    float cy0 = divY + 134;
    static XrUpper xCastU; const char *chd = xr_upper(&xCastU, T("Cast"));
    text_draw(chd, x + pad, cy0, 19, 800, ACC2, 1.8f, 300, ALIGN_LEFT);
    if (nc > 0) {
      char cnt[12]; snprintf(cnt, sizeof cnt, "%d", nc);
      float cw2 = text_width(cnt, 17, 800, 0) + 18, ch2 = 25, bx2 = x + pad + text_width(chd, 19, 800, 1.8f) + 12;
      gfx_rrect(bx2, cy0 - 2, cw2, ch2, ch2 / 2, col_alpha(ACC, 0.28f)); gfx_ring(bx2, cy0 - 2, cw2, ch2, ch2 / 2, 1, col_alpha(ACC2, 0.58f));
      text_draw(cnt, bx2 + cw2 / 2, cy0 - 2 + (ch2 - text_line_height(17)) / 2, 17, 800, ACC2, 0, 0, ALIGN_CENTER);
      text_draw(T("Press OK for filmography"), x + W - pad, cy0, 18, 600, WHITE_A(145), 0, 0, ALIGN_RIGHT);
    }
    float rowY = cy0 + 36, cardW = 216, cardH = 226, gap = 16, vw = W - 2 * pad;
    XRZ.cardY = rowY; XRZ.cardW = cardW; XRZ.cardH = cardH;
    if (nc < 0) {
      float sx = x + W / 2, sy2 = rowY + cardH / 2;
      gfx_ring(sx - 18, sy2 - 18, 36, 36, 18, 3, WHITE_A(48));
      float ph = clock_ph(0.9) * 6.2832f; for (int q = 0; q <= 10; q++) { float an = ph - 2.356f + 1.5708f * q / 10; gfx_circle(sx + cosf(an) * 16.5f, sy2 + sinf(an) * 16.5f, 2, ACC2); }
    } else if (nc == 0) {
      text_draw(T("No cast information available"), x + pad, rowY + 32, 22, 500, WHITE_A(145), 0, vw, ALIGN_LEFT);
    } else {
      float totW = nc * (cardW + gap) - gap;
      float want = XR.idx * (cardW + gap) - (vw - cardW) / 2;
      if (want > totW - vw) want = totW - vw; if (want < 0) want = 0;
      tween_to(&XR.x, want, .24f, EASE_OUT);
      gfx_clip_push(x + pad, rowY - 6, vw, cardH + 18);
      XRZ.n = nc < 12 ? nc : 12;
      for (int i = 0; i < nc; i++) {
        float cx2 = x + pad + i * (cardW + gap) - XR.x.v;
        if (i < 12) XRZ.cardX[i] = cx2;
        if (cx2 + cardW < x + pad || cx2 > x + pad + vw) continue;
        int foc = active && XR.zone == 0 && i == XR.idx;
        gfx_rrect(cx2, rowY, cardW, cardH, 22, foc ? WHITE_A(30) : WHITE_A(10));
        if (foc) gfx_rrect_v(cx2, rowY, cardW, cardH, 22, WHITE_A(18), WHITE_A(0));
        gfx_ring(cx2, rowY, cardW, cardH, 22, foc ? 1.8f : 1, foc ? col_alpha(ACC2, 0.85f) : WHITE_A(22));
        if (foc) gfx_rrect(cx2 + cardW * 0.25f, rowY + cardH + 4, cardW * 0.5f, 4, 2, ACC2);
        float d = 112, px2 = cx2 + (cardW - d) / 2, py2 = rowY + 18;
        GLuint tex = xrCImgs[i][0] ? img_get_shaped(xrCImgs[i], (int)d, (int)d, (int)(d / 2), 2) : 0;
        if (tex) ph_picture(tex, px2, py2, d, d, d / 2, WHITE_A(255));
        else {
          gfx_circle(px2 + d / 2, py2 + d / 2, d / 2, col_alpha(ACC, foc ? 0.34f : 0.22f));
          char ini[4]; xray_initials_tv(xrCNames[i], ini, sizeof ini);
          text_draw(ini, px2 + d / 2, py2 + d / 2 - text_line_height(32) / 2.0f, 32, 800, ACC2, 0, 0, ALIGN_CENTER);
        }
        gfx_ring(px2, py2, d, d, d / 2, foc ? 2 : 1.2f, foc ? col_alpha(ACC2, 0.85f) : WHITE_A(44));
        text_draw(xrCNames[i], cx2 + cardW / 2, py2 + d + 14, 21, foc ? 800 : 700, WHITE_A(252), 0, cardW - 22, ALIGN_CENTER);
        if (xrCRoles[i][0]) text_draw(xrCRoles[i], cx2 + cardW / 2, py2 + d + 14 + text_line_height(21) + 4, 18, 600, xrCKinds[i] != 0 ? ACC2 : WHITE_A(foc ? 205 : 160), 0, cardW - 22, ALIGN_CENTER);
      }
      if (XR.x.v > 4) gfx_rrect_h(x + pad, rowY - 4, 48, cardH + 10, 0, RGBA(14, 12, 22, 210), RGBA(14, 12, 22, 0));
      if (totW - XR.x.v > vw + 4) gfx_rrect_h(x + pad + vw - 48, rowY - 4, 48, cardH + 10, 0, RGBA(14, 12, 22, 0), RGBA(14, 12, 22, 210));
      gfx_clip_pop();
    }
  }
  /* ---- TAB 1: Scenes, Chapters & Subtitle Quote Search ---- */
  else if (XR.tab == 1) {
    xrSN = 0; xrSCur = -1;
    int hasSubs = H.has_subs && H.has_subs();
    if (xrQuoteQ[0] && hasSubs && H.sub_search) {
      int nq = H.sub_search(xrQuoteQ, 32, xrSTimes, xrSNames);
      if (nq > 0) { xrSN = nq; for (int i = 0; i < xrSN; i++) xrSKinds[i] = 2; }
    } else if (H.fill_scenes) {
      xrSN = H.fill_scenes(32, xrSTimes, xrSNames, xrSKinds, &xrSCur);
    }
    if (xrSN > 0 && XR.idx >= xrSN) XR.idx = xrSN - 1;
    float cy0 = divY + 26;
    static XrUpper xScU; const char *shd = xrQuoteQ[0] ? xrQuoteQ : xr_upper(&xScU, T("Chapters & Scenes"));
    text_draw(shd, x + pad, cy0, 19, 800, ACC2, 1.8f, 520, ALIGN_LEFT);
    if (hasSubs) key_hint(x + W - pad, cy0 + 10, K_YELLOW, xrQuoteQ[0] ? T("Search another quote") : T("Search subtitle quotes"), WHITE_A(210), 1);
    else if (xrSN > 0) text_draw(T("Press OK to jump"), x + W - pad, cy0, 18, 600, WHITE_A(145), 0, 0, ALIGN_RIGHT);
    float rowY = cy0 + 46, cardW = 300, cardH = 190, gap = 18, vw = W - 2 * pad;
    XRZ.cardY = rowY; XRZ.cardW = cardW; XRZ.cardH = cardH;
    if (xrSN == 0) {
      text_draw(T("No chapters or bookmarks found for this stream"), x + pad, rowY + 40, 23, 500, WHITE_A(155), 0, vw, ALIGN_LEFT);
    } else {
      float totW = xrSN * (cardW + gap) - gap;
      float want = XR.idx * (cardW + gap) - (vw - cardW) / 2;
      if (want > totW - vw) want = totW - vw; if (want < 0) want = 0;
      tween_to(&XR.x, want, .24f, EASE_OUT);
      gfx_clip_push(x + pad, rowY - 6, vw, cardH + 18);
      XRZ.n = xrSN < 32 ? xrSN : 32;
      for (int i = 0; i < xrSN; i++) {
        float cx2 = x + pad + i * (cardW + gap) - XR.x.v;
        if (cx2 + cardW < x + pad || cx2 > x + pad + vw) { if (i < 32) XRZ.cardX[i] = -9999.0f; continue; }
        if (i < 32) XRZ.cardX[i] = cx2;
        int foc = active && XR.zone == 0 && i == XR.idx, on = i == xrSCur;
        gfx_rrect(cx2, rowY, cardW, cardH, 22, foc ? WHITE_A(30) : on ? col_alpha(ACC, 0.22f) : WHITE_A(10));
        if (foc || on) gfx_rrect_v(cx2, rowY, cardW, cardH, 22, WHITE_A(16), WHITE_A(0));
        gfx_ring(cx2, rowY, cardW, cardH, 22, (foc || on) ? 1.8f : 1, foc ? col_alpha(ACC2, 0.90f) : on ? col_alpha(ACC2, 0.65f) : WHITE_A(22));
        if (foc) gfx_rrect(cx2 + cardW * 0.25f, rowY + cardH + 4, cardW * 0.5f, 4, 2, ACC2);
        char ft[24]; xr_fmt_time(xrSTimes[i], ft, sizeof ft);
        float tw3 = text_width(ft, 20, 800, 0.4f) + 24, th3 = 34;
        gfx_rrect(cx2 + 20, rowY + 20, tw3, th3, th3 / 2, on ? ACC : col_alpha(ACC, 0.24f));
        text_draw(ft, cx2 + 20 + tw3 / 2, rowY + 20 + (th3 - text_line_height(20)) / 2, 20, 800, on ? ACC_FG : ACC2, 0.4f, 0, ALIGN_CENTER);
        if (on) {
          const char *now = xr_playing_tag(); int tpx = 18;
          while (tpx > 13 && text_width(now, tpx, 800, 1) > cardW - 44) tpx--;
          float bandH = text_line_height(tpx) + 12, bandY = rowY + cardH - bandH - 10;
          gfx_rrect(cx2 + 10, bandY, cardW - 20, bandH, bandH / 2, col_alpha(ACC, 0.32f));
          gfx_ring(cx2 + 10, bandY, cardW - 20, bandH, bandH / 2, 1, col_alpha(ACC2, 0.7f));
          text_draw(now, cx2 + cardW / 2, bandY + (bandH - text_line_height(tpx)) / 2, tpx, 800, ACC2, 0.8f, cardW - 32, ALIGN_CENTER);
        }
        text_draw_wrapped(xrSNames[i], cx2 + 20, rowY + 74, cardW - 40, 2, 24, foc || on ? 800 : 700, WHITE_A(250), 0, ALIGN_LEFT, 32);
      }
      if (XR.x.v > 4) gfx_rrect_h(x + pad, rowY - 4, 48, cardH + 10, 0, RGBA(14, 12, 22, 210), RGBA(14, 12, 22, 0));
      if (totW - XR.x.v > vw + 4) gfx_rrect_h(x + pad + vw - 48, rowY - 4, 48, cardH + 10, 0, RGBA(14, 12, 22, 0), RGBA(14, 12, 22, 210));
      gfx_clip_pop();
    }
  }
  /* ---- TAB 4: AI companion ---- */
  else if (XR.tab == 4) {
    char buf[2048];
    float sy = divY + 16, ch = 46, gap = 12, rgap = 10, cw[AI_XR_N], tot = 0;
    float aw = W - 2 * pad - 8;
    for (int i = 0; i < AI_XR_N; i++) { cw[i] = text_width(ai_xray_label(i), 20, 700, 0) + 30; tot += cw[i] + (i ? gap : 0); }
    int rows = 1, split = AI_XR_N;
    if (tot > aw) {
      rows = 2; float best = 1e9f;
      for (int k = 1; k < AI_XR_N; k++) {
        float w1 = 0, w2 = 0;
        for (int i = 0; i < k; i++) w1 += cw[i] + (i ? gap : 0);
        for (int i = k; i < AI_XR_N; i++) w2 += cw[i] + (i > k ? gap : 0);
        float m = w1 > w2 ? w1 : w2; if (m < best) { best = m; split = k; }
      }
    }
    XRZ.cardY = sy; XRZ.cardH = rows * ch + (rows - 1) * rgap; XRZ.n = AI_XR_N; XRZ.cardW = 0; XRZ.nfoll = 0;
    for (int r = 0; r < rows; r++) {
      int a0 = r == 0 ? 0 : split, a1 = r == 0 ? split : AI_XR_N; float rw = 0;
      for (int i = a0; i < a1; i++) rw += cw[i] + (i > a0 ? gap : 0);
      float cx2 = x + (W - rw) / 2, ry = sy + r * (ch + rgap);
      for (int i = a0; i < a1; i++) {
        int sel = i == XR.idx, foc = XR.zone == 0 && sel;
        XRZ.cardX[i] = cx2; XRZ.chipY[i] = ry; XRZ.chipW[i] = cw[i]; if (cw[i] > XRZ.cardW) XRZ.cardW = cw[i];
        gfx_rrect(cx2, ry, cw[i], ch, ch / 2, sel ? acc_a(foc ? 0.95f : 0.6f) : WHITE_A(foc ? 26 : 12));
        gfx_ring(cx2, ry, cw[i], ch, ch / 2, 1.2f, sel ? col_alpha(ACC2, 0.75f) : WHITE_A(30));
        text_draw(ai_xray_label(i), cx2 + cw[i] / 2, ry + (ch - text_line_height(20)) / 2, 20, 700, sel ? ACC_FG : WHITE_A(220), 0, cw[i] - 10, ALIGN_CENTER);
        cx2 += cw[i] + gap;
      }
    }
    float py = sy + XRZ.cardH + 18, ph = y + Hh - 34 - py;
    gfx_rrect(x + pad, py, W - 2 * pad, ph, 24, WHITE_A(10)); gfx_ring(x + pad, py, W - 2 * pad, ph, 24, 1, WHITE_A(24));
    if (!ai_enabled()) {
      text_draw(T("Add an AI key in Settings"), x + pad + 28, py + 26, 25, 600, WHITE_A(175), 0, W - 2 * pad - 56, ALIGN_LEFT);
      text_draw(T("Gemini, OpenAI-compatible or a local Ollama: Settings \xe2\x80\xba AI assistant"), x + pad + 28, py + 66, 20, 500, WHITE_A(135), 0, W - 2 * pad - 56, ALIGN_LEFT);
    } else if (XR.ai.busy && XR.ai.mode == XR.idx) {
      float ccx = x + W / 2, ccy = py + ph / 2;
      gfx_ring(ccx - 18, ccy - 18, 36, 36, 18, 3, WHITE_A(48));
      float pp = clock_ph(0.9) * 6.2832f; for (int q = 0; q <= 10; q++) { float an = pp - 2.356f + 1.5708f * q / 10; gfx_circle(ccx + cosf(an) * 16.5f, ccy + sinf(an) * 16.5f, 2, ACC2); }
      text_draw(T("Asking the AI\xe2\x80\xa6"), x + W / 2, ccy + 34, 21, 500, WHITE_A(160), 0, 0, ALIGN_CENTER);
    } else if (XR.ai.on && XR.ai.mode == XR.idx && XR.ai.text[0]) {
      snprintf(buf, sizeof buf, "%s", XR.ai.text);
      float tw = W - 2 * pad - 60, room = ph - 56; int fs = 27, lh = 38;
      int nl = text_wrap_count(buf, tw, 40, fs, 500, 0);
      if (nl * lh > room) { fs = 24; lh = 34; nl = text_wrap_count(buf, tw, 40, fs, 500, 0); }
      if (nl * lh > room) { fs = 21; lh = 30; nl = text_wrap_count(buf, tw, 40, fs, 500, 0); }
      int maxL = (int)((room - 44) / lh); if (maxL < 2) maxL = 2;
      text_draw_wrapped(buf, x + pad + 30, py + 24, tw, maxL, fs, 500, WHITE_A(232), 0, ALIGN_LEFT, lh);
      { float fx = x + pad + 26, fy = py + ph - 48, fh = 34;
        XRZ.follY = fy; XRZ.follH = fh; XRZ.nfoll = 0;
        for (int q = 1; q <= 3; q++) {
          int nm = (XR.idx + q) % AI_XR_N;
          const char *fl = ai_xray_label(nm);
          float fw = text_width(fl, 18, 700, 0) + 28;
          if (fx + fw > x + W - pad - 360) break;
          int fi = XRZ.nfoll++;
          XRZ.follX[fi] = fx; XRZ.follW[fi] = fw; XRZ.follMode[fi] = nm;
          int ffoc = active && XR.zone == 2 && xrFollIdx == fi;
          gfx_rrect(fx, fy, fw, fh, fh / 2, ffoc ? acc_a(0.92f) : WHITE_A(16));
          gfx_ring(fx, fy, fw, fh, fh / 2, ffoc ? 1.6f : 1.0f, ffoc ? ACC2 : col_alpha(ACC2, 0.50f));
          text_draw(fl, fx + fw / 2, fy + (fh - text_line_height(18)) / 2.0f, 18, 700, ffoc ? ACC_FG : WHITE_A(225), 0, fw - 12, ALIGN_CENTER);
          fx += fw + 10;
        } }
    } else {
      text_draw(T("Press OK to ask the AI about this moment"), x + pad + 28, py + 26, 24, 500, WHITE_A(180), 0, W - 2 * pad - 56, ALIGN_LEFT);
      text_draw(T("Spoiler-free: it only sees what you have watched so far"), x + pad + 28, py + 64, 20, 500, WHITE_A(135), 0, W - 2 * pad - 56, ALIGN_LEFT);
    }
    text_draw(T("AI can be wrong \xe2\x80\x94 check what matters"), x + W - pad - 22, py + ph - 28, 17, 500, WHITE_A(100), 0, 0, ALIGN_RIGHT);
  }
  /* ---- TAB 3: Parents guide ---- */
  else if (XR.tab == 3) {
    const ParGuide *g = NULL; int certAge = 0, guideIn = 0, asked = 0; const char *cert = "", *desc = ""; unsigned *revPtr = NULL;
    if (H.pg_state) H.pg_state(&g, &certAge, &cert, &desc, &guideIn, &asked, &revPtr);
    unsigned rev = revPtr ? *revPtr : 0;
    float sy = divY + 16, ph2 = 38;
    int age = (g && g->n) ? g->age : certAge; if (age < 0) age = 0;
    char ag[40]; if (age > 0) snprintf(ag, sizeof ag, "%d+", age); else snprintf(ag, sizeof ag, "%s", T("All ages"));
    float aw = text_width(ag, 25, 800, 0) + 30;
    gfx_rrect(x + pad, sy, aw, ph2, ph2 / 2, acc_a(0.35f)); gfx_ring(x + pad, sy, aw, ph2, ph2 / 2, 1.2f, col_alpha(ACC2, 0.7f));
    text_draw(ag, x + pad + aw / 2, sy + (ph2 - text_line_height(25)) / 2, 25, 800, WHITE_A(255), 0, 0, ALIGN_CENTER);
    float mx = x + pad + aw + 10;
    if (cert && cert[0]) { float cw2 = text_width(cert, 19, 700, 0) + 24; gfx_rrect(mx, sy, cw2, ph2, ph2 / 2, WHITE_A(14)); gfx_ring(mx, sy, cw2, ph2, ph2 / 2, 1, WHITE_A(28)); text_draw(cert, mx + cw2 / 2, sy + (ph2 - text_line_height(19)) / 2, 19, 700, WHITE_A(230), 0, 0, ALIGN_CENTER); mx += cw2 + 10; }
    if (g && g->votes > 0) { char n[16], vb[64]; snprintf(n, sizeof n, "%d", g->votes); snprintf(vb, sizeof vb, "%s", T1("Based on {n} votes", "n", n)); text_draw(vb, mx, sy + (ph2 - text_line_height(19)) / 2, 19, 500, WHITE_A(180), 0, 0, ALIGN_LEFT); }
    if (age > 0) { const char *ex = T("Community guide, IMDb votes"); text_draw(ex, x + W - pad, sy + (ph2 - text_line_height(18)) / 2, 18, 500, WHITE_A(140), 0, 0, ALIGN_RIGHT); }
    float rowY = sy + 62, cardW = 276, cardH = 330, gap = (W - 2 * pad - PG_CATS * cardW) / (PG_CATS - 1);
    XRZ.cardY = rowY; XRZ.cardW = cardW; XRZ.cardH = cardH; XRZ.n = 0;
    if (!guideIn && asked) {
      float cx2 = x + W / 2, cy2 = rowY + cardH / 2;
      gfx_ring(cx2 - 18, cy2 - 18, 36, 36, 18, 3, WHITE_A(48));
      float ph = clock_ph(0.9) * 6.2832f; for (int q = 0; q <= 10; q++) { float an = ph - 2.356f + 1.5708f * q / 10; gfx_circle(cx2 + cosf(an) * 16.5f, cy2 + sinf(an) * 16.5f, 2, ACC2); }
    } else if (!g || !g->n) {
      text_draw(T("No parents guide votes yet"), x + pad, rowY + 40, 23, 500, WHITE_A(160), 0, W - 2 * pad, ALIGN_LEFT);
      if (desc && desc[0]) text_draw(desc, x + pad, rowY + 76, 20, 500, WHITE_A(135), 0, W - 2 * pad, ALIGN_LEFT);
    } else {
      for (int i = 0; i < PG_CATS && i < g->n; i++) {
        const ParCat *pc = &g->c[i];
        float cx2 = x + pad + i * (cardW + gap), cy2 = rowY;
        int foc = active && XR.zone == 0 && i == XR.idx; uint32_t col = pg_col(pc->lvl);
        XRZ.cardX[i] = cx2; XRZ.n = i + 1;
        gfx_rrect(cx2, cy2, cardW, cardH, 22, WHITE_A(foc ? 26 : 10));
        if (foc) gfx_rrect_v(cx2, cy2, cardW, cardH, 22, WHITE_A(16), WHITE_A(0));
        gfx_ring(cx2, cy2, cardW, cardH, 22, foc ? 1.8f : 1, foc ? col_alpha(col, 0.9f) : WHITE_A(24));
        if (foc) gfx_rrect(cx2 + cardW * 0.25f, cy2 + cardH + 4, cardW * 0.5f, 4, 2, col);
        if (pc->lvl > 0) gfx_rrect(cx2 + 18, cy2 + 18, cardW - 36, 4, 2, col_alpha(col, 0.9f));
        text_draw_wrapped(parental_cat_name(pc->cat), cx2 + 18, cy2 + (pc->lvl > 0 ? 32 : 18), cardW - 36, 2, 22, 700, WHITE_A(250), 0, ALIGN_LEFT, 28);
        if (pc->total > 0) {
          const char *lv = parental_level_name(pc->lvl); float lw = text_width(lv, 18, 700, 0) + 20;
          gfx_rrect(cx2 + 18, cy2 + 90, lw, 30, 15, col_alpha(col, pc->lvl > 0 ? 0.26f : 0.12f)); gfx_ring(cx2 + 18, cy2 + 90, lw, 30, 15, 1, col_alpha(col, pc->lvl > 0 ? 0.7f : 0.3f));
          text_draw(lv, cx2 + 18 + lw / 2, cy2 + 90 + (30 - text_line_height(18)) / 2, 18, 700, pc->lvl > 0 ? col : WHITE_A(190), 0, 0, ALIGN_CENTER);
          pg_meter(cx2 + 18, cy2 + 130, cardW - 36, pc->lvl, pc->score, col);
          char sb[64]; snprintf(sb, sizeof sb, "%.1f/10", pc->score);
          text_draw(sb, cx2 + 18, cy2 + 146, 16, 700, WHITE_A(190), 0, 0, ALIGN_LEFT);
          int pct = pc->total > 0 ? (int)(100.0f * pc->votes[pc->lvl] / pc->total + 0.5f) : 0;
          snprintf(sb, sizeof sb, "%d%%", pct); text_draw(sb, cx2 + cardW - 18, cy2 + 146, 16, 600, WHITE_A(145), 0, 0, ALIGN_RIGHT);
          float ey = cy2 + 174; int shown = 0;
          for (int e = 0; e < pc->nex && shown < 2 && ey < cy2 + cardH - 26; e++) {
            if (pc->ex[e].spoiler && !(rev & (1u << i))) { if (e == 0) { gfx_rrect(cx2 + 18, ey, cardW - 36, 28, 14, WHITE_A(16)); text_draw(T("Spoiler \xc2\xb7 OK to show"), cx2 + 18 + 12, ey + (28 - text_line_height(16)) / 2, 16, 600, WHITE_A(150), 0, 0, ALIGN_LEFT); ey += 34; } continue; }
            int nl = text_draw_wrapped(pc->ex[e].t, cx2 + 18, ey, cardW - 36, 2, 17, 500, WHITE_A(205), 0, ALIGN_LEFT, 23);
            ey += nl * 23 + 8; shown++;
          }
          if (!pc->nex) text_draw(T("No examples yet"), cx2 + 18, cy2 + 174, 17, 500, WHITE_A(120), 0, cardW - 36, ALIGN_LEFT);
        } else {
          text_draw(T("No votes yet"), cx2 + 18, cy2 + 96, 19, 500, WHITE_A(130), 0, cardW - 36, ALIGN_LEFT);
        }
      }
    }
  }
  /* ---- TAB 2: Structured Liquid-Glass Stream Diagnostics ---- */
  else {
    float gY = divY + 26, cw = (W - 2 * pad - 20) / 2, ch = 176;
    char lV[160] = "", lA[160] = "", lS[160] = "", lN[160] = "";
    if (H.fill_stream) H.fill_stream(lV, sizeof lV, lA, sizeof lA, lS, sizeof lS, lN, sizeof lN);
    const char *cTit[4] = { T("Video"), T("Audio"), T("Subtitles"), T("Network & Buffer") };
    const char *cIcn[4] = { "p_asp", "p_spk", "p_cc", "p_src" };
    const char *cVal[4] = { lV, lA, lS, lN };
    for (int i = 0; i < 4; i++) {
      float cx2 = x + pad + (i % 2) * (cw + 20), cy2 = gY + (i / 2) * (ch + 18);
      gfx_rrect(cx2, cy2, cw, ch, 22, WHITE_A(10));
      gfx_rrect_v(cx2, cy2, cw, ch, 22, WHITE_A(10), WHITE_A(0));
      gfx_ring(cx2, cy2, cw, ch, 22, 1.2f, WHITE_A(24));
      gfx_circle(cx2 + 38, cy2 + 40, 20, col_alpha(ACC, 0.22f));
      gfx_ring(cx2 + 18, cy2 + 20, 40, 40, 20, 1, col_alpha(ACC2, 0.50f));
      icon_draw(cIcn[i], cx2 + 27, cy2 + 29, 22, ACC2);
      text_draw(cTit[i], cx2 + 70, cy2 + 40 - text_line_height(21) / 2.0f, 21, 800, ACC2, 1.0f, cw - 90, ALIGN_LEFT);
      gfx_rect(cx2 + 22, cy2 + 72, cw - 44, 1, WHITE_A(16));
      text_draw_wrapped(cVal[i], cx2 + 24, cy2 + 88, cw - 48, 3, 23, 600, WHITE_A(240), 0, ALIGN_LEFT, 32);
      if (i == 3) {
        static float bHist[24]; static int bHead; static double bAt;
        double tn = app_now(), bCur = video_buffered_end() - video_time(); if (bCur < 0) bCur = 0;
        if (tn - bAt >= 0.45) { bAt = tn; bHist[bHead] = (float)bCur; bHead = (bHead + 1) % 24; }
        float bPeak = 10.0f; for (int q = 0; q < 24; q++) if (bHist[q] > bPeak) bPeak = bHist[q];
        float gx = cx2 + cw - 24 - 24 * 8, gy = cy2 + 22, gh = 34;
        for (int q = 0; q < 24; q++) {
          float v = bHist[(bHead + q) % 24];
          float bh = fmaxf(4.0f, fminf(gh, gh * v / bPeak));
          uint32_t bc = v >= 8.0f ? RGB(0x22, 0xc5, 0x5e) : v >= 2.5f ? RGB(0xf5, 0x9e, 0x0b) : RGB(0xef, 0x44, 0x44);
          gfx_rrect(gx + q * 8, gy + gh - bh, 5, bh, 2.5f, col_alpha(bc, 0.85f));
        }
      }
    }
  }
  gfx_offset_pop(); gfx_opacity_pop();
  if (xrQuoteOn) {
    float kw = 980, kh = 390, kx = (SB_W - kw) / 2, ky = SB_H - kh - 44;
    gfx_shadow(kx, ky + 12, kw, kh, 26, 36, BLACK_A(170));
    gfx_rrect(kx, ky, kw, kh, 26, RGBA(14, 13, 22, 248));
    gfx_ring(kx, ky, kw, kh, 26, 1.5f, col_alpha(ACC2, 0.72f));
    char ql[120]; snprintf(ql, sizeof ql, "%s: %s", T("Search subtitle quotes"), xrQuoteQ[0] ? xrQuoteQ : "\xe2\x80\xa6");
    text_draw(ql, kx + 28, ky + 20, 24, 700, WHITE_A(245), 0, kw - 56, ALIGN_LEFT);
    osk_draw(&xrOsk, kx + 24, ky + 66, kw - 48);
  }
}
