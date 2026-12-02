#include "nabootloader/esp_idf.h"

#include "esp_ota_ops.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"

static portMUX_TYPE guard_mux = portMUX_INITIALIZER_UNLOCKED;
static bool operation_active;

const esp_partition_t *nb_esp_service_partition(void)
{
    return esp_partition_find_first(ESP_PARTITION_TYPE_APP,
                                    ESP_PARTITION_SUBTYPE_APP_FACTORY, NULL);
}

const esp_partition_t *nb_esp_app_partition(void)
{
    return esp_partition_find_first(ESP_PARTITION_TYPE_APP,
                                    ESP_PARTITION_SUBTYPE_APP_OTA_0, NULL);
}

bool nb_esp_try_lock(void)
{
    portENTER_CRITICAL(&guard_mux);
    const bool acquired = !operation_active;
    operation_active = true;
    portEXIT_CRITICAL(&guard_mux);
    return acquired;
}

void nb_esp_unlock(void)
{
    portENTER_CRITICAL(&guard_mux);
    operation_active = false;
    portEXIT_CRITICAL(&guard_mux);
}

esp_err_t nb_esp_select_service(void)
{
    const esp_partition_t *service = nb_esp_service_partition();
    if (!service) {
        return ESP_ERR_NOT_FOUND;
    }
    const esp_partition_t *selected = esp_ota_get_boot_partition();
    const esp_partition_t *running = esp_ota_get_running_partition();
    if (selected == service && running == service) {
        return ESP_OK;
    }
    return esp_ota_set_boot_partition(service);
}

esp_err_t nb_esp_select_application(void)
{
    const esp_partition_t *application = nb_esp_app_partition();
    return application ? esp_ota_set_boot_partition(application) : ESP_ERR_NOT_FOUND;
}

esp_err_t nb_esp_request_service(void)
{
    if (!nb_esp_try_lock()) {
        return ESP_ERR_INVALID_STATE;
    }
    const esp_err_t result = nb_esp_select_service();
    if (result == ESP_OK) {
        esp_restart();
    }
    nb_esp_unlock();
    return result;
}
