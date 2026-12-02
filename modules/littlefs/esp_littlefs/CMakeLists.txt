idf_component_register(SRCS "../web.cpp" "esp_littlefs_storage.cpp"
    INCLUDE_DIRS ".."
    PRIV_REQUIRES esp_idf esp_partition spi_flash NaWServer)

include("${CMAKE_CURRENT_LIST_DIR}/../littlefs_sources.cmake")
target_sources(${COMPONENT_LIB} PRIVATE ${nb_littlefs_sources})
target_include_directories(${COMPONENT_LIB} PRIVATE "../../web"
    "${NABOOTLOADER_KEY_DIR}" "${NABOOTLOADER_LITTLEFS_PATH}")
target_compile_definitions(${COMPONENT_LIB} PRIVATE ${nb_littlefs_definitions})
