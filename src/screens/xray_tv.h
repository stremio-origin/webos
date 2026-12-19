/* X-Ray 2.5 TV Hub overlay (webOS, player mode 8):
   Overview & Cast + Actor Filmography drill-down & title jump,
   Scenes/Chapters + Subtitle Quote Search (OSK), Stream Diagnostics + Live Buffer Sparkline,
   Parents Guide, and BYOK AI Companion. Extracted from screens/player.c. */
#ifndef SB_XRAY_TV_H
#define SB_XRAY_TV_H
#include <stddef.h>
#include "core/json.h"
#include "core/parental.h"

typedef struct {
  int   (*is_open)(void);
  int   (*is_active)(void);
  void  (*on_open)(void);
  void  (*on_close)(void);
  void  (*nudge)(int key);
  float (*nudge_x)(void);
  float (*nudge_y)(void);
  void  (*seek_to)(double t);
  void  (*jump_title)(const char *type, const char *id, const char *name, const char *poster);
  int   (*sub_search)(const char *q, int max, double *times, char (*lines)[96]);
  int   (*has_subs)(void);
  int   (*fill_scenes)(int max, double *times, char (*names)[96], int *kinds, int *curIdx);
  void  (*fill_stream)(char *v, size_t vc, char *a, size_t ac, char *s, size_t sc, char *n, size_t nc);
  void  (*meta_info)(const char **type, const char **id, const char **vid, const char **name,
                     const char **year, const char **epTitle, int *season, int *episode,
                     const char **genre, double *duration, const cJSON **meta, const cJSON **videos);
  void  (*pg_state)(const ParGuide **g, int *certAge, const char **cert, const char **desc,
                    int *guideIn, int *asked, unsigned **revealPtr);
} XrayTvHost;

void xray_tv_bind(const XrayTvHost *host);
void xray_tv_open(void);
void xray_tv_close(void);
void xray_tv_hide_instant(void);
void xray_tv_reset(void);
void xray_tv_tick(float dt);
void xray_tv_key(int k);
void xray_tv_ptr(float x, float y, int down);
void xray_tv_draw(void);

#endif
