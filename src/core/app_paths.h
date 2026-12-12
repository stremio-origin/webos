#ifndef SB_APP_PATHS_H
#define SB_APP_PATHS_H

#include <stdio.h>
#include <string.h>
#include <SDL2/SDL.h>

/* SDL-webOS can return the app directory without a trailing slash. */
static inline void app_path(char *out, size_t cap, const char *base, const char *name) {
  size_t n = base ? strlen(base) : 0;
  int len = snprintf(out, cap, "%s%s%s", base ? base : "", n && base[n - 1] != '/' ? "/" : "", name);
  if (cap && (len < 0 || (size_t)len >= cap)) out[0] = 0;
}

static inline void app_library_path(char *out, size_t cap, const char *name) {
  char *base = SDL_GetBasePath();
  app_path(out, cap, base, name);
  SDL_free(base);
}

#ifdef __APPLE__
#define SB_DTS_LIB "libsbdts.dylib"
#define SB_ENGINE_LIB "libsbengine.dylib"
#else
#define SB_DTS_LIB "libsbdts.so"
#define SB_ENGINE_LIB "libsbengine.so"
#endif

#endif
