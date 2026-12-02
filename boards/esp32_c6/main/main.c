#include <stdio.h>

#include "esp_flash.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nabootloader/esp_idf.h"
#if NABOOTLOADER_WEB
#include "nabootloader/esp_web.h"
#endif
#if NABOOTLOADER_WEB || NABOOTLOADER_WIFI
#include "nabootloader/esp_wifi.h"
#endif

static const char *const tag = "nabootloader";

enum {
    FLASH_SIZE = 0x400000,
    NVS_OFFSET = 0x9000,
    NVS_SIZE = 0x6000,
    SERVICE_OFFSET = 0x10000,
    SERVICE_SIZE = 0x100000,
    APP_OFFSET = 0x110000,
    APP_SIZE = 0x280000,
    OTA_DATA_OFFSET = 0x390000,
    OTA_DATA_SIZE = 0x2000,
    FILES_OFFSET = 0x392000,
    FILES_SIZE = 0x6e000,
};

static const nb_span protected_ranges[] = {{0, FILES_OFFSET}};

static bool partition_matches(const esp_partition_t *partition, uint32_t offset, uint32_t size)
{
    return partition && partition->address == offset && partition->size == size &&
           !partition->encrypted;
}

static bool validate_flash(void)
{
    nb_flash flash;
    const nb_status status = nb_esp_flash_init(&flash, protected_ranges,
                                               sizeof(protected_ranges) / sizeof(*protected_ranges));
    if (status != NB_OK) {
        ESP_LOGE(tag, "Flash access rejected (%d)", status);
        return false;
    }
    uint32_t physical_size = 0;
    const esp_partition_t *service = nb_esp_service_partition();
    const esp_partition_t *nvs = esp_partition_find_first(ESP_PARTITION_TYPE_DATA,
                                                         ESP_PARTITION_SUBTYPE_DATA_NVS, "nvs");
    const esp_partition_t *ota = esp_partition_find_first(ESP_PARTITION_TYPE_DATA,
                                                         ESP_PARTITION_SUBTYPE_DATA_OTA, "otadata");
    const esp_partition_t *files = esp_partition_find_first(ESP_PARTITION_TYPE_DATA,
                                                           ESP_PARTITION_SUBTYPE_DATA_LITTLEFS,
                                                           "littlefs");
    if (esp_flash_get_physical_size(NULL, &physical_size) != ESP_OK ||
        physical_size < FLASH_SIZE || flash.geometry.size != FLASH_SIZE ||
        service != esp_ota_get_running_partition() ||
        !partition_matches(service, SERVICE_OFFSET, SERVICE_SIZE) ||
        !partition_matches(nb_esp_app_partition(), APP_OFFSET, APP_SIZE) ||
        !partition_matches(nvs, NVS_OFFSET, NVS_SIZE) ||
        !partition_matches(ota, OTA_DATA_OFFSET, OTA_DATA_SIZE) ||
        !partition_matches(files, FILES_OFFSET, FILES_SIZE)) {
        ESP_LOGE(tag, "Flash map differs from the ESP32-C6 service profile");
        return false;
    }
    return true;
}

static void print_status(void)
{
    const esp_partition_t *selected = esp_ota_get_boot_partition();
    const char *label = selected ? selected->label : "unknown";
    printf("service running; next=%s; app=0x%06x/%u; nvs=0x%06x/%u\n",
           label, APP_OFFSET, APP_SIZE, NVS_OFFSET, NVS_SIZE);
#if NABOOTLOADER_WEB || NABOOTLOADER_WIFI
    nb_esp_wifi_print_status();
#endif
}

static void start_application(void)
{
    if (!nb_esp_try_lock()) {
        printf("operation in progress\n");
        return;
    }
    const esp_err_t result = nb_esp_select_application();
    if (result == ESP_OK) {
        printf("starting application\n");
        fflush(stdout);
        esp_restart();
    }
    printf("application selection failed: %s\n", esp_err_to_name(result));
    nb_esp_unlock();
}

void app_main(void)
{
    if (!validate_flash()) {
        return;
    }
#if NABOOTLOADER_WEB
    const esp_err_t result = nb_esp_web_start();
    if (result != ESP_OK) {
        ESP_LOGE(tag, "Web service startup failed: %s", esp_err_to_name(result));
    }
#elif NABOOTLOADER_WIFI
    const esp_err_t result = nb_esp_wifi_start();
    if (result != ESP_OK) {
        ESP_LOGE(tag, "Wi-Fi startup failed: %s", esp_err_to_name(result));
    }
#endif
    printf("NaBootloader USB: r status, a start application\n");
    print_status();
    while (true) {
        switch (getchar()) {
        case 'r':
            print_status();
            break;
        case 'a':
            start_application();
            break;
        case EOF:
            clearerr(stdin);
            vTaskDelay(pdMS_TO_TICKS(40));
            break;
        default:
            break;
        }
    }
}
