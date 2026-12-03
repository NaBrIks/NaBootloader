idf_component_register(SRCS "../web.cpp" "esp_littlefs_storage.cpp"
    INCLUDE_DIRS ".."
    PRIV_REQUIRES esp_access esp_idf esp_partition spi_flash NaWServer)

include("${CMAKE_CURRENT_LIST_DIR}/../littlefs_sources.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/../../web/branding.cmake")
nabootloader_web_brand("${CMAKE_BINARY_DIR}/web-brand")
target_sources(${COMPONENT_LIB} PRIVATE ${nb_littlefs_sources})
target_include_directories(${COMPONENT_LIB} PRIVATE
    "${NABOOTLOADER_LITTLEFS_PATH}" "${CMAKE_BINARY_DIR}/web-brand")
target_compile_definitions(${COMPONENT_LIB} PRIVATE ${nb_littlefs_definitions})
