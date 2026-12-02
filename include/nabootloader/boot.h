#ifndef NABOOTLOADER_BOOT_H
#define NABOOTLOADER_BOOT_H

#include <stdbool.h>
#include "nabootloader/flash.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    void *context;
    /* Consume a one-shot request from the application across a warm reset. */
    bool (*take_service_request)(void *context);
    /* Launch a platform image. A successful launch transfers execution. */
    nb_status (*launch)(void *context, nb_span image);
} nb_boot_ops;

/* NB_OK means service mode was requested. Any other return is a reason to
   stay in service mode. A launched application takes over and never returns. */
nb_status nb_boot_try_application(const nb_flash *flash, const nb_boot_ops *ops,
                                  nb_span image);

#ifdef __cplusplus
}
#endif

#endif
