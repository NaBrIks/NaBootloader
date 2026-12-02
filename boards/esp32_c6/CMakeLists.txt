cmake_minimum_required(VERSION 3.21)

option(NABOOTLOADER_WIFI "Connect to saved Wi-Fi networks" OFF)
option(NABOOTLOADER_WEB "Serve the Wi-Fi firmware update interface" OFF)
set(NABOOTLOADER_NAWFSTORE_PATH "${CMAKE_CURRENT_LIST_DIR}/../../../NaWFstore"
    CACHE PATH "NaWFstore ESP-IDF component directory")
set(NABOOTLOADER_NAWSERVER_PATH "${CMAKE_CURRENT_LIST_DIR}/../../../NaWServer"
    CACHE PATH "NaWServer ESP-IDF component directory")
set(NABOOTLOADER_KEY_DIR "$ENV{NABOOTLOADER_KEY_DIR}"
    CACHE PATH "Directory containing the private bootloader_key.h")

set(nabootloader_root "${CMAKE_CURRENT_LIST_DIR}/../..")
list(APPEND EXTRA_COMPONENT_DIRS "${nabootloader_root}/platform/esp_idf")
if(NABOOTLOADER_WIFI OR NABOOTLOADER_WEB)
    set(NAWFSTORE_WITH_NVS ON)
    set(NAWFSTORE_WITH_CONSOLE OFF)
    set(NAWFSTORE_WITH_WEB OFF)
    set(NAWFSTORE_WITH_SOFTAP OFF)
    set(NAWFSTORE_WITH_BOOTSTRAP OFF)
    set(NAWFSTORE_MAX_PROFILES 5)
    list(APPEND EXTRA_COMPONENT_DIRS "${nabootloader_root}/modules/esp_station"
         "${NABOOTLOADER_NAWFSTORE_PATH}")
endif()
if(NABOOTLOADER_WEB)
    if(NOT EXISTS "${NABOOTLOADER_KEY_DIR}/bootloader_key.h")
        message(FATAL_ERROR "NABOOTLOADER_KEY_DIR must contain the private bootloader_key.h")
    endif()
    list(APPEND EXTRA_COMPONENT_DIRS "${nabootloader_root}/modules/esp_web"
         "${NABOOTLOADER_NAWSERVER_PATH}")
endif()

# Keep the build dependency graph limited to the selected modules.
set(COMPONENTS main esp_vfs_console)
if(NABOOTLOADER_WEB)
    list(APPEND COMPONENTS esp_web)
elseif(NABOOTLOADER_WIFI)
    list(APPEND COMPONENTS esp_station)
endif()
if(EXISTS "$ENV{IDF_PATH}/components/__pio_env/CMakeLists.txt")
    list(APPEND COMPONENTS __pio_env)
endif()
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(nabootloader_esp32_c6)
