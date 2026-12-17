#!/usr/bin/env python3
"""Exercise production CMv4.0 diagnostic formatting, gates and counter snapshots
with deterministic host-side stubs. The ARM package is built separately."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[2]
player = (root / "src/screens/player.c").read_text()
proxy = (root / "src/core/hproxy.c").read_text()
gates = player[player.index("static int dv7_wanted_reason("):
               player.index("static int aud_copyable(")]
lines = player[player.index("  /* The file profile and TV's HDR label"):
               player.index("  if (n < max) { VidTrack a[16]; int na = aud_list")]
stats = proxy[proxy.index("void hls_conv_cmv_stats("):proxy.index("static void conv_unref(")]
record = proxy[proxy.index("    if (c->flags & SBD_CMV40) {", proxy.index("static void conv_serve")):
               proxy.index("    c->rd.stop = &c->dead;", proxy.index("static void conv_serve"))]
pre = r'''
#include <assert.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include "core/hproxy.h"
#include "core/sbdts.h"
typedef struct { atomic_int value; } CmvPolicy;
typedef struct { int flags; HlsCmvStats cmv; CmvPolicy *policy; } Conv;
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static Conv *conv;
static struct {
 int isTrailer, isHls; char url[128];
 struct { int cmvFallback, cmv40, conv; HlsCmvStats cmvAttempt; char cmvReason[96]; } dts;
} P;
static int enabled, profile, el_flag, available, dv7, hevc_ok, dtsless, lesson, capDV, fallback;
static const char *error;
static void *mkv = &P;
typedef struct { int dv; } TvCaps;
static TvCaps caps;
static int dv_cmv40_enabled(void) { return enabled; }
int hls_conv_available(void) { return available; }
static const char *store_get(const char *k, const char *d) { (void)k;(void)d; return dv7?"true":"false"; }
static int best_learned(const char *k) { return !strcmp(k,"hlsHevcOk")?hevc_ok:lesson; }
static int best_tv_lacks_dts(void) { return dtsless; }
static const TvCaps *best_caps(void) { caps.dv=capDV; return &caps; }
static const char *dv_lesson(int p) { return p==5?"dv5Hls":"dv81Hls"; }
static int mkv_dovi(void *m, int *el) { (void)m;*el=el_flag;return profile; }
#define MKV_FALLBACK 5
static int mkv_state(void *m) { (void)m;return fallback?MKV_FALLBACK:0; }
static const char *mkv_error(void *m) { (void)m;return error; }
'''
post = r'''
static char out[11][120];
static Conv testconv;
static void reset(void) {
 memset(&P,0,sizeof P); memset(&testconv,0,sizeof testconv); conv=&testconv; testconv.flags=SBD_CMV40;
 strcpy(P.url,"http://test/DV-4000.mkv"); enabled=available=dv7=capDV=1;
 profile=8; el_flag=fallback=dtsless=0; hevc_ok=lesson=-1; error="norange";
}
static void expect(const char *text) {
 memset(out,0,sizeof out); int n=render(out,11); assert(n<=11);
 for(int i=0;i<n;i++) if(strstr(out[i],text)) return;
 fprintf(stderr,"Expected '%s', got:\n",text); for(int i=0;i<n;i++) fprintf(stderr,"%s\n",out[i]); assert(0);
}
int main(void) {
 reset(); assert(dv7_wanted()==8);
 /* A completed output credits its RPUs, aborted output does not. A later
    conversion owns its own counters, even if a retired worker finishes. */
 sbd_stats segment = {.cmvAdded=8,.cmvKept=3,.cmvFailed=2};
 record_run(&testconv,1,segment); record_run(&testconv,0,segment);
 HlsCmvStats observed; hls_conv_cmv_stats(&observed);
 assert(observed.appended==8 && observed.unchanged==3 && observed.failed==2 && observed.completed==1 && observed.incomplete==1);
 Conv other={.flags=SBD_CMV40}; conv=&other; record_run(&testconv,1,segment);
 hls_conv_cmv_stats(&observed); assert(observed.appended==0 && observed.completed==0);
 reset();
 enabled=0; expect("CMv4.0  off"); enabled=1;
 dv7=0; expect("Blu-ray DV setting off"); dv7=1;
 lesson=0; expect("DV HLS previously refused"); lesson=-1;
 hevc_ok=0; expect("HEVC HLS previously refused"); hevc_ok=-1;
 capDV=0; expect("TV DV capability not detected"); capDV=1;
 available=0; expect("converter unavailable"); available=1;
 profile=-1; fallback=1; expect("not applied: norange"); profile=8;fallback=0;
 strcpy(P.dts.cmvReason,"no eligible audio track"); expect("no eligible audio track"); P.dts.cmvReason[0]=0;
 P.dts.cmv40=1; P.dts.conv=1; expect("opening converter");
 P.dts.conv=2; expect("awaiting completed output");
 testconv.cmv=(HlsCmvStats){.completed=1}; expect("no RPUs processed");
 testconv.cmv.unchanged=50; expect("RPUs native/unchanged");
 testconv.cmv.failed=3; expect("RPU append failed");
 testconv.cmv.appended=100; expect("append confirmed; RPU failures");
 expect("+100 added / 50 kept / 3 failed");
 testconv.cmv.failed=0; expect("append confirmed");
 CmvPolicy policy={.value=CMV_L2}; testconv.policy=&policy; P.dts.cmv40=2; expect("auto: stopped on L2");
 atomic_store(&policy.value, CMV_NATIVE); expect("auto: stopped on native CMv4");
 atomic_store(&policy.value, CMV_UNKNOWN); expect("auto: bypass (unverified RPU)");
 testconv.policy=NULL;
 hls_conv_cmv_stats(&P.dts.cmvAttempt); P.dts.cmvFallback=1; P.dts.cmv40=0;
 strcpy(P.dts.cmvReason,"TV did not report Dolby Vision"); conv=NULL;
 expect("fallback: no append"); expect("+100 added / 50 kept / 0 failed"); expect("TV did not report Dolby Vision");
 HlsCmvStats st={1,1,1,1,1,0}; hls_conv_cmv_stats(&st);
 assert(st.appended==0 && st.unchanged==0 && st.failed==0 && st.completed==0 && st.incomplete==0);
 reset(); testconv.flags=0; testconv.cmv.appended=99; hls_conv_cmv_stats(&st); assert(st.appended==0);
 /* Respect the caller's row limit. */
 memset(out,'x',sizeof out); assert(render(out,1)==1 && out[1][0]=='x');
 assert(render(out,0)==0);
 puts("PASS: actual diagnostic gates, pending/confirmed/native/failed cases, preserved fallback counters, inactive snapshot and row bounds");
 return 0;
}
'''
with tempfile.TemporaryDirectory() as td:
    src=Path(td)/"diagnostics.c"; exe=Path(td)/"diagnostics"
    src.write_text(pre+stats+"\nstatic void record_run(Conv *c, int complete, sbd_stats st) {\n"+record+"\n}\n"+gates+"\nstatic int render(char (*out)[120], int max) { int n=0;\n"+lines+"\nreturn n;\n}\n"+post)
    subprocess.run(["cc","-std=c11","-Wall","-Wextra","-I",str(root/"src"),str(src),"-pthread","-o",str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
