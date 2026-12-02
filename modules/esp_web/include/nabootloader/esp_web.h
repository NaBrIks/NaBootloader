#ifndef NABOOTLOADER_ESP_WEB_H
#define NABOOTLOADER_ESP_WEB_H

#include <esp_err.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Starts the configured station module and listens for NaBootloader requests. */
esp_err_t nb_esp_web_start(void);

#ifdef __cplusplus
}
#endif

#endif
