#ifndef NABOOTLOADER_FLASH_H
#define NABOOTLOADER_FLASH_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    NB_OK = 0,
    NB_INVALID,
    NB_RANGE,
    NB_ALIGNMENT,
    NB_PROTECTED,
    NB_CONFLICT,
    NB_IO
} nb_status;

/* Physical byte offsets from the start of one flash device. */
typedef struct {
    uint32_t offset;
    uint32_t size;
} nb_span;

typedef struct {
    uint32_t size;
    uint32_t erase_size;
    uint32_t program_size;
} nb_geometry;

typedef struct {
    nb_status (*read)(void *context, nb_span span, void *data);
    nb_status (*erase)(void *context, nb_span span);
    nb_status (*program)(void *context, nb_span span, const void *data);
} nb_flash_ops;

/* Initialize before use. The coordinator owns this object and serializes calls.
   The platform's protected ranges must outlive the object. */
typedef struct {
    nb_geometry geometry;
    nb_flash_ops ops;
    void *context;
    const nb_span *protected_ranges;
    size_t protected_count;
} nb_flash;

/* Mark persisted data that must stay at the same physical address during a
   layout change. The board's immutable ranges are supplied separately. */
enum { NB_PARTITION_RETAIN = 1u };

typedef struct {
    uint32_t id;
    nb_span span;
    uint32_t flags;
} nb_partition;

typedef struct {
    const nb_partition *entries;
    size_t count;
} nb_layout;

/* The platform publishes the new layout before returning NB_OK. If power is
   lost, the platform must still be able to recover one complete layout. */
typedef nb_status (*nb_layout_publish_fn)(void *context, nb_layout current, nb_layout next);

nb_status nb_flash_init(nb_flash *flash, nb_geometry geometry, nb_flash_ops ops,
                        void *context, const nb_span *protected_ranges,
                        size_t protected_count);
nb_status nb_flash_read(const nb_flash *flash, nb_span span, void *data);
nb_status nb_flash_erase(const nb_flash *flash, nb_span span);
nb_status nb_flash_program(const nb_flash *flash, nb_span span, const void *data);

/* Layout entries use unique IDs and ascending, non-overlapping spans. */
nb_status nb_layout_validate(const nb_flash *flash, nb_layout layout);
nb_status nb_layout_validate_change(const nb_flash *flash, nb_layout active,
                                    nb_layout proposed);
nb_status nb_layout_apply(const nb_flash *flash, nb_layout active, nb_layout proposed,
                          nb_layout_publish_fn publish, void *context);
nb_status nb_layout_resolve(nb_layout layout, uint32_t id, nb_span relative,
                            nb_span *absolute);

#ifdef __cplusplus
}
#endif

#endif
