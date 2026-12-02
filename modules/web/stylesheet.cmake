function(nabootloader_web_stylesheet output_directory)
    set(stylesheet "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/bootloader.css")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${stylesheet}")
    file(READ "${stylesheet}" NB_BOOTLOADER_CSS)
    configure_file("${CMAKE_CURRENT_FUNCTION_LIST_DIR}/bootloader_style_data.hpp.in"
        "${output_directory}/bootloader_style_data.hpp" @ONLY NEWLINE_STYLE LF)
endfunction()
