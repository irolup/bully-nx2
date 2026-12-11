/* clocks.h -- CPU/GPU/RAM clock control (Switch 2), see clocks.c */
#ifndef CLOCKS_H
#define CLOCKS_H
extern volatile int g_clock_cpu_mhz, g_clock_gpu_mhz, g_clock_mem_mhz;
extern volatile int g_clock_handheld; // -1 unknown, 0 docked, 1 handheld
extern volatile int g_clock_resets;
void clocks_start(void);
#endif
