#ifndef NABOOTLOADER_RP2350_H
#define NABOOTLOADER_RP2350_H

#include "nabootloader/boot.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint32_t *workarea;
    uint32_t workarea_size;
} nb_rp2350_boot_context;

/* Both images reserve watchdog scratch registers 0 and 1 for this request. */
void nb_rp2350_request_service(void);
nb_boot_ops nb_rp2350_boot_ops(nb_rp2350_boot_context *context);

/* Uses board geometry. Protect the ROM bootstrap sector and running image.
   Read and program buffers reside in SRAM. */
nb_status nb_rp2350_flash_init(nb_flash *flash, const nb_span *protected_ranges,
                               size_t protected_count);

#ifdef __cplusplus
}
#endif

#endif
