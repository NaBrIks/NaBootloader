cmake_minimum_required(VERSION 3.21)

set(IDF_TARGET "esp32s3" CACHE STRING "SoC for the ESP32-S3 DevKitC N16R8 profile")
if(NOT IDF_TARGET STREQUAL "esp32s3")
    message(FATAL_ERROR "The ESP32-S3 DevKitC N16R8 profile requires IDF_TARGET=esp32s3")
endif()

set(NABOOTLOADER_NAWFSTORE_PATH "${CMAKE_CURRENT_LIST_DIR}/../../../NaWFstore"
    CACHE PATH "NaWFstore ESP-IDF component directory")
set(NABOOTLOADER_NAWSERVER_PATH "${CMAKE_CURRENT_LIST_DIR}/../../../NaWServer"
    CACHE PATH "NaWServer ESP-IDF component directory")
set(NABOOTLOADER_KEY_DIR "$ENV{NABOOTLOADER_KEY_DIR}"
    CACHE PATH "Optional directory containing private bootloader_key.h")

set(NAWFSTORE_WITH_NVS ON)
set(NAWFSTORE_WITH_CONSOLE OFF)
set(NAWFSTORE_WITH_WEB OFF)
set(NAWFSTORE_WITH_SOFTAP OFF)
set(NAWFSTORE_WITH_BOOTSTRAP OFF)
set(NAWFSTORE_MAX_PROFILES 5)

set(nabootloader_root "${CMAKE_CURRENT_LIST_DIR}/../..")
include("${nabootloader_root}/modules/web/branding.cmake")
nabootloader_web_brand_option()
list(APPEND EXTRA_COMPONENT_DIRS "${nabootloader_root}/platform/esp_idf"
    "${nabootloader_root}/modules/esp_station" "${NABOOTLOADER_NAWFSTORE_PATH}"
    "${nabootloader_root}/modules/esp_web" "${nabootloader_root}/modules/esp_access"
    "${nabootloader_root}/modules/esp_partitions" "${NABOOTLOADER_NAWSERVER_PATH}")
set(NABOOTLOADER_ESP_WEB_MODULES esp_partitions)
set(COMPONENTS main esp_vfs_console esp_web ${NABOOTLOADER_ESP_WEB_MODULES})
if(EXISTS "$ENV{IDF_PATH}/components/__pio_env/CMakeLists.txt")
    list(APPEND COMPONENTS __pio_env)
endif()
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(nabootloader_esp32_s3)
