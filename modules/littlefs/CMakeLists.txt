set(NABOOTLOADER_LITTLEFS_PATH "" CACHE PATH "Directory with upstream lfs.c and lfs_util.c")
foreach(source lfs.c lfs.h lfs_util.c lfs_util.h)
    if(NOT EXISTS "${NABOOTLOADER_LITTLEFS_PATH}/${source}")
        message(FATAL_ERROR "Set NABOOTLOADER_LITTLEFS_PATH to the LittleFS sources")
    endif()
endforeach()

add_library(nabootloader_littlefs STATIC
    "${NABOOTLOADER_LITTLEFS_PATH}/lfs.c"
    "${NABOOTLOADER_LITTLEFS_PATH}/lfs_util.c")
target_include_directories(nabootloader_littlefs PUBLIC "${NABOOTLOADER_LITTLEFS_PATH}")
target_compile_definitions(nabootloader_littlefs PUBLIC LFS_NO_MALLOC LFS_NO_DEBUG LFS_NO_WARN LFS_NO_ERROR)

target_link_libraries(nabootloader_pico2_w PRIVATE nabootloader_littlefs)
target_sources(nabootloader_pico2_w PRIVATE web.cpp)
set_property(TARGET nabootloader_pico2_w APPEND PROPERTY NB_WEB_MODULES "${CMAKE_CURRENT_SOURCE_DIR}/module.inc")
