/* gl_calltrace.h -- log every GL/EGL call the game makes (debug_log 2) */

#ifndef __GL_CALLTRACE_H__
#define __GL_CALLTRACE_H__

#include <stddef.h>
#include "so_util.h"

// Routes every gl* / egl* entry of the import table through trace stubs.
// Call last, after all other import hooks are in place.
void gl_calltrace_install(DynLibFunction *funcs, size_t num_funcs);
// Wraps a pointer returned by eglGetProcAddress (no-op when not installed).
void *gl_calltrace_wrap_proc(const char *name, void *real);
// Starts logging; stops by itself a few presented frames later.
void gl_calltrace_start(const char *why);
// Call on every presented frame.
void gl_calltrace_on_swap(void);

#endif
