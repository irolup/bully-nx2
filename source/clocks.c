/* clocks.c -- CPU/GPU/RAM clock control through clkrst (Switch 2)
 *
 * cpu_mhz / gpu_mhz / mem_mhz in config.txt: 0 = leave to the system, -1 = highest
 * rate the module offers, N = that many MHz. The system picks new clocks on
 * dock/undock and after HOME, so a background thread re-checks every second and
 * sets the target again when it was reset. Same approach as skate3-nx2.
 * Current clocks and docked/handheld state are exposed for fps.log.
 */
#include <switch.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <pthread.h>
#include <unistd.h>

#include "config.h"
#include "util.h"
#include "clocks.h"

typedef struct
{
  PcvModuleId module;
  const char *name;
  int cfg_mhz;
  u32 target_hz;
} ClockTarget;

static ClockTarget g_targets[3];
volatile int g_clock_cpu_mhz, g_clock_gpu_mhz, g_clock_mem_mhz;
volatile int g_clock_handheld = -1;
volatile int g_clock_resets;

static void clock_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void clock_log(const char *fmt, ...)
{
  FILE *f = fopen("fps.log", "a");
  if (!f)
    return;
  fputs("clock: ", f);
  va_list ap;
  va_start(ap, fmt);
  vfprintf(f, fmt, ap);
  va_end(ap);
  fputc('\n', f);
  fclose(f);
}

static u32 clock_read_hz(PcvModuleId m)
{
  ClkrstSession s;
  u32 hz = 0;
  if (R_FAILED(clkrstOpenSession(&s, m, 3)))
    return 0;
  clkrstGetClockRate(&s, &hz);
  clkrstCloseSession(&s);
  return hz;
}

static void clock_resolve(ClockTarget *t)
{
  ClkrstSession s;
  t->target_hz = 0;
  if (t->cfg_mhz == 0)
    return;
  if (R_FAILED(clkrstOpenSession(&s, t->module, 3)))
  {
    clock_log("%s: clkrstOpenSession failed", t->name);
    return;
  }
  u32 cur = 0, rates[32] = {0}, best = 0;
  PcvClockRatesListType type;
  s32 count = 0;
  clkrstGetClockRate(&s, &cur);
  clkrstGetPossibleClockRates(&s, rates, 32, &type, &count);
  char list[256] = "";
  for (s32 i = 0; i < count && i < 32; i++)
  {
    char n[16];
    snprintf(n, sizeof(n), "%u ", rates[i] / 1000000);
    if (strlen(list) + strlen(n) < sizeof(list))
      strcat(list, n);
    if (rates[i] > best)
      best = rates[i];
  }
  t->target_hz = t->cfg_mhz < 0 ? best : (u32)t->cfg_mhz * 1000000u;
  clock_log("%s: now %u MHz, possible (type %d): %s-> target %u MHz", t->name, cur / 1000000,
            (int)type, list, t->target_hz / 1000000);
  clkrstCloseSession(&s);
}

static void clock_apply(ClockTarget *t)
{
  ClkrstSession s;
  if (!t->target_hz || R_FAILED(clkrstOpenSession(&s, t->module, 3)))
    return;
  u32 cur = 0;
  clkrstGetClockRate(&s, &cur);
  if (cur != t->target_hz)
  {
    Result rc = clkrstSetClockRate(&s, t->target_hz);
    u32 now = 0;
    clkrstGetClockRate(&s, &now);
    g_clock_resets++;
    clock_log("%s: was %u MHz, set %u MHz -> rc=0x%x now %u MHz", t->name, cur / 1000000,
              t->target_hz / 1000000, rc, now / 1000000);
  }
  clkrstCloseSession(&s);
}

static void *clock_thread(void *arg)
{
  (void)arg;
  int last_mode = -2;
  for (;;)
  {
    // appletGetOperationMode never changes under libounce (always "docked"), so
    // infer the mode from the GPU clock the system picks: ~1007 MHz docked, ~561 handheld.
    int gpu_now = clock_read_hz(PcvModuleId_GPU) / 1000000;
    int mode = gpu_now > 0 && gpu_now < 800;
    if (mode != last_mode)
    {
      clock_log("mode: %s", mode ? "handheld" : "docked");
      last_mode = mode;
    }
    g_clock_handheld = mode;
    for (int i = 0; i < 3; i++)
      clock_apply(&g_targets[i]);
    g_clock_cpu_mhz = clock_read_hz(PcvModuleId_CpuBus) / 1000000;
    g_clock_gpu_mhz = clock_read_hz(PcvModuleId_GPU) / 1000000;
    g_clock_mem_mhz = clock_read_hz(PcvModuleId_EMC) / 1000000;
    sleep(1);
  }
  return NULL;
}

void clocks_start(void)
{
  FILE *h = fopen("fps.log", "a");
  if (h)
  {
    fprintf(h, "=== RUN cpu_mhz=%d gpu_mhz=%d mem_mhz=%d timing_workaround_ms=%d shader_cache=%d gl_thread=%d fps_limit=%d res=%dx%d clarity=%d phone_mode=%d ===\n",
            config.cpu_mhz, config.gpu_mhz, config.mem_mhz, config.timing_workaround_ms, config.shader_cache, config.gl_thread,
            config.fps_limit, config.screen_width, config.screen_height, config.clarity, config.phone_mode);
    fclose(h);
  }
  if (R_FAILED(clkrstInitialize()))
  {
    clock_log("clkrstInitialize failed");
    return;
  }
  g_targets[0] = (ClockTarget){PcvModuleId_CpuBus, "cpu", config.cpu_mhz, 0};
  g_targets[1] = (ClockTarget){PcvModuleId_GPU, "gpu", config.gpu_mhz, 0};
  g_targets[2] = (ClockTarget){PcvModuleId_EMC, "mem", config.mem_mhz, 0};
  for (int i = 0; i < 3; i++)
    clock_resolve(&g_targets[i]);
  pthread_t th;
  if (pthread_create(&th, NULL, clock_thread, NULL) == 0)
    pthread_detach(th);
}
