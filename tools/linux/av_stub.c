/* (development) the Linux preview (tools/build.sh linux): no AVFoundation, so the Mac preview's real playback is left
   out and its simulated video always used (SB_REAL_VIDEO stays 0) */
#include "core/video.h"
void av_rate(float r) { (void)r; } void av_load(const char *u) { (void)u; } void av_unload(void) {} void av_play(void) {} void av_pause(void) {} void av_seek(double s) { (void)s; } void av_rejoin(void) {}
double av_time(void) { return 0; } double av_duration(void) { return 0; } double av_buffered(void) { return 0; } VidState av_state(void) { return VID_IDLE; } const char *av_error(void) { return ""; } int av_live(void) { return 0; } int av_has_media(void) { return 0; }
int av_width(void) { return 0; } int av_height(void) { return 0; } double av_fps(void) { return 0; } void av_volume(int pct, int easeMs) { (void)pct; (void)easeMs; } int av_audio_tracks(VidTrack *o, int max) { (void)o; (void)max; return 0; } int av_audio_current(void) { return 0; } void av_select_audio(int idx) { (void)idx; }
void av_window(float x, float y, float w, float h) { (void)x; (void)y; (void)w; (void)h; } void av_crop(int sx, int sy, int sw, int sh, float dx, float dy, float dw, float dh) { (void)sx; (void)sy; (void)sw; (void)sh; (void)dx; (void)dy; (void)dw; (void)dh; } void av_pump(void) {}
#include <stdint.h>
void video_mac_radius(float r) { (void)r; } int av_edges(uint32_t *o) { (void)o; return 0; } void video_mac_underlay(void) {}
void video_mac_hole(float x, float y, float w, float h, float r, float a) { (void)x; (void)y; (void)w; (void)h; (void)r; (void)a; } int video_mac_real(void) { return 0; }
