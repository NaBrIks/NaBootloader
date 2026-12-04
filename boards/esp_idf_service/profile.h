#ifndef NABOOTLOADER_ESP_IDF_SERVICE_PROFILE_H
#define NABOOTLOADER_ESP_IDF_SERVICE_PROFILE_H

#include "nabootloader/esp_idf.h"

typedef struct {
    const char *label; /* NULL accepts the label of the native partition selection. */
    esp_partition_type_t type;
    esp_partition_subtype_t subtype;
    nb_span span;
} nb_esp_service_partition_spec;

typedef struct {
    const char *name;
    uint32_t flash_size;
    bool exact_physical_size;
    const nb_esp_service_partition_spec *partitions;
    size_t partition_count;
    const nb_span *protected_ranges;
    size_t protected_count;
} nb_esp_service_profile;

void nb_esp_service_run(const nb_esp_service_profile *profile);

#endif
