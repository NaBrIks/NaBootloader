#include "profile.h"

enum { FILES_OFFSET = 0x392000 };

static const nb_esp_service_partition_spec partitions[] = {
    {"nvs", ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_NVS, {0x9000, 0x6000}},
    {NULL, ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_FACTORY, {0x10000, 0x100000}},
    {NULL, ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_OTA_0, {0x110000, 0x280000}},
    {"otadata", ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_OTA, {0x390000, 0x2000}},
    {"littlefs", ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_LITTLEFS, {FILES_OFFSET, 0x6e000}},
};

static const nb_span protected_ranges[] = {{0, FILES_OFFSET}};

static const nb_esp_service_profile profile = {
    .name = "ESP32-C6",
    .flash_size = 0x400000,
    .exact_physical_size = false,
    .partitions = partitions,
    .partition_count = sizeof(partitions) / sizeof(partitions[0]),
    .protected_ranges = protected_ranges,
    .protected_count = sizeof(protected_ranges) / sizeof(protected_ranges[0]),
};

void app_main(void)
{
    nb_esp_service_run(&profile);
}
