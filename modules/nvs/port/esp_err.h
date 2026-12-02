#ifndef NABOOTLOADER_NVS_PORT_ESP_ERR_H
#define NABOOTLOADER_NVS_PORT_ESP_ERR_H

typedef int esp_err_t;
#define ESP_OK                    0
#define ESP_FAIL                 -1
#define ESP_ERR_NO_MEM            0x101
#define ESP_ERR_INVALID_ARG       0x102
#define ESP_ERR_INVALID_STATE     0x103
#define ESP_ERR_NOT_ALLOWED       0x10d
#define ESP_ERR_FLASH_OP_FAIL     0x6001
#endif
