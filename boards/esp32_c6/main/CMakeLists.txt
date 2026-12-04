idf_component_register(SRCS "main.c" "../../esp_idf_service/service.c"
    PRIV_INCLUDE_DIRS "../../esp_idf_service"
    PRIV_REQUIRES esp_idf app_update spi_flash esp_system freertos esp_driver_usb_serial_jtag)
if(NABOOTLOADER_WEB)
    idf_component_optional_requires(PRIVATE esp_web)
endif()
if(NABOOTLOADER_WEB OR NABOOTLOADER_WIFI)
    idf_component_optional_requires(PRIVATE esp_station)
endif()

target_compile_definitions(${COMPONENT_LIB} PRIVATE
    NABOOTLOADER_WEB=$<BOOL:${NABOOTLOADER_WEB}>
    NABOOTLOADER_WIFI=$<BOOL:${NABOOTLOADER_WIFI}>)
