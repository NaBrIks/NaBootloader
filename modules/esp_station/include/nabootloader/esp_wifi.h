#ifndef NABOOTLOADER_ESP_WIFI_H
#define NABOOTLOADER_ESP_WIFI_H

#include <esp_err.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Service entry point. Loads shared profiles and starts the station task. */
esp_err_t nb_esp_wifi_start(void);

/* Prints profile counts and the current station IPv4 without accessing the manager. */
void nb_esp_wifi_print_status(void);

#ifdef __cplusplus
}
#endif

#endif
