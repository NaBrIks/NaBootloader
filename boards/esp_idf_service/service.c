#include "profile.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include "esp_flash.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "sdkconfig.h"
#if CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG
#include "driver/usb_serial_jtag.h"
#include "driver/usb_serial_jtag_vfs.h"
#endif
#if NABOOTLOADER_WEB
#include "nabootloader/esp_web.h"
#endif
#if NABOOTLOADER_WEB || NABOOTLOADER_WIFI
#include "nabootloader/esp_wifi.h"
#endif

static const char *const tag = "nabootloader";

static bool start_console(void)
{
#if CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG
    usb_serial_jtag_driver_config_t config = USB_SERIAL_JTAG_DRIVER_CONFIG_DEFAULT();
    const esp_err_t result = usb_serial_jtag_driver_install(&config);
    if (result != ESP_OK) {
        ESP_LOGE(tag, "USB Serial/JTAG startup failed: %s", esp_err_to_name(result));
        return false;
    }
    usb_serial_jtag_vfs_use_driver();
#endif
    return true;
}

static bool partition_matches(const nb_esp_service_partition_spec *spec,
                              const esp_partition_t *service, const esp_partition_t *application)
{
    const esp_partition_t *partition;
    if (spec->type == ESP_PARTITION_TYPE_APP && spec->subtype == ESP_PARTITION_SUBTYPE_APP_FACTORY) {
        partition = service;
    } else if (spec->type == ESP_PARTITION_TYPE_APP && spec->subtype == ESP_PARTITION_SUBTYPE_APP_OTA_0) {
        partition = application;
    } else {
        partition = esp_partition_find_first(spec->type, spec->subtype, spec->label);
    }
    return partition && partition->address == spec->span.offset && partition->size == spec->span.size &&
           !partition->encrypted && (!spec->label || strcmp(partition->label, spec->label) == 0);
}

static bool layout_matches(const nb_esp_service_profile *profile, const esp_partition_t *service,
                           const esp_partition_t *application)
{
    for (size_t i = 0; i < profile->partition_count; ++i) {
        if (!partition_matches(&profile->partitions[i], service, application)) {
            return false;
        }
    }
    return true;
}

static bool validate_flash(const nb_esp_service_profile *profile, const esp_partition_t *application,
                           const esp_partition_t *nvs)
{
    nb_flash flash;
    const nb_status status = nb_esp_flash_init(&flash, profile->protected_ranges, profile->protected_count);
    if (status != NB_OK) {
        ESP_LOGE(tag, "Flash access rejected (%d)", status);
        return false;
    }

    uint32_t physical_size = 0;
    const esp_partition_t *service = nb_esp_service_partition();
    if (esp_flash_get_physical_size(NULL, &physical_size) != ESP_OK ||
        physical_size < profile->flash_size || flash.geometry.size != profile->flash_size ||
        (profile->exact_physical_size && physical_size != profile->flash_size) ||
        !service || service != esp_ota_get_running_partition() || !application || !nvs ||
        !layout_matches(profile, service, application)) {
        ESP_LOGE(tag, "Flash map differs from the %s service profile", profile->name);
        return false;
    }
    return true;
}

static void print_status(const esp_partition_t *application, const esp_partition_t *nvs)
{
    const esp_partition_t *selected = esp_ota_get_boot_partition();
    const char *label = selected ? selected->label : "unknown";
    printf("service running; next=%s; app=0x%06" PRIx32 "/%" PRIu32 "; nvs=0x%06" PRIx32 "/%" PRIu32 "\n",
           label, application->address, application->size, nvs->address, nvs->size);
#if NABOOTLOADER_WEB || NABOOTLOADER_WIFI
    nb_esp_wifi_print_status();
#endif
    fflush(stdout);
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

void nb_esp_service_run(const nb_esp_service_profile *profile)
{
    const bool console_ready = start_console();
    const esp_partition_t *application = nb_esp_app_partition();
    const esp_partition_t *nvs = esp_partition_find_first(ESP_PARTITION_TYPE_DATA,
                                                         ESP_PARTITION_SUBTYPE_DATA_NVS, "nvs");
    if (!validate_flash(profile, application, nvs)) {
        return;
    }
    if (console_ready) {
        printf("NaBootloader USB: r status, a start application\n");
        fflush(stdout);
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
    if (!console_ready) {
        return;
    }
    print_status(application, nvs);
    while (true) {
        switch (getchar()) {
        case 'r':
            print_status(application, nvs);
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
