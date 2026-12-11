/* main.c
 *
 * Copyright (C) 2026 givethesourceplox, fgsfds, Andy Nguyen
 *
 * This software may be modified and distributed under the terms
 * of the MIT license.  See the LICENSE file for details.
 */

#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>
#include <switch.h>

#include "config.h"
#include "clocks.h"
#include "util.h"
#include "error.h"
#include "so_util.h"
#include "hooks.h"
#include "imports.h"
#include "zip_fs.h"
#include "movie_patch.h"
#include "nro_image.h"
#include "crash_handler.h"
#include "thread_sampler.h"

// libnx defaults to 8 MiB of nvidia transfer memory; Mesa/Nouveau ran out of it
// during area transitions (LibnxNvidiaError_SharedMemoryTooSmall, black screens)
u32 __nx_nv_transfermem_size = 0x2000000;

// hbloader hints svcInvalidateProcessDataCache (0x5D) as available, but under
// title takeover the kernel rejects it (BadSVC). Mesa 26 calls it from
// glReadPixels when hinted, so report it unavailable and let Mesa use its
// armDCacheFlush fallback.
bool __real_envIsSyscallHinted(unsigned svc);
bool __wrap_envIsSyscallHinted(unsigned svc)
{
  if (svc == 0x5D)
    return false;
  return __real_envIsSyscallHinted(svc);
}

static void *heap_so_base = NULL;
static size_t heap_so_limit = 0;
static size_t heap_newlib_size = 0;

// provide replacement heap init function to separate newlib heap from the .so
void __libnx_initheap(void)
{
  void *addr;
  size_t size = 0, fake_heap_size = 0;
  size_t mem_available = 0, mem_used = 0;

  if (envHasHeapOverride())
  {
    addr = envGetHeapOverrideAddr();
    size = envGetHeapOverrideSize();
  }
  else
  {
    svcGetInfo(&mem_available, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0);
    svcGetInfo(&mem_used, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0);
    if (mem_available > mem_used + 0x200000)
      size = (mem_available - mem_used - 0x200000) & ~0x1FFFFF;
    if (size == 0)
      size = 0x2000000 * 16;
    Result rc = svcSetHeapSize(&addr, size);
    if (R_FAILED(rc))
      diagAbortWithResult(MAKERESULT(Module_Libnx, LibnxError_HeapAllocFailed));
  }

  // give newlib everything except a fixed reserve for the .so image; the game,
  // Mesa and OpenAL all allocate from the newlib heap
  extern char *fake_heap_start;
  extern char *fake_heap_end;
  const size_t so_reserve = (size_t)SO_HEAP_RESERVE_MB * 1024 * 1024;
  if (size > so_reserve + (size_t)MEMORY_MB * 1024 * 1024)
    fake_heap_size = (size - so_reserve) & ~0xFFFUL;
  else
    fake_heap_size = umin(size, MEMORY_MB * 1024 * 1024);
  heap_newlib_size = fake_heap_size;
  fake_heap_start = (char *)addr;
  fake_heap_end = (char *)addr + fake_heap_size;

  heap_so_base = (char *)addr + fake_heap_size;
  heap_so_base = (void *)ALIGN_MEM((uintptr_t)heap_so_base, 0x1000); // align to page size
  heap_so_limit = (char *)addr + size - (char *)heap_so_base;
}

static void check_data(void)
{
  const char *files[] = {
      // Basic structural check for loose files (assets folder)
      "assets/data_0.zip",
      // mod file goes here
      "",
  };
  struct stat st;
  unsigned int numfiles = (sizeof(files) / sizeof(*files)) - 1;
  // if mod is enabled, also check for mod file
  if (config.mod_file[0])
    files[numfiles++] = config.mod_file;
  // check if all the required files are present
  for (unsigned int i = 0; i < numfiles; ++i)
  {
    if (stat(files[i], &st) < 0)
    {
      fatal_error("Could not find\n%s.\nCheck your data files.", files[i]);
      break;
    }
  }
}

// Switch 2: the game libraries are mapped by kaiHEN's RO (LoadNro, see
// nro_image.h); the code-memory syscalls themselves are not permitted.
static void check_syscalls(void)
{
  if (!nro_image_available())
    fatal_error("kaiHEN's ldr:ro session is unavailable.\nLaunch bully_nx2.nro from kaiHEN's hbmenu\nas an application (full memory).");
}

static void set_screen_size(int w, int h)
{
  if (w <= 0 || h <= 0 || w > 1920 || h > 1080)
  {
    // auto: 1080p in both handheld and docked. Measured on Switch 2 (fps.log):
    // 540p, 720p and 1080p all hold 55-60 fps, so the GPU is not the limit.
    screen_width = 1920;
    screen_height = 1080;
  }
  else
  {
    screen_width = w;
    screen_height = h;
  }
  debugPrintf("screen mode: %dx%d\n", screen_width, screen_height);
}

int main(void)
{
  int compat_delay_ms = 0;

  // try to read the config file and create one with default values if it's missing
  if (read_config(CONFIG_NAME) < 0)
    write_config(CONFIG_NAME);

  debugPrintf_setFileLog(config.debug_log);

  // 0 = auto (starts at 0 ms), < 0 = disabled, > 0 = fixed delay
  compat_delay_ms = config.timing_workaround_ms;
  if (compat_delay_ms < 0)
    compat_delay_ms = 0;
  debugPrintf_setCompatDelayMs(compat_delay_ms);

  extern void openal_write_config(void);
  openal_write_config();

  zip_fs_init();
  clocks_start();

  crash_register_self();
  sampler_register_current("main");
  check_syscalls();
  check_data();

  // calculate actual screen size
  set_screen_size(config.screen_width, config.screen_height);

  debugPrintf("heap size = %zu KB\n", heap_newlib_size / 1024);
  debugPrintf(" lib base = %p\n", heap_so_base);
  debugPrintf("  lib max = %zu KB\n", heap_so_limit / 1024);

  // Load libc++_shared.so first — provides __ndk1 C++ stdlib symbols
  extern int cpplib_load(const char *filename);
  if (cpplib_load("libc++_shared.so") < 0)
    fatal_error("Could not load libc++_shared.so.\nCopy it from the APK\nlib/arm64-v8a/ folder\nto the game directory.");

  if (so_load(SO_NAME, heap_so_base, heap_so_limit) < 0)
    fatal_error("Could not load\n%s.", SO_NAME);

  // won't save without it
  mkdir("savegames", 0777);

  update_imports();

  so_relocate();
  so_resolve(dynlib_functions, dynlib_numfunctions, 1);

  patch_openal();
  // patch_opengl();
  patch_game();
  patch_movie();

  // can't set it in the initializer because it's not constant
  stderr_fake = stderr;
  extern FILE *stdin_fake;
  stdin_fake = stdin;

  // Resolve all symbol addresses and apply all text patches BEFORE so_finalize.
  // so_finalize maps the image through kaiHEN RO: text becomes read-only (RX)
  // and the heap copy at text_base becomes inaccessible. so_find_addr_rx gives
  // the final executable text_virtbase address.
  extern void jni_init(void);
  jni_init(); // sets up fake_vm and resolves JNI_OnLoad address

  // Set StorageRootPath directly — the game uses this for data file paths.
  // On Android, NvUtilInit sets this via JNI getAppLocalValue("STORAGE_ROOT").
  // We set it here to bypass the JNI roundtrip.
  strcpy((char *)so_find_addr("StorageRootPath"), ".");

  so_finalize();
  so_flush_caches();

  // GOT-based hooks: patch PLT/GOT entries now that data segment is RW.
  // Must be after so_finalize() (GOT accessible) and before jni_start() (game runs).
  patch_game_post_finalize();

  // crash_test.txt next to the .nro: fault once on purpose to check crash.txt
  crash_test_if_requested();

  // kaiHEN gives no crash dumps: snapshot every thread periodically instead
  if (config.debug_log >= 1)
    sampler_start();
  else if (config.stall_log)
    sampler_start_stall();

  // Run C++ global constructors (.init_array).
  // This populates AllWarTypes, registers WarLangType objects, and performs
  // other critical static initialization that the game expects before main logic.
  so_execute_init_array();

  // Now call into the loaded .so - code is executable at text_virtbase
  extern void jni_start(void);
  jni_start();

  return 0;
}
