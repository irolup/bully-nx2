/* config.h -- global configuration and config file handling
 *
 * Copyright (C) 2021 fgsfds, Andy Nguyen, givethesourceplox
 *
 * This software may be modified and distributed under the terms
 * of the MIT license.  See the LICENSE file for details.
 */

#ifndef __CONFIG_H__
#define __CONFIG_H__

// The 64-bit Bully runtime streams much heavier mesh/audio/script data than the
// original Vita-era ports this loader started from. Give newlib a larger heap
// budget so medium-sized refcounted mesh buffers don't fail late during area
// transitions and cutscene setup.
#define MEMORY_MB 1024

// Address space kept for the mapped libBully.so image. Everything else in the
// process heap goes to newlib, since the game, Mesa and OpenAL all allocate
// from there and a fixed 1 GB cap ran out during long sessions/missions.
#define SO_HEAP_RESERVE_MB 128

#define SO_NAME "libBully.so"
#define CONFIG_NAME "config.txt"
#define LOG_NAME "debug.log"

// Compile-time: mirror log output to stdout/nxlink (development builds only).
#define DEBUG_LOG 0

// actual screen size
extern int screen_width;
extern int screen_height;

typedef struct {
  int screen_width;
  int screen_height;
  int clarity;
  int shadows;
  int trilinear_filter;
  int disable_mipmaps;
  int nintendo_button_glyphs;
  int timing_workaround_ms;
  int debug_log;
  int fps_log;
  int fps_limit; // 0 = game default (30), else engine frame cap in fps
  int cpu_mhz, gpu_mhz, mem_mhz; // 0 = system, -1 = highest, N = MHz
  int read_cache;     // 1 = 128 KB block cache shared by all archive handles
  int gl_trace_frame; // >0: trace every GL call for 2 frames from this swap number -> gltrace.log
  int depth_feedback_fix; // 1: sample a copy of the scene depth when the game reads it while attached (feedback loop)
  int shadow_mask_fbo; // 1: draw the shadow mask through a private FBO (mask = COLOR_ATTACHMENT0) instead of ATTACHMENT1
  int shadow_invert;  // 1: shadow mask = 1 - shadow lookup (mask currently marks the lit areas)
  int depth_remap_fix; // 1: undo the doubled depth remap of Zink/NVK (stored depth = 0.5 + 0.5*z) in the game shaders that read depth
  int shadow_map_fix; // 1: make the 2048 shadow map a complete texture with hardware depth compare (Mesa is strict)
  int highp_shaders;  // 1: rewrite mediump/lowp to highp in the game shaders (Mesa may use fp16 for mediump)
  int scene_res;      // 3D scene resolution: 2 = native (default), 1 = medium, 0 = 800x450
  int gl_diag;        // 1: log shader compile/link and framebuffer failures -> gl_diag.log
  int stall_log; // 1 = stall.log: thread snapshots while frames stop
  int main_hz; // rate of the main-thread implOnDrawFrame loop
  int shader_cache;
  int cpu_boost;
  int gl_thread;
  int audio_quality;
  int phone_mode;
  int anisotropy;
  char mod_file[0x100];
} Config;

extern Config config;

int read_config(const char *file);
int write_config(const char *file);

#endif
