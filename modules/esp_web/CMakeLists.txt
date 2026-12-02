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
target_include_directories(${COMPONENT_LIB} PRIVATE
    "${CMAKE_CURRENT_BINARY_DIR}" "${NABOOTLOADER_KEY_DIR}" ../web)
