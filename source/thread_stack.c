/* thread_stack.c -- minimum stack size for every thread (pthread_create wrap)
 *
 * libounce gives a thread created without a stack size only 128 KiB. Mesa's
 * own worker threads (Zink's pipeline compile queue, NVK) are created that way,
 * and on Switch 2 they run NIR and NVK's NAK compiler, which recurse deeply.
 * Overflowing such a stack hits the guard page and kills the process, at a
 * point that depends on which pipelines compile where (looked like a race).
 *
 * Linked with -Wl,--wrap=pthread_create, so this covers every caller in the
 * binary, OunceVK/Mesa included. Threads that bring their own stack memory are
 * left alone.
 */

#include <pthread.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "util.h"
#include "thread_sampler.h"
#include "crash_handler.h"

// Registers every thread with the sampler for its lifetime.
typedef struct
{
  void *(*fn)(void *);
  void *arg;
} SampledStart;

static void *sampled_thread_start(void *p)
{
  SampledStart st = *(SampledStart *)p;
  free(p);
  char name[24];
  crash_format_addr(name, sizeof(name), (uint64_t)(uintptr_t)st.fn);
  sampler_register_current(name);
  void *ret = st.fn(st.arg);
  sampler_unregister_current();
  return ret;
}

#define THREAD_MIN_STACK (4u * 1024u * 1024u)

int __real_pthread_create(pthread_t *thread, const pthread_attr_t *attr, void *(*fn)(void *), void *arg);

int __wrap_pthread_create(pthread_t *thread, const pthread_attr_t *attr, void *(*fn)(void *), void *arg)
{
  size_t size = 0;
  void *stackaddr = NULL;
  if (attr)
  {
    pthread_attr_getstacksize(attr, &size);
    pthread_attr_getstackaddr(attr, &stackaddr);
  }
  SampledStart *st = malloc(sizeof(*st));
  if (st)
  {
    st->fn = fn;
    st->arg = arg;
    fn = sampled_thread_start;
    arg = st;
  }

  if (stackaddr || size >= THREAD_MIN_STACK)
    return __real_pthread_create(thread, attr, fn, arg);

  pthread_attr_t raised;
  if (attr)
    memcpy(&raised, attr, sizeof(raised));
  else
    pthread_attr_init(&raised);
  pthread_attr_setstacksize(&raised, THREAD_MIN_STACK);

  static int logged;
  if (debugPrintf_enabled() && logged < 32)
  {
    logged++;
    debugPrintf("pthread_create: stack %zu -> %u (entry %p, caller %p)\n", size, THREAD_MIN_STACK,
                st ? (void *)st->fn : (void *)fn, __builtin_return_address(0));
  }
  return __real_pthread_create(thread, &raised, fn, arg);
}
