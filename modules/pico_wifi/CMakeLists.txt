set(NABOOTLOADER_PICO_WIFI_PROFILE 0 CACHE STRING "NaWFstore profile ID for this Pico (0 uses the configured priorities)")
if(NOT NABOOTLOADER_PICO_WIFI_PROFILE MATCHES "^[0-9]+$")
    message(FATAL_ERROR "NABOOTLOADER_PICO_WIFI_PROFILE must be an unsigned profile ID")
endif()
add_library(nabootloader_pico_wifi STATIC wifi.cpp "${NABOOTLOADER_NAWFSTORE_PATH}/src/core/manager.cpp")
target_include_directories(nabootloader_pico_wifi PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}"
    PRIVATE "${NABOOTLOADER_PICO_LAYOUT_HEADERS}" "${NABOOTLOADER_NAWFSTORE_PATH}/include")
target_compile_options(nabootloader_pico_wifi PRIVATE -Os $<$<COMPILE_LANGUAGE:CXX>:-fno-exceptions;-fno-rtti>)
target_compile_definitions(nabootloader_pico_wifi PRIVATE
    NAWFSTORE_WITH_SOFTAP=0 NAWFSTORE_WITH_BOOTSTRAP=0 NAWFSTORE_WITH_CONSOLE=0 NAWFSTORE_WITH_WEB=0
    NABOOTLOADER_PICO_WIFI_PROFILE=${NABOOTLOADER_PICO_WIFI_PROFILE})
target_compile_features(nabootloader_pico_wifi PRIVATE cxx_std_17)
target_link_libraries(nabootloader_pico_wifi PUBLIC nabootloader_rp2350 nabootloader_nvs
    pico_cyw43_arch_lwip_sys_freertos FreeRTOS-Kernel-Heap4)
