/* cc -std=c11 -D_GNU_SOURCE -Isrc -Itests/picsubs/fakesdl tests/app_paths/test.c -o /tmp/test-app-paths */
#include "core/app_paths.h"
#include <assert.h>

int main(void) {
  char path[128];
  const char *bases[] = { "/app", "/app/" };
  for (int i = 0; i < 2; i++) {
    app_path(path, sizeof path, bases[i], "assets");
    assert(!strcmp(path, "/app/assets"));
    setenv("PICSUBS_LIB_DIR", bases[i], 1);
    app_library_path(path, sizeof path, SB_ENGINE_LIB);
    assert(!strcmp(path, "/app/" SB_ENGINE_LIB));
    app_library_path(path, sizeof path, SB_DTS_LIB);
    assert(!strcmp(path, "/app/" SB_DTS_LIB));
  }
  app_path(path, sizeof path, NULL, "file");
  assert(!strcmp(path, "file"));
  app_path(path, sizeof path, "/", "data");
  assert(!strcmp(path, "/data"));
  app_path(path, 5, "/app", "data");
  assert(!path[0]);
}
