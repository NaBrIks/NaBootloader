idf_component_register(SRCS "main.c"
    PRIV_REQUIRES esp_idf app_update spi_flash esp_system freertos)
if(NABOOTLOADER_WEB)
    idf_component_optional_requires(PRIVATE esp_web)
endif()
if(NABOOTLOADER_WEB OR NABOOTLOADER_WIFI)
    idf_component_optional_requires(PRIVATE esp_station)
endif()

target_compile_definitions(${COMPONENT_LIB} PRIVATE
    NABOOTLOADER_WEB=$<BOOL:${NABOOTLOADER_WEB}>
    NABOOTLOADER_WIFI=$<BOOL:${NABOOTLOADER_WIFI}>)
