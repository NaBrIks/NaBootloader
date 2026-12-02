#ifndef NABOOTLOADER_NVS_H
#define NABOOTLOADER_NVS_H

#include "nabootloader/flash.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct nb_nvs nb_nvs;
typedef enum {
    NB_NVS_OK = 0,
    NB_NVS_INVALID,
    NB_NVS_NOT_FOUND,
    NB_NVS_NO_MEMORY,
    NB_NVS_NO_SPACE,
    NB_NVS_BUFFER_TOO_SMALL,
    NB_NVS_UNSUPPORTED_FORMAT,
    NB_NVS_TYPE_MISMATCH,
    NB_NVS_IO
} nb_nvs_result;

/* The owner serializes all calls. Mount may repair interrupted updates.
   The flash device must outlive the mount. The ESP-IDF image uses at least
   three sectors. The separate erase-intent sector may be elsewhere on flash. */
nb_nvs_result nb_nvs_mount(const nb_flash *flash, nb_span partition,
                           uint32_t erase_intent_offset, nb_nvs **store);
void nb_nvs_unmount(nb_nvs *store);

/* Namespace and key are each at most 15 bytes. A null data pointer queries
   the required size. With a buffer, size is its capacity on input. */
nb_nvs_result nb_nvs_get(nb_nvs *store, const char *space, const char *key,
                         void *data, size_t *size);
/* Writes are synchronous. After an I/O error, remount before editing again. */
nb_nvs_result nb_nvs_set(nb_nvs *store, const char *space, const char *key,
                         const void *data, size_t size);
nb_nvs_result nb_nvs_erase(nb_nvs *store, const char *space, const char *key);

#ifdef __cplusplus
}
#endif
#endif
