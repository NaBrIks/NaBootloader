function(nabootloader_web_brand_option)
    set(default_name "NaBootloader")
    if(DEFINED ENV{NABOOTLOADER_PROJECT_NAME})
        set(default_name "$ENV{NABOOTLOADER_PROJECT_NAME}")
    endif()
    set(cache_description "Project name shown in NaBootloader web pages")
    set(NABOOTLOADER_PROJECT_NAME "${default_name}" CACHE STRING "${cache_description}")

    # HTML collapses line breaks in text. Normalize them before CMake saves the
    # cache, which would otherwise truncate a multiline title on reconfigure.
    string(REGEX REPLACE "[\r\n]+" " " project_name "${NABOOTLOADER_PROJECT_NAME}")
    if(NOT project_name STREQUAL NABOOTLOADER_PROJECT_NAME)
        set(NABOOTLOADER_PROJECT_NAME "${project_name}" CACHE STRING "${cache_description}" FORCE)
    endif()
    set(nabootloader_web_project_name "${project_name}" PARENT_SCOPE)
endfunction()

function(nabootloader_web_brand output_directory)
    if(NOT DEFINED nabootloader_web_project_name)
        nabootloader_web_brand_option()
    endif()

    # The name is embedded in HTML text inside a C++ string literal.
    string(REPLACE "&" "&amp;" NB_BOOTLOADER_NAME "${nabootloader_web_project_name}")
    string(REPLACE "<" "&lt;" NB_BOOTLOADER_NAME "${NB_BOOTLOADER_NAME}")
    string(REPLACE ">" "&gt;" NB_BOOTLOADER_NAME "${NB_BOOTLOADER_NAME}")
    string(REPLACE "\"" "&quot;" NB_BOOTLOADER_NAME "${NB_BOOTLOADER_NAME}")
    string(REPLACE "'" "&#39;" NB_BOOTLOADER_NAME "${NB_BOOTLOADER_NAME}")
    string(REPLACE "\\" "\\\\" NB_BOOTLOADER_NAME "${NB_BOOTLOADER_NAME}")

    configure_file("${CMAKE_CURRENT_FUNCTION_LIST_DIR}/bootloader_brand.hpp.in"
        "${output_directory}/bootloader_brand.hpp" @ONLY NEWLINE_STYLE LF)
endfunction()
