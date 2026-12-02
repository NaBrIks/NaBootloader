#ifndef NABOOTLOADER_ESP_IDF_H
#define NABOOTLOADER_ESP_IDF_H

#include <stdbool.h>
#include "esp_err.h"
#include "esp_partition.h"
#include "nabootloader/flash.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The profile owns the ranges and keeps them alive for the lifetime of flash.
   Include the bootloader/table and all of the running partition. */
nb_status nb_esp_flash_init(nb_flash *flash, const nb_span *protected_ranges,
                            size_t protected_count);

/* The board uses factory for the service and ota_0 for its single app. */
const esp_partition_t *nb_esp_service_partition(void);
const esp_partition_t *nb_esp_app_partition(void);

/* One shared operation guard for updates and boot selection. Take it from
   task context and hold it through any restart triggered by the operation. */
bool nb_esp_try_lock(void);
void nb_esp_unlock(void);

/* With the guard held, verify and select the image for the next boot. These
   functions leave the current image running. Select service before OTA. */
esp_err_t nb_esp_select_service(void);
esp_err_t nb_esp_select_application(void);

/* Application entry point for requesting the service and rebooting. */
esp_err_t nb_esp_request_service(void);

#ifdef __cplusplus
}
#endif

#endif
