#include <stdio.h>

#include "esp_ota_ops.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nabootloader/esp_idf.h"

void app_main(void)
{
    const esp_partition_t *running = esp_ota_get_running_partition();
    if (running != nb_esp_app_partition()) {
        printf("OTA probe error: wrong slot\n");
        return;
    }
    esp_ota_img_states_t state;
    const esp_err_t read_state = esp_ota_get_state_partition(running, &state);
    if (read_state != ESP_OK) {
        printf("OTA probe state failed: %s\n", esp_err_to_name(read_state));
        return;
    }
    if (state == ESP_OTA_IMG_PENDING_VERIFY) {
        const esp_err_t confirmed = esp_ota_mark_app_valid_cancel_rollback();
        if (confirmed != ESP_OK) {
            printf("OTA probe confirmation failed: %s\n", esp_err_to_name(confirmed));
            return;
        }
    }

    printf("NaBootloader OTA probe running in %s; r status, s request service\n",
           running->label);
    while (true) {
        switch (getchar()) {
        case 'r':
            printf("OTA probe running: %s\n", running->label);
            break;
        case 's': {
            const esp_err_t result = nb_esp_request_service();
            printf("OTA probe service request failed: %s\n", esp_err_to_name(result));
            break;
        }
        case EOF:
            clearerr(stdin);
            vTaskDelay(pdMS_TO_TICKS(40));
            break;
        default:
            break;
        }
    }
}
