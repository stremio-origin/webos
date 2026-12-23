#include "platform/mem.h"
#include <stdio.h>

/* a small read of a kernel file (no disk): fine once every few seconds on the main thread */
int plat_mem_free_mb(void) {
  FILE *f = fopen("/proc/meminfo", "r"); if (!f) return -1;
  char line[128]; long avail = -1, mfree = 0, buf = 0, cached = 0, srec = 0; int gotFree = 0;
  while (fgets(line, sizeof line, f)) {
    long v;
    if (sscanf(line, "MemAvailable: %ld kB", &v) == 1) { avail = v; break; }
    else if (sscanf(line, "MemFree: %ld kB", &v) == 1) { mfree = v; gotFree = 1; }
    else if (sscanf(line, "Buffers: %ld kB", &v) == 1) buf = v;
    else if (sscanf(line, "Cached: %ld kB", &v) == 1) cached = v;
    else if (sscanf(line, "SReclaimable: %ld kB", &v) == 1) srec = v;
  }
  fclose(f);
  if (avail >= 0) return (int)(avail / 1024);
  return gotFree ? (int)((mfree + buf + cached + srec) / 1024) : -1;
}
void plat_mem_self(int *rssMb, int *swapMb) {
  *rssMb = *swapMb = -1; FILE *f = fopen("/proc/self/status", "r"); if (!f) return;
  char line[128]; long kb; while (fgets(line, sizeof line, f)) { if (sscanf(line, "VmRSS: %ld kB", &kb) == 1) *rssMb = (int)(kb / 1024); else if (sscanf(line, "VmSwap: %ld kB", &kb) == 1) *swapMb = (int)(kb / 1024); }
  fclose(f);
}
