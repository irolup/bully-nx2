/* nro_image.c -- load an ELF .so image as an NRO through kaiHEN's RO
 *
 * See nro_image.h. Validated on hardware by spikes/s1_codemem (test T6).
 */

#include <stdio.h>
#include <string.h>
#include <kaihen.h>

#include "nro_image.h"
#include "util.h"
#include "crash_handler.h"

#define NRO_PAGE 0x1000ull
#define NRO_ALIGN_UP(x) (((x) + NRO_PAGE - 1) & ~(NRO_PAGE - 1))
#define NRO_ALIGN_DOWN(x) ((x) & ~(NRO_PAGE - 1))

#define RO_CMD_LOAD_NRO 0
#define RO_CMD_UNLOAD_NRO 1

static Result ro_session(Service *out)
{
  return kaihenGetRoSession(out); // borrowed, never closed
}

static Result ro_load_nro(void *src, uint64_t size, uint64_t *out_base)
{
  Service ro;
  Result rc = ro_session(&ro);
  if (R_FAILED(rc))
    return rc;
  const struct
  {
    uint64_t pid_placeholder;
    uint64_t src;
    uint64_t size;
    uint64_t bss_src;
    uint64_t bss_size;
  } in = {0, (uint64_t)src, size, 0, 0};
  return serviceDispatchInOut(&ro, RO_CMD_LOAD_NRO, in, *out_base, .in_send_pid = true);
}

static Result ro_unload_nro(uint64_t base)
{
  Service ro;
  Result rc = ro_session(&ro);
  if (R_FAILED(rc))
    return rc;
  const struct
  {
    uint64_t pid_placeholder;
    uint64_t base;
  } in = {0, base};
  return serviceDispatchIn(&ro, RO_CMD_UNLOAD_NRO, in, .in_send_pid = true);
}

bool nro_image_available(void)
{
  Service ro;
  return R_SUCCEEDED(ro_session(&ro));
}

bool nro_image_layout(NroImage *im, const Elf64_Phdr *phdr, int phnum, uintptr_t min_vaddr)
{
  uint64_t first_rw = UINT64_MAX, exec_end = 0, max_end = 0;
  uint64_t relro_lo = 0, relro_hi = 0;

  for (int i = 0; i < phnum; i++)
  {
    if (phdr[i].p_type == PT_GNU_RELRO)
    {
      relro_lo = phdr[i].p_vaddr - min_vaddr;
      relro_hi = relro_lo + phdr[i].p_memsz;
    }
    if (phdr[i].p_type != PT_LOAD)
      continue;
    const uint64_t start = phdr[i].p_vaddr - min_vaddr;
    const uint64_t end = start + phdr[i].p_memsz;
    if (end > max_end)
      max_end = end;
    if ((phdr[i].p_flags & PF_X) && end > exec_end)
      exec_end = end;
    if ((phdr[i].p_flags & PF_W) && start < first_rw)
      first_rw = start;
  }

  if (first_rw == UINT64_MAX || exec_end == 0)
  {
    debugPrintf("nro %s: no RW or no RX segment\n", im->name);
    return false;
  }

  im->text_size = NRO_ALIGN_DOWN(first_rw);
  im->size = NRO_ALIGN_UP(max_end);

  if (exec_end > im->text_size)
  {
    debugPrintf("nro %s: code (end %#lx) reaches the first RW page %#lx\n", im->name, exec_end, im->text_size);
    return false;
  }
  if (im->text_size < 2 * NRO_PAGE || im->size <= im->text_size + NRO_PAGE)
  {
    debugPrintf("nro %s: image too small for text|ro|data (text %#lx, size %#lx)\n", im->name, im->text_size, im->size);
    return false;
  }
  if (!(relro_lo <= first_rw && relro_hi >= im->text_size + NRO_PAGE))
    debugPrintf("nro %s: WARNING: ro page [%#lx..%#lx) is not inside RELRO [%#lx..%#lx)\n", im->name,
                im->text_size, im->text_size + NRO_PAGE, relro_lo, relro_hi);

  debugPrintf("nro %s: text %#lx | ro %#lx | data %#lx (image %#lx)\n", im->name, im->text_size, NRO_PAGE,
              im->size - im->text_size - NRO_PAGE, im->size);
  return true;
}

void nro_image_write_header(NroImage *im)
{
  uint8_t *h = (uint8_t *)im->src;
  const uint32_t ro_off = (uint32_t)im->text_size;
  const uint32_t data_off = ro_off + (uint32_t)NRO_PAGE;
  const uint32_t fields[] = {
      0x304f524e,                         // 0x10 "NRO0"
      0,                                  // 0x14 version
      (uint32_t)im->size,                 // 0x18 image size
      0,                                  // 0x1c flags
      0,                                  // 0x20 text offset
      (uint32_t)im->text_size,            // 0x24 text size
      ro_off,                             // 0x28 ro offset
      (uint32_t)NRO_PAGE,                 // 0x2c ro size
      data_off,                           // 0x30 data offset
      (uint32_t)im->size - data_off,      // 0x34 data size
      0,                                  // 0x38 bss size (bss is zeroed inside data)
      0,                                  // 0x3c reserved
  };
  memcpy(h + 0x10, fields, sizeof(fields));
  // module id (0x40, 32 bytes): RO refuses two loaded images with the same one
  memset(h + 0x40, 0, 32);
  snprintf((char *)h + 0x40, 32, "bully-nx2:%s", im->name);
}

Result nro_image_reserve(NroImage *im)
{
  uint64_t base = 0;
  Result rc = ro_load_nro(im->src, im->size, &base);
  if (R_FAILED(rc))
  {
    debugPrintf("nro %s: probe LoadNro failed: %08x\n", im->name, rc);
    return rc;
  }
  rc = ro_unload_nro(base);
  if (R_FAILED(rc))
  {
    debugPrintf("nro %s: probe UnloadNro failed: %08x\n", im->name, rc);
    return rc;
  }
  im->base = base;

  // Keep libnx's own virtual memory searches (thread stacks, other mappings)
  // away from this range until the final load.
  virtmemLock();
  im->rv = virtmemAddReservation((void *)base, im->size);
  virtmemUnlock();

  debugPrintf("nro %s: RO will place the image at %#lx\n", im->name, base);
  return 0;
}

Result nro_image_load(NroImage *im)
{
  nro_image_write_header(im); // in case anything touched the header bytes

  uint64_t base = 0;
  Result rc = ro_load_nro(im->src, im->size, &base);
  if (R_FAILED(rc))
  {
    debugPrintf("nro %s: LoadNro failed: %08x\n", im->name, rc);
    return rc;
  }
  if (base != im->base)
  {
    debugPrintf("nro %s: LoadNro chose %#lx, but the image was relocated for %#lx\n", im->name, base, im->base);
    ro_unload_nro(base);
    return MAKERESULT(Module_Libnx, LibnxError_BadInput);
  }
  im->loaded = true;
  crash_register_module(im->name, base, im->size);
  debugPrintf("nro %s: loaded at %#lx\n", im->name, base);
  return 0;
}

Result nro_image_unload(NroImage *im)
{
  if (!im->loaded)
    return 0;
  Result rc = ro_unload_nro(im->base);
  if (R_SUCCEEDED(rc))
  {
    im->loaded = false;
    if (im->rv)
    {
      virtmemLock();
      virtmemRemoveReservation(im->rv);
      virtmemUnlock();
      im->rv = NULL;
    }
  }
  return rc;
}
