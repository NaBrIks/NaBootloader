if(NOT TARGET pico_stdlib OR NOT PICO_RP2350)
    message(FATAL_ERROR "Initialize Pico SDK for an RP2350 target before adding this port")
endif()

add_library(nabootloader_rp2350 STATIC flash.c boot.c layout.c)
target_include_directories(nabootloader_rp2350 PUBLIC include)
target_link_libraries(nabootloader_rp2350 PUBLIC nabootloader
    PRIVATE pico_bootrom pico_flash hardware_flash hardware_watchdog pico_sha256)
