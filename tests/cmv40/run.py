#!/usr/bin/env python3
"""Host tests of the actual C packet rewriter with deterministic mock Rust FFI.
Rust tests separately exercise real RPU serialization (cargo test --locked).
No FFmpeg or TV needed for these packet routing/bounds tests.
"""
import os
import pathlib
import subprocess
import tempfile

root = pathlib.Path(__file__).resolve().parents[2]
src = (root / "tools/dts/sbdts.c").read_text()
start = src.index("static const uint8_t *next_sc")
end = src.index("/* the descriptors for the video", start)
rewrite = src[start:end]
pre = r'''
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include <assert.h>
#include <stdio.h>
#include "core/sbdts.h"
struct SbdSrc { int dv81, cmv40; atomic_int *cmvPolicy; uint8_t *nal; size_t nalCap; sbd_stats *st; };
static int alloc_budget = -1;
static void *av_realloc(void *p, size_t n) {
  if (alloc_budget == 0) return NULL;
  if (alloc_budget > 0) --alloc_budget;
  return realloc(p,n);
}
static int calls, conversions;
static ptrdiff_t sbdovi_cmv40(const uint8_t *src, size_t len, uint8_t *dst, size_t cap,
                              int to81, int policy, int *status) {
  calls++;
  if (len < 3 || src[2] == 0xfe || cap < len + 2) { *status = -1; return -1; }
  if (policy && (src[2] == 0xfc || src[2] == 0xfd || (src[2] == 0xfb && policy == 1))) { *status = src[2] == 0xfc ? 2 : src[2] == 0xfd ? 3 : 4; return 0; }
  if (src[2] == 0xfd && !to81) { *status = 0; return 0; }
  memcpy(dst,src,len);
  if (to81) dst[2] = 0x81;
  if (src[2] == 0xfd) { *status = 0; return len; }
  dst[len] = 0xaa; dst[len+1] = 0xbb; *status = 1; return len+2;
}
static ptrdiff_t sbdovi_to81(const uint8_t *src,size_t len,uint8_t *dst,size_t cap) {
  conversions++;
  if (len < 3 || cap < len) return -1;
  memcpy(dst,src,len); dst[2] = 0x81; return len;
}
'''
post = r'''
static void reset(SbdSrc *s, int p7, int append) {
  memset(s->st,0,sizeof(*s->st)); s->dv81=p7; s->cmv40=append;
  calls=conversions=0; alloc_budget=-1;
}
int main(void) {
  sbd_stats st={0}; SbdSrc s={.st=&st}; int n=0;
  /* Three-/four-byte start codes, leading zero, slices, SEI, non-base
     RPU, and two base-layer RPUs (one native, one legacy). */
  const uint8_t mixed[]={0,0,0,0,1,0x26,1,0x88,
    0,0,1,0x7c,1,0x12,0,0,0,1,0x4e,1,0x77,
    0,0,1,0x7c,1,0xfd,0,0,1,0x7c,9,0x56,0,0,1,0x02,1,0x55};
  const uint8_t expected[]={0,0,0,0,1,0x26,1,0x88,
    0,0,1,0x7c,1,0x12,0xaa,0xbb,0,0,0,1,0x4e,1,0x77,
    0,0,1,0x7c,1,0xfd,0,0,1,0x7c,9,0x56,0,0,1,0x02,1,0x55};
  reset(&s,0,1);
  assert(dv_frame(&s,mixed,sizeof mixed,&n)==1);
  assert(n==sizeof expected && !memcmp(s.nal,expected,n));
  assert(calls==2 && conversions==0 && st.cmvAdded==1 && st.cmvKept==1);
  /* Native, malformed and non-DV alone leave the incoming packet untouched. */
  const uint8_t native[]={0,0,1,0x7c,1,0xfd};
  reset(&s,0,1); assert(!dv_frame(&s,native,sizeof native,&n)); assert(st.cmvKept==1);
  const uint8_t bad[]={0,0,1,0x7c,1,0xfe};
  reset(&s,0,1); assert(!dv_frame(&s,bad,sizeof bad,&n)); assert(st.cmvFailed==1);
  const uint8_t hdr[]={0,0,1,0x26,1,0x99};
  reset(&s,0,1); assert(!dv_frame(&s,hdr,sizeof hdr,&n)); assert(!calls);
  /* P7: old converter when disabled; EL removed, base retained. */
  const uint8_t p7[]={0,0,1,0x26,1,0x88,0,0,1,0x7e,1,0x44,0,0,1,0x7c,1,0x12};
  const uint8_t old[]={0,0,0,1,0x26,1,0x88,0,0,0,1,0x7c,1,0x81};
  reset(&s,1,0); assert(dv_frame(&s,p7,sizeof p7,&n)); assert(n==sizeof old && !memcmp(s.nal,old,n));
  assert(st.elDropped==1 && st.rpuOk==1 && calls==0 && conversions==1);
  reset(&s,1,1); assert(dv_frame(&s,p7,sizeof p7,&n));
  assert(n==sizeof old+2 && !memcmp(s.nal,old,sizeof old) && s.nal[n-2]==0xaa);
  assert(st.elDropped==1 && st.rpuOk==1 && st.cmvAdded==1 && calls==1 && conversions==0);
  reset(&s,1,1); assert(dv_frame(&s,bad,sizeof bad,&n)); assert(st.cmvFailed==1 && st.rpuOk==1 && conversions==1);
  /* Mixed legacy + invalid: failed RPU survives verbatim if a neighbor changes. */
  const uint8_t mixedbad[]={0,0,1,0x7c,1,0x12,0,0,1,0x7c,1,0xfe};
  const uint8_t mixedbadout[]={0,0,1,0x7c,1,0x12,0xaa,0xbb,0,0,1,0x7c,1,0xfe};
  reset(&s,0,1); assert(dv_frame(&s,mixedbad,sizeof mixedbad,&n)); assert(n==sizeof mixedbadout && !memcmp(s.nal,mixedbadout,n));
  /* Dynamic growth past the original fixed extra space. */
  const int count=4000;
  uint8_t *large=malloc(count*6);
  for(int i=0;i<count;i++) memcpy(large+i*6,mixedbad,6);
  reset(&s,0,1); assert(dv_frame(&s,large,count*6,&n)); assert(n==count*8 && st.cmvAdded==count);
  for(int i=0;i<count;i++) assert(!memcmp(s.nal+i*8,mixedbadout,8));
  free(large);
  /* Failed allocations cannot emit partially rewritten packets. */
  free(s.nal); s.nal=NULL; s.nalCap=0;
  reset(&s,0,1); alloc_budget=0; n=-123;
  assert(!dv_frame(&s,mixed,sizeof mixed,&n)); assert(n==-123 && st.cmvAdded==0);
  /* Policy ownership is independent of segment stats and converter instance. */
  atomic_int policy = ATOMIC_VAR_INIT(CMV_PENDING);
  s.cmvPolicy=&policy; reset(&s,0,1);
  const uint8_t legacy[]={0,0,1,0x7c,1,0x12}, l2[]={0,0,1,0x7c,1,0xfc};
  assert(dv_frame(&s,legacy,sizeof legacy,&n)); assert(atomic_load(&policy)==CMV_APPEND);
  reset(&s,0,1); assert(!dv_frame(&s,l2,sizeof l2,&n)); assert(atomic_load(&policy)==CMV_L2);
  SbdSrc restarted={.st=&st,.cmvPolicy=&policy}; reset(&restarted,0,1);
  assert(!dv_frame(&restarted,legacy,sizeof legacy,&n)); assert(!calls && st.cmvKept==1);
  reset(&restarted,1,1); assert(dv_frame(&restarted,p7,sizeof p7,&n)); assert(st.rpuOk==1 && conversions==1 && !calls);
  free(restarted.nal);
  atomic_store(&policy,CMV_PENDING); reset(&s,0,1);
  assert(!dv_frame(&s,native,sizeof native,&n)); assert(atomic_load(&policy)==CMV_NATIVE);
  assert(!dv_frame(&s,legacy,sizeof legacy,&n)); assert(calls==1);
  atomic_store(&policy,CMV_PENDING); reset(&s,0,1);
  assert(!dv_frame(&s,l2,sizeof l2,&n)); assert(atomic_load(&policy)==CMV_L2);
  atomic_store(&policy,CMV_PENDING); reset(&s,0,1);
  assert(!dv_frame(&s,bad,sizeof bad,&n)); assert(atomic_load(&policy)==CMV_UNKNOWN);
  free(s.nal);
  puts("PASS: packet routing, unchanged native/invalid/HDR, P7 off/on and fallback, growth, allocation failure");
  return 0;
}
'''
with tempfile.TemporaryDirectory() as tmp:
    source = pathlib.Path(tmp) / "test.c"
    exe = pathlib.Path(tmp) / "test"
    source.write_text(pre + rewrite + post)
    subprocess.run([os.environ.get("CC", "cc"), "-std=c11", "-O1", "-g",
                    "-Wall", "-Wextra", "-Werror",
                    "-fsanitize=undefined", "-fno-sanitize-recover=all",
                    "-I", str(root/"src"), str(source), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
