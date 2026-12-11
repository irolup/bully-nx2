/* thread_sampler.c -- periodic snapshots of every thread (debug_log >= 1)
 *
 * kaiHEN does not forward CPU faults to the NRO, so a crash leaves no dump.
 * This samples every registered thread every SAMPLER_MS: pause all, read
 * pc/lr/fp with svcGetThreadContext3, walk the frame-pointer chain on the
 * (paused) stack, resume, then write one block. Files alternate
 * (sampler_a.log / sampler_b.log, SAMPLER_ROUNDS_PER_FILE rounds each), so the
 * last 1000-2000 rounds before a crash are always on the SD card.
 *
 * Threads are registered by the pthread_create wrap (thread_stack.c) and the
 * main thread in main(); game threads also get their engine name.
 */

#include <stdio.h>
#include <string.h>
#include <switch.h>
#include <time.h>

#include "thread_sampler.h"
#include "crash_handler.h"
#include "util.h"

#define SAMPLER_MS 25
#define SAMPLER_MAX_THREADS 64
#define SAMPLER_MAX_FRAMES 10
#define SAMPLER_ROUNDS_PER_FILE 1000

typedef struct
{
  Handle handle;
  char name[24];
} SamplerThread;

static SamplerThread s_threads[SAMPLER_MAX_THREADS];
static int s_num_threads;
static Mutex s_mutex;

static Thread s_sampler_thread;
static volatile bool s_running;

void sampler_register_current(const char *name)
{
  Handle h = threadGetCurHandle();
  mutexLock(&s_mutex);
  for (int i = 0; i < s_num_threads; i++)
    if (s_threads[i].handle == h)
    {
      if (name)
        snprintf(s_threads[i].name, sizeof(s_threads[i].name), "%s", name);
      mutexUnlock(&s_mutex);
      return;
    }
  if (s_num_threads < SAMPLER_MAX_THREADS)
  {
    s_threads[s_num_threads].handle = h;
    snprintf(s_threads[s_num_threads].name, sizeof(s_threads[s_num_threads].name), "%s",
             name ? name : "?");
    s_num_threads++;
  }
  mutexUnlock(&s_mutex);
}

const char *sampler_name_of(Handle h)
{
  if (!h)
    return "(none)";
  // no lock: names are written once at registration; a stale read is harmless
  for (int i = 0; i < s_num_threads; i++)
    if (s_threads[i].handle == h)
      return s_threads[i].name;
  return "?";
}

const char *sampler_current_name(void)
{
  return sampler_name_of(threadGetCurHandle());
}

void sampler_unregister_current(void)
{
  Handle h = threadGetCurHandle();
  mutexLock(&s_mutex);
  for (int i = 0; i < s_num_threads; i++)
    if (s_threads[i].handle == h)
    {
      s_threads[i] = s_threads[--s_num_threads];
      break;
    }
  mutexUnlock(&s_mutex);
}

typedef struct
{
  Result rc;
  u64 pc, lr, sp;
  int nframes;
  u64 frames[SAMPLER_MAX_FRAMES];
} SamplerSnap;

// static: nothing may allocate while other threads are paused (they may hold
// the allocator's lock)
static SamplerThread s_round_threads[SAMPLER_MAX_THREADS];
static SamplerSnap s_snaps[SAMPLER_MAX_THREADS];

static void walk_frames(SamplerSnap *s, u64 fp)
{
  MemoryInfo mi;
  u32 pi;
  s->nframes = 0;
  if (R_FAILED(svcQueryMemory(&mi, &pi, s->sp)) || !(mi.perm & Perm_R))
    return;
  const u64 lo = mi.addr, hi = mi.addr + mi.size;
  u64 prev = s->sp;
  while (s->nframes < SAMPLER_MAX_FRAMES && fp >= prev && !(fp & 15) && fp >= lo && fp + 16 <= hi)
  {
    const u64 *rec = (const u64 *)fp;
    if (!rec[1])
      break;
    s->frames[s->nframes++] = rec[1];
    prev = fp + 16;
    fp = rec[0];
  }
}

static void sample_round(FILE *f, Handle self, const char *header)
{
  char a[48], b[48];
  int n = 0;
  mutexLock(&s_mutex);
  for (int i = 0; i < s_num_threads; i++)
    if (s_threads[i].handle != self)
      s_round_threads[n++] = s_threads[i];
  mutexUnlock(&s_mutex);

  for (int i = 0; i < n; i++)
    s_snaps[i].rc = svcSetThreadActivity(s_round_threads[i].handle, ThreadActivity_Paused);
  for (int i = 0; i < n; i++)
  {
    SamplerSnap *s = &s_snaps[i];
    if (R_FAILED(s->rc))
      continue;
    ThreadContext ctx;
    s->rc = svcGetThreadContext3(&ctx, s_round_threads[i].handle);
    if (R_FAILED(s->rc))
      continue;
    s->pc = ctx.pc.x;
    s->lr = ctx.lr;
    s->sp = ctx.sp;
    walk_frames(s, ctx.fp);
  }
  for (int i = 0; i < n; i++)
    svcSetThreadActivity(s_round_threads[i].handle, ThreadActivity_Runnable);

  if (!f)
    return;
  fprintf(f, "%s\n", header);
  for (int i = 0; i < n; i++)
  {
    SamplerSnap *s = &s_snaps[i];
    if (R_FAILED(s->rc))
    {
      fprintf(f, " %-16s rc=%#x\n", s_round_threads[i].name, s->rc);
      continue;
    }
    crash_format_addr(a, sizeof(a), s->pc);
    crash_format_addr(b, sizeof(b), s->lr);
    fprintf(f, " %-16s pc=%s lr=%s |", s_round_threads[i].name, a, b);
    for (int k = 0; k < s->nframes; k++)
    {
      crash_format_addr(a, sizeof(a), s->frames[k]);
      fprintf(f, " %s", a);
    }
    fputc('\n', f);
  }
  fflush(f);
}

static void sampler_main(void *arg)
{
  (void)arg;
  const Handle self = threadGetCurHandle();
  FILE *f = NULL;
  int file_idx = 0;
  int round_in_file = SAMPLER_ROUNDS_PER_FILE; // open a file on the first round
  const u64 t0 = armGetSystemTick();

  for (unsigned round = 1; s_running; round++)
  {
    svcSleepThread((s64)SAMPLER_MS * 1000000);

    if (round_in_file >= SAMPLER_ROUNDS_PER_FILE)
    {
      if (f)
        fclose(f);
      f = fopen(file_idx ? "sampler_b.log" : "sampler_a.log", "w");
      file_idx ^= 1;
      round_in_file = 0;
      if (!f)
        continue;
      fprintf(f, "# thread sampler, every %d ms; addresses as module+offset\n", SAMPLER_MS);
    }
    round_in_file++;

    char header[96];
    snprintf(header, sizeof(header), "R %u t=%lums", round,
             (unsigned long)(armTicksToNs(armGetSystemTick() - t0) / 1000000));
    sample_round(f, self, header);
  }
  if (f)
    fclose(f);
}

void sampler_start(void)
{
  if (s_running)
    return;
  s_running = true;
  // high priority so it keeps sampling while game threads spin
  Result rc = threadCreate(&s_sampler_thread, sampler_main, NULL, NULL, 0x10000, 0x20, -2);
  if (R_SUCCEEDED(rc))
    rc = threadStart(&s_sampler_thread);
  debugPrintf("thread sampler: %s (every %d ms, %d threads registered)\n",
              R_SUCCEEDED(rc) ? "started" : "FAILED", SAMPLER_MS, s_num_threads);
  if (R_FAILED(rc))
    s_running = false;
}

// ---- stall mode (stall_log 1): snapshot every thread only while no frame has been
// presented for STALL_MS; costs nothing while frames flow, no log I/O otherwise.
#define STALL_MS 150
#define STALL_MAX_ROUNDS 6000
extern int diag_get_egl_swap_count(void);
extern volatile uint64_t g_first_swap_ns; // CLOCK_MONOTONIC ns of the first swap (0 = none yet)

static uint64_t mono_ns(void)
{
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (uint64_t)t.tv_sec * 1000000000ull + t.tv_nsec;
}

static void stall_main(void *arg)
{
  (void)arg;
  const Handle self = threadGetCurHandle();
  FILE *f = NULL;
  int last_swaps = -1, rounds = 0, episode = 0, in_stall = 0;
  uint64_t last_change = mono_ns();
  while (s_running)
  {
    svcSleepThread((s64)SAMPLER_MS * 1000000);
    int swaps = diag_get_egl_swap_count();
    uint64_t now = mono_ns();
    if (swaps != last_swaps)
    {
      last_swaps = swaps;
      last_change = now;
      in_stall = 0;
      continue;
    }
    if (!g_first_swap_ns || swaps == 0 || now - last_change < (uint64_t)STALL_MS * 1000000ull || rounds >= STALL_MAX_ROUNDS)
      continue;
    if (!f)
    {
      f = fopen("stall.log", "w");
      if (!f)
        return;
      fprintf(f, "# stall snapshots (no frame presented for >%d ms); t = ms since first frame (fps.log clock)\n", STALL_MS);
    }
    if (!in_stall)
    {
      in_stall = 1;
      episode++;
    }
    char header[128];
    snprintf(header, sizeof(header), "S %d t=%lums stalled=%lums swaps=%d", episode,
             (unsigned long)((now - g_first_swap_ns) / 1000000), (unsigned long)((now - last_change) / 1000000), swaps);
    sample_round(f, self, header);
    rounds++;
  }
  if (f)
    fclose(f);
}

void sampler_start_stall(void)
{
  if (s_running)
    return;
  s_running = true;
  Result rc = threadCreate(&s_sampler_thread, stall_main, NULL, NULL, 0x10000, 0x20, -2);
  if (R_SUCCEEDED(rc))
    rc = threadStart(&s_sampler_thread);
  if (R_FAILED(rc))
    s_running = false;
}
