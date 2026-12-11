/* crash_handler.h -- write crash.txt when the process faults */

#ifndef __CRASH_HANDLER_H__
#define __CRASH_HANDLER_H__

#include <stddef.h>
#include <stdint.h>

// Addresses inside a registered module are printed as name+offset.
void crash_register_module(const char *name, uintptr_t base, size_t size);
// Registers this NRO's text segment as "nro".
void crash_register_self(void);
// Formats an address as module+offset (or raw hex).
void crash_format_addr(char *buf, size_t size, uint64_t addr);
// Faults on purpose once if crash_test.txt exists next to the .nro.
void crash_test_if_requested(void);

#endif
