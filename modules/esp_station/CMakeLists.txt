idf_component_register(SRCS wifi.cpp INCLUDE_DIRS include
    REQUIRES esp_common PRIV_REQUIRES NaWFstore esp_event esp_netif freertos log nvs_flash)
