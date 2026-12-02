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

enum { NB_RP2350_MAX_PARTITIONS = 16, NB_RP2350_PARTITION_NAME = 128 };
typedef struct {
    nb_span span;
    uint32_t flags;
    char name[NB_RP2350_PARTITION_NAME];
} nb_rp2350_partition;

int nb_rp2350_partition_count(void);
nb_status nb_rp2350_partition_read(unsigned index, nb_rp2350_partition *result);

/* Replace a valid, hashed picotool table. The loader, NVS and app start
   retain their physical positions. Scratch must contain two SRAM sectors. */
nb_status nb_rp2350_partition_publish(const void *table, size_t size,
                                     void *scratch, size_t scratch_size);

/* Uses board geometry. Protect the ROM bootstrap sector and running image.
   Read and program buffers reside in SRAM. */
nb_status nb_rp2350_flash_init(nb_flash *flash, const nb_span *protected_ranges,
                               size_t protected_count);

#ifdef __cplusplus
}
#endif

#endif
