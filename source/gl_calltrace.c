/* gl_calltrace.c -- log every GL/EGL call the game makes (debug_log 2)
 *
 * Under kaiHEN a CPU fault kills the process without any handler running, so
 * the only evidence of a crash is the last line written to debug.log. With
 * `debug_log 2`, every gl* / egl* import (and every pointer handed out by
 * eglGetProcAddress) is routed through a stub in gl_calltrace_stubs.s that logs
 * the call *before* it runs. Logging starts when OrigInitialize returns (the
 * loading phase alone makes tens of thousands of calls) and stops a few
 * presented frames later.
 */

#include <stdio.h>
#include <string.h>
#include <switch.h>

#include "config.h"
#include "gl_calltrace.h"
#include "util.h"

#define GLCT_MAX 1024          // must match .rept in gl_calltrace_stubs.s
#define GLCT_FRAMES_AFTER 3    // presented frames to keep tracing after start
#define GLCT_MAX_LINES 300000  // hard cap

extern const uint32_t gl_calltrace_stubs[];

static const char *glct_name[GLCT_MAX];
static uintptr_t glct_real[GLCT_MAX];
static int glct_count;
static Mutex glct_mutex;

static volatile int glct_enabled;  // stubs installed (debug_log 2)
static volatile int glct_active;   // logging right now
static volatile int glct_swaps_left = -1;
static volatile unsigned glct_lines;
// window mode (gl_trace_frame N): trace GLCT_WINDOW_FRAMES frames starting at the Nth
// swap, into gltrace.log (works with debug_log 0)
#define GLCT_WINDOW_FRAMES 2
#define GLCT_WINDOW_MAX_LINES 120000
static FILE *glct_file;
static int glct_swap_counter;

uintptr_t gl_calltrace_log(unsigned idx, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3)
{
  if (glct_active && glct_lines < GLCT_MAX_LINES)
  {
    glct_lines++;
    if (glct_file)
    {
      if (glct_lines < GLCT_WINDOW_MAX_LINES)
        fprintf(glct_file, "%s(%lx, %lx, %lx, %lx)\n", glct_name[idx], a0, a1, a2, a3);
    }
    else
      debugPrintf("glcall %s(%lx, %lx, %lx, %lx)\n", glct_name[idx], a0, a1, a2, a3);
  }
  return glct_real[idx];
}

static uintptr_t glct_add(const char *name, uintptr_t real)
{
  uintptr_t out = real;
  mutexLock(&glct_mutex);
  // the same pointer may be requested many times: reuse its stub
  for (int i = 0; i < glct_count; i++)
    if (glct_real[i] == real && !strcmp(glct_name[i], name))
    {
      out = (uintptr_t)&gl_calltrace_stubs[2 * i];
      mutexUnlock(&glct_mutex);
      return out;
    }
  if (glct_count < GLCT_MAX)
  {
    glct_name[glct_count] = name;
    glct_real[glct_count] = real;
    out = (uintptr_t)&gl_calltrace_stubs[2 * glct_count];
    glct_count++;
  }
  mutexUnlock(&glct_mutex);
  return out;
}

void gl_calltrace_install(DynLibFunction *funcs, size_t num_funcs)
{
  int n = 0;
  for (size_t i = 0; i < num_funcs; i++)
  {
    const char *s = funcs[i].symbol;
    if (!funcs[i].func || (strncmp(s, "gl", 2) && strncmp(s, "egl", 3)))
      continue;
    funcs[i].func = glct_add(s, funcs[i].func);
    n++;
  }
  glct_enabled = 1;
  debugPrintf("gl_calltrace: %d GL/EGL imports routed through trace stubs (%d slots used)\n", n, glct_count);
}

void *gl_calltrace_wrap_proc(const char *name, void *real)
{
  if (!glct_enabled || !real || !name)
    return real;
  // eglGetProcAddress names come from the game's string table: keep our copy
  return (void *)glct_add(strdup(name), (uintptr_t)real);
}

void gl_calltrace_start(const char *why)
{
  if (!glct_enabled || glct_active || config.gl_trace_frame > 0)
    return;
  glct_swaps_left = GLCT_FRAMES_AFTER;
  glct_active = 1;
  debugPrintf("gl_calltrace: START (%s) - logging every GL/EGL call\n", why);
}

void gl_calltrace_on_swap(void)
{
  if (config.gl_trace_frame > 0 && glct_enabled)
  {
    glct_swap_counter++;
    if (!glct_active && glct_swap_counter == config.gl_trace_frame)
    {
      glct_file = fopen("gltrace.log", "w");
      if (glct_file)
      {
        glct_lines = 0;
        glct_swaps_left = GLCT_WINDOW_FRAMES;
        fprintf(glct_file, "# gl trace starting at swap %d; '--- swap ---' separates frames\n", glct_swap_counter);
        glct_active = 1;
      }
    }
    else if (glct_active && glct_file)
    {
      fprintf(glct_file, "--- swap ---\n");
      if (--glct_swaps_left <= 0)
      {
        glct_active = 0;
        fprintf(glct_file, "# stop after %u calls\n", glct_lines);
        fclose(glct_file);
        glct_file = NULL;
      }
    }
    return;
  }
  if (!glct_active || glct_swaps_left < 0)
    return;
  debugPrintf("gl_calltrace: frame presented (%d left)\n", glct_swaps_left);
  if (--glct_swaps_left <= 0)
  {
    glct_active = 0;
    debugPrintf("gl_calltrace: STOP after %u calls\n", glct_lines);
  }
}
