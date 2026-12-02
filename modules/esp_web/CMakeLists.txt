idf_component_register(SRCS service.cpp INCLUDE_DIRS include
    REQUIRES esp_common PRIV_REQUIRES esp_idf esp_station NaWServer app_update
    bootloader_support esp_system esp_timer log mbedtls)

if(NOT EXISTS "${NABOOTLOADER_KEY_DIR}/bootloader_key.h")
    message(FATAL_ERROR "NaBootloader Web needs a private bootloader_key.h in NABOOTLOADER_KEY_DIR")
endif()
if(NOT CONFIG_NAWSERVER_SERVER OR NOT CONFIG_NAWSERVER_TCP_MANAGED)
    message(FATAL_ERROR "NaBootloader Web needs the NaWServer managed HTTP server")
endif()
set(hash_js "${NABOOTLOADER_NAWSERVER_PATH}/examples/compact/web/sha256.mjs")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${hash_js}")
file(READ "${hash_js}" NB_FIRMWARE_HASH_JS)
configure_file(firmware_hash.hpp.in firmware_hash.hpp @ONLY)
target_add_binary_data(${COMPONENT_LIB} "${CMAKE_CURRENT_LIST_DIR}/../web/bootloader.css" BINARY)
target_include_directories(${COMPONENT_LIB} PRIVATE
    "${CMAKE_CURRENT_BINARY_DIR}" "${NABOOTLOADER_KEY_DIR}" ../web)

set(web_module_includes "")
foreach(web_module IN LISTS NABOOTLOADER_ESP_WEB_MODULES)
    idf_component_optional_requires(PRIVATE ${web_module})
    idf_component_get_property(web_module_dir ${web_module} COMPONENT_DIR)
    string(APPEND web_module_includes "#include \"${web_module_dir}/module.inc\"\n")
endforeach()
file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/web_modules.inc" CONTENT "${web_module_includes}")
if(esp_partitions IN_LIST NABOOTLOADER_ESP_WEB_MODULES)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE NB_WEB_ESP_PARTITIONS=1)
endif()
