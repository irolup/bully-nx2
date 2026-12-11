/* thread_sampler.h -- periodic snapshots of every thread (debug_log >= 1) */

#ifndef __THREAD_SAMPLER_H__
#define __THREAD_SAMPLER_H__

// Registers the calling thread (or renames it if already registered).
void sampler_register_current(const char *name);
void sampler_unregister_current(void);
// Registered name of a thread ("?" if unknown, "(none)" for 0).
#include <switch.h>
const char *sampler_name_of(Handle h);
const char *sampler_current_name(void);
// Starts the sampler thread (writes sampler_a.log / sampler_b.log).
void sampler_start(void);
// Stall mode (stall_log 1): writes stall.log only while no frame is presented.
void sampler_start_stall(void);

#endif
