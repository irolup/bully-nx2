/* config.c -- simple configuration parser
 *
 * Copyright (C) 2021 Andy Nguyen, fgsfds, givethesourceplox
 *
 * This software may be modified and distributed under the terms
 * of the MIT license.  See the LICENSE file for details.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "config.h"

#define CONFIG_VARS                                                            \
  CONFIG_VAR_INT(screen_width);                                                \
  CONFIG_VAR_INT(screen_height);                                               \
  CONFIG_VAR_INT(clarity);                                                     \
  CONFIG_VAR_INT(shadows);                                                     \
  CONFIG_VAR_INT(trilinear_filter);                                            \
  CONFIG_VAR_INT(disable_mipmaps);                                             \
  CONFIG_VAR_INT(nintendo_button_glyphs);                                      \
  CONFIG_VAR_INT(timing_workaround_ms);                                        \
  CONFIG_VAR_INT(debug_log);                                                   \
  CONFIG_VAR_INT(fps_log);                                                     \
  CONFIG_VAR_INT(main_hz);                                                     \
  CONFIG_VAR_INT(fps_limit);                                                   \
  CONFIG_VAR_INT(stall_log);                                                   \
  CONFIG_VAR_INT(read_cache);                                                  \
  CONFIG_VAR_INT(gl_trace_frame);                                              \
  CONFIG_VAR_INT(gl_diag);                                                     \
  CONFIG_VAR_INT(scene_res);                                                   \
  CONFIG_VAR_INT(highp_shaders);                                               \
  CONFIG_VAR_INT(shadow_map_fix);                                              \
  CONFIG_VAR_INT(depth_remap_fix);                                                \
  CONFIG_VAR_INT(shadow_invert);                                                \
  CONFIG_VAR_INT(shadow_mask_fbo);                                                \
  CONFIG_VAR_INT(depth_feedback_fix);                                               \
  CONFIG_VAR_INT(cpu_mhz);                                                     \
  CONFIG_VAR_INT(gpu_mhz);                                                     \
  CONFIG_VAR_INT(mem_mhz);                                                     \
  CONFIG_VAR_INT(shader_cache);                                                \
  CONFIG_VAR_INT(cpu_boost);                                                   \
  CONFIG_VAR_INT(gl_thread);                                                   \
  CONFIG_VAR_INT(audio_quality);                                               \
  CONFIG_VAR_INT(phone_mode);                                                  \
  CONFIG_VAR_INT(anisotropy);                                                  \
  CONFIG_VAR_STR(mod_file);

Config config;

// actual screen size that is in use right now
int screen_width = 960;
int screen_height = 540;

static inline void parse_var(const char *name, const char *value) {
#define CONFIG_VAR_INT(var)                                                    \
  if (!strcmp(name, #var)) {                                                   \
    config.var = atoi(value);                                                  \
    return;                                                                    \
  }
#define CONFIG_VAR_FLOAT(var)                                                  \
  if (!strcmp(name, #var)) {                                                   \
    config.var = atof(value);                                                  \
    return;                                                                    \
  }
#define CONFIG_VAR_STR(var)                                                    \
  if (!strcmp(name, #var)) {                                                   \
    strlcpy(config.var, value, sizeof(config.var));                            \
    return;                                                                    \
  }
  CONFIG_VARS
#undef CONFIG_VAR_INT
#undef CONFIG_VAR_FLOAT
#undef CONFIG_VAR_STR
}

int read_config(const char *file) {
  char line[1024] = {0};

  memset(&config, 0, sizeof(Config));
  config.screen_width = -1; // auto
  config.screen_height = -1;
  config.clarity = 2; // High
  config.shadows = 0; // Off by default (costs GPU time); 1 = Low is tested and works, 2-3 untested
  config.trilinear_filter = 1;
  config.disable_mipmaps = 0;
  config.nintendo_button_glyphs = 1;
  config.timing_workaround_ms = -1; // off (the old auto delay caused multi-second stalls)
  config.debug_log = 0;
  config.fps_log = 1;
  config.main_hz = 60;
  config.fps_limit = 60;
  config.stall_log = 0;
  config.read_cache = 0;
  config.gl_trace_frame = 0;
  config.gl_diag = 0;
  config.scene_res = 2;
  config.highp_shaders = 1;
  config.shadow_map_fix = 1;
  config.depth_remap_fix = 1;
  config.shadow_invert = 1;
  config.shadow_mask_fbo = 1;
  config.depth_feedback_fix = 1;
  config.clarity = 0;
  config.cpu_mhz = 0;  // system (measured: highest gives no fps gain, costs heat)
  config.gpu_mhz = 0;  // system default
  config.mem_mhz = 0;  // system default
  config.shader_cache = 1;
  config.cpu_boost = 0;
  config.gl_thread = 0;
  config.audio_quality = 1;
  config.phone_mode = 0;
  config.anisotropy = 8;

  FILE *f = fopen(file, "r");
  if (f == NULL)
    return -1;

  // parse lines of the forms
  // <spaces> # <whatever> \n
  // <spaces> NAME <spaces> VALUE <spaces> \n
  do {
    char *name = NULL, *value = NULL, *tmp = NULL;
    if (fgets(line, sizeof(line), f) != NULL) {
      name = line;
      // trim name
      while (*name && isspace((int)*name))
        ++name;
      if (name[0] == '#')
        continue; // skip comments
      for (tmp = name; *tmp && !isspace((int)*tmp); ++tmp)
        ;
      // if tmp points to the end of the string, there's no value to parse
      if (*tmp != 0) {
        *tmp = 0;
        // value is next; trim value
        for (value = tmp + 1; *value && isspace((int)*value); ++value)
          ;
        for (tmp = value + strlen(value) - 1; isspace((int)*tmp); --tmp)
          *tmp = 0;
        // got key value pair
        parse_var(name, value);
      }
    }
  } while (!feof(f));

  fclose(f);

  return 0;
}

int write_config(const char *file) {
  FILE *f = fopen(file, "w");
  if (f == NULL)
    return -1;

#define CONFIG_VAR_INT(var) fprintf(f, "%s %d\n", #var, config.var)
#define CONFIG_VAR_FLOAT(var) fprintf(f, "%s %g\n", #var, config.var)
#define CONFIG_VAR_STR(var)                                                    \
  if (config.var[0])                                                           \
  fprintf(f, "%s %s\n", #var, config.var)
  CONFIG_VARS
#undef CONFIG_VAR_INT
#undef CONFIG_VAR_FLOAT
#undef CONFIG_VAR_STR

  fclose(f);

  return 0;
}
