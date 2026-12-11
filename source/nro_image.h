/* nro_image.h -- load an ELF .so image as an NRO through kaiHEN's RO
 *
 * Switch 2 homebrew may not call svcMapProcessCodeMemory or
 * svcSetProcessMemoryPermission. kaiHEN's RO service (the ldr:ro session that
 * hbloader passes to the NRO) implements LoadNro with those syscalls and maps a
 * contiguous image as   text RX | ro R | data+bss RW,   which is the layout an
 * Android .so needs (code reaches data PC-relatively, so the distance between
 * them must be kept).
 *
 * The .so's PT_LOAD segments are copied into a page-aligned heap buffer at
 * their vaddr, then split as:
 *   text = [0, first RW page)            RX  (an NRO header is written at 0x10,
 *                                             over ELF header bytes nothing reads)
 *   ro   = first RW page                 R   (start of RELRO: must be final
 *                                             before loading)
 *   data = the rest, bss included        RW
 *
 * RO places the image first-fit, so its address can be learned before the
 * image is relocated:
 *   nro_image_init()     checks the layout and writes the NRO header
 *   nro_image_reserve()  probe load + unload -> im->base (relocate against it)
 *   nro_image_load()     final load, fails if RO chose another address
 * The source pages are inaccessible while the image is loaded.
 */

#ifndef __NRO_IMAGE_H__
#define __NRO_IMAGE_H__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <elf.h>
#include <switch.h>

typedef struct
{
  const char *name;  // for logs and the module id
  void *src;         // page-aligned heap buffer holding the image
  size_t size;       // image size, page-aligned
  size_t text_size;  // RX part == offset of the ro page
  uint64_t base;     // address RO maps the image at (valid after reserve)
  bool loaded;
  VirtmemReservation *rv;
} NroImage;

// Checks that the PT_LOAD layout fits text|ro|data, sets text_size and size.
// `min_vaddr` is subtracted from every vaddr (0 for normal .so files).
// Returns false (and logs why) when the image cannot be loaded this way.
bool nro_image_layout(NroImage *im, const Elf64_Phdr *phdr, int phnum, uintptr_t min_vaddr);

// Writes the NRO header into im->src. `src` must hold im->size bytes.
void nro_image_write_header(NroImage *im);

// Probe-loads the image to learn its address (im->base), unloads it, and
// reserves the range in virtmem. Call after nro_image_write_header.
Result nro_image_reserve(NroImage *im);

// Loads the image for good. Fails if RO picks an address other than im->base.
Result nro_image_load(NroImage *im);

// Unloads a loaded image (the source pages become accessible again).
Result nro_image_unload(NroImage *im);

// Whether this process was started by kaiHEN's hbloader (RO session present).
bool nro_image_available(void);

#endif
