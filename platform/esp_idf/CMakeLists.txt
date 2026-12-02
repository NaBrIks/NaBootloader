idf_component_register(
    SRCS "esp_flash_port.c" "boot.c" "../../src/flash.c"
    INCLUDE_DIRS "include" "../../include"
    REQUIRES esp_partition
    PRIV_REQUIRES app_update esp_system freertos spi_flash)
