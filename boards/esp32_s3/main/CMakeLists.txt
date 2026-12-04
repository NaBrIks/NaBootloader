idf_component_register(SRCS "main.c" "../../esp_idf_service/service.c"
    PRIV_INCLUDE_DIRS "../../esp_idf_service"
    PRIV_REQUIRES esp_idf app_update esp_psram spi_flash esp_system freertos esp_driver_usb_serial_jtag
                  esp_web esp_station)
target_compile_definitions(${COMPONENT_LIB} PRIVATE NABOOTLOADER_WEB=1 NABOOTLOADER_WIFI=0)
