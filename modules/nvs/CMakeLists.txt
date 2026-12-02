enable_language(CXX)

set(upstream vendor/esp-idf)
add_library(nabootloader_nvs STATIC
    src/store.cpp src/esp_crc.c
    ${upstream}/nvs_item_hash_list.cpp
    ${upstream}/nvs_page.cpp
    ${upstream}/nvs_pagemanager.cpp
    ${upstream}/nvs_storage.cpp
    ${upstream}/nvs_types.cpp
)
target_include_directories(nabootloader_nvs PUBLIC include PRIVATE port ${upstream})
target_compile_features(nabootloader_nvs PRIVATE cxx_std_17)
target_compile_definitions(nabootloader_nvs PRIVATE NO_DEBUG_STORAGE)
if(CMAKE_CROSSCOMPILING AND CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(nabootloader_nvs PRIVATE -fno-exceptions -fno-rtti)
endif()
target_link_libraries(nabootloader_nvs PUBLIC nabootloader)

if(BUILD_TESTING AND NOT CMAKE_CROSSCOMPILING)
    add_executable(nabootloader_nvs_tests tests/recovery.cpp)
    target_link_libraries(nabootloader_nvs_tests PRIVATE nabootloader_nvs)
    add_test(NAME nabootloader.nvs_recovery COMMAND nabootloader_nvs_tests
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/esp-idf.bin")
endif()
