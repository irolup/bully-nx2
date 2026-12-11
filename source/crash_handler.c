/* crash_handler.c -- write crash.txt when the process faults
 *
 * libounce keeps libnx's user exception path (__libnx_exception_entry ->
 * __libnx_exception_handler). Whether kaiHEN's hbloader forwards CPU faults
 * to the NRO is not documented; if it does, this leaves crash.txt next to the
 * .nro with the fault, the registers and a frame-pointer backtrace, every
 * address resolved to libGame / libc++ / our NRO.
 *
 * Test: create an empty file "crash_test.txt" next to the .nro. main() then
 * faults on purpose right after the game libraries are loaded.
 */

#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <switch.h>

#include "crash_handler.h"

alignas(16) u8 __nx_exception_stack[0x8000];
u64 __nx_exception_stack_size = sizeof(__nx_exception_stack);

typedef struct
{
  const char *name;
  uintptr_t base;
  size_t size;
} CrashModule;

static CrashModule s_modules[4];
static int s_num_modules;

static char s_buf[16384];
static size_t s_len;

void crash_register_module(const char *name, uintptr_t base, size_t size)
{
  if (s_num_modules < (int)(sizeof(s_modules) / sizeof(*s_modules)))
    s_modules[s_num_modules++] = (CrashModule){name, base, size};
}

static void out(const char *fmt, ...)
{
  if (s_len >= sizeof(s_buf) - 1)
    return;
  va_list ap;
  va_start(ap, fmt);
  int n = vsnprintf(s_buf + s_len, sizeof(s_buf) - s_len, fmt, ap);
  va_end(ap);
  if (n > 0)
    s_len += (size_t)n;
  if (s_len > sizeof(s_buf) - 1)
    s_len = sizeof(s_buf) - 1;
}

void crash_format_addr(char *buf, size_t size, uint64_t a)
{
  for (int i = 0; i < s_num_modules; i++)
    if (a >= s_modules[i].base && a < s_modules[i].base + s_modules[i].size)
    {
      snprintf(buf, size, "%s+0x%lx", s_modules[i].name, a - s_modules[i].base);
      return;
    }
  snprintf(buf, size, "0x%lx", a);
}

static void out_addr(const char *label, uint64_t a)
{
  char where[48];
  crash_format_addr(where, sizeof(where), a);
  out("%-6s %016lx  %s\n", label, a, where);
}

static bool readable(uint64_t addr, size_t len)
{
  MemoryInfo mi;
  u32 pi;
  if (R_FAILED(svcQueryMemory(&mi, &pi, addr)))
    return false;
  return (mi.perm & Perm_R) && addr + len <= mi.addr + mi.size;
}

static const char *desc_name(u32 d)
{
  switch (d)
  {
  case ThreadExceptionDesc_InstructionAbort: return "instruction abort";
  case ThreadExceptionDesc_MisalignedPC: return "misaligned PC";
  case ThreadExceptionDesc_MisalignedSP: return "misaligned SP";
  case ThreadExceptionDesc_SError: return "SError";
  case ThreadExceptionDesc_BadSVC: return "bad SVC";
  case ThreadExceptionDesc_Trap: return "trap";
  case ThreadExceptionDesc_Other: return "other (data abort, breakpoint, ...)";
  default: return "?";
  }
}

void __libnx_exception_handler(ThreadExceptionDump *ctx)
{
  s_len = 0;
  out("Bully NX crash\n");
  out("error_desc 0x%x (%s)  esr 0x%x  afsr0 0x%x  afsr1 0x%x  pstate 0x%x\n", ctx->error_desc,
      desc_name(ctx->error_desc), ctx->esr, ctx->afsr0, ctx->afsr1, ctx->pstate);
  out("thread handle 0x%x\n\n", (u32)threadGetCurHandle());

  out_addr("pc", ctx->pc.x);
  out_addr("lr", ctx->lr.x);
  out_addr("far", ctx->far.x);
  out_addr("sp", ctx->sp.x);
  out_addr("fp", ctx->fp.x);
  out("\n");
  for (int i = 0; i < 29; i++)
  {
    char label[8];
    snprintf(label, sizeof(label), "x%d", i);
    out_addr(label, ctx->cpu_gprs[i].x);
  }

  out("\nbacktrace (frame pointers):\n");
  uint64_t fp = ctx->fp.x;
  for (int i = 0; i < 32 && fp && !(fp & 0xF) && readable(fp, 16); i++)
  {
    const uint64_t *frame = (const uint64_t *)fp;
    char label[8];
    snprintf(label, sizeof(label), "#%d", i);
    out_addr(label, frame[1]);
    if (frame[0] <= fp)
      break;
    fp = frame[0];
  }

  out("\nmodules:\n");
  for (int i = 0; i < s_num_modules; i++)
    out("  %-8s %016lx size 0x%zx\n", s_modules[i].name, s_modules[i].base, s_modules[i].size);

  int fd = open("crash.txt", O_WRONLY | O_CREAT | O_TRUNC, 0644);
  if (fd >= 0)
  {
    write(fd, s_buf, s_len);
    fsync(fd);
    close(fd);
  }
  // returning lets libnx end the process with the original fault
}

void crash_register_self(void)
{
  MemoryInfo mi;
  u32 pi;
  // the NRO's text segment holds this function
  if (R_SUCCEEDED(svcQueryMemory(&mi, &pi, (u64)&crash_register_self)))
    crash_register_module("nro", mi.addr, mi.size);
}

void crash_test_if_requested(void)
{
  if (access("crash_test.txt", F_OK) != 0)
    return;
  remove("crash_test.txt"); // one shot
  uintptr_t addr = 0x10;
  __asm__ volatile("" : "+r"(addr)); // hide the constant from the compiler
  *(volatile uint32_t *)addr = 0xDEAD; // deliberate data abort
}
