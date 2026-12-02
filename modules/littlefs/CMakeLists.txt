include(littlefs_sources.cmake)

add_library(nabootloader_littlefs STATIC ${nb_littlefs_sources})
target_include_directories(nabootloader_littlefs PUBLIC "${NABOOTLOADER_LITTLEFS_PATH}")
target_compile_definitions(nabootloader_littlefs PUBLIC ${nb_littlefs_definitions})

target_link_libraries(nabootloader_pico2_w PRIVATE nabootloader_littlefs)
target_sources(nabootloader_pico2_w PRIVATE web.cpp pico_storage.cpp)
set_property(TARGET nabootloader_pico2_w APPEND PROPERTY NB_WEB_MODULES "${CMAKE_CURRENT_SOURCE_DIR}/module.inc")
