#include "profile.h"

#include "esp_log.h"
#include "esp_psram.h"

enum { flash_size = 0x1000000, psram_size = 0x800000 };

static const nb_esp_service_partition_spec partitions[] = {
    {"nvs", ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_NVS, {0x9000, 0x6000}},
    {"phy_init", ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_PHY, {0xF000, 0x1000}},
    {"service", ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_FACTORY, {0x10000, 0x200000}},
    {"firmware", ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_OTA_0, {0x210000, 0x500000}},
    {"otadata", ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_OTA, {0x710000, 0x2000}},
    {"project", ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_SPIFFS, {0xC00000, 0x400000}},
};

static const nb_span protected_ranges[] = {{0, flash_size}};

static const nb_esp_service_profile profile = {
    .name = "ESP32-S3 DevKitC N16R8",
    .flash_size = flash_size,
    .exact_physical_size = true,
    .partitions = partitions,
    .partition_count = sizeof(partitions) / sizeof(*partitions),
    .protected_ranges = protected_ranges,
    .protected_count = sizeof(protected_ranges) / sizeof(*protected_ranges),
};

void app_main(void)
{
    if (!esp_psram_is_initialized() || esp_psram_get_size() != psram_size) {
        ESP_LOGE("nabootloader", "ESP32-S3 DevKitC N16R8 requires 8 MiB of octal PSRAM");
        return;
    }
    nb_esp_service_run(&profile);
}
