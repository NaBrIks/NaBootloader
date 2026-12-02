set(NABOOTLOADER_LITTLEFS_PATH "" CACHE PATH "Directory with upstream lfs.c and lfs_util.c")
foreach(source lfs.c lfs.h lfs_util.c lfs_util.h)
    if(NOT EXISTS "${NABOOTLOADER_LITTLEFS_PATH}/${source}")
        message(FATAL_ERROR "Set NABOOTLOADER_LITTLEFS_PATH to the LittleFS sources")
    endif()
endforeach()

set(nb_littlefs_sources "${NABOOTLOADER_LITTLEFS_PATH}/lfs.c"
    "${NABOOTLOADER_LITTLEFS_PATH}/lfs_util.c")
set(nb_littlefs_definitions LFS_NO_MALLOC LFS_NO_DEBUG LFS_NO_WARN LFS_NO_ERROR)
