#include "nabootloader/esp_idf.h"

#include "esp_flash.h"
#include "esp_flash_encrypt.h"
#include "esp_ota_ops.h"
#include "sdkconfig.h"

enum { ERASE_SIZE = 4096 };

static nb_status read_flash(void *context, nb_span span, void *data)
{
    return esp_flash_read(context, data, span.offset, span.size) == ESP_OK ? NB_OK : NB_IO;
}

static nb_status erase_flash(void *context, nb_span span)
{
    return esp_flash_erase_region(context, span.offset, span.size) == ESP_OK ? NB_OK : NB_IO;
}

static nb_status program_flash(void *context, nb_span span, const void *data)
{
    return esp_flash_write(context, data, span.offset, span.size) == ESP_OK ? NB_OK : NB_IO;
}

nb_status nb_esp_flash_init(nb_flash *flash, const nb_span *protected_ranges,
                            size_t protected_count)
{
    if (!flash) {
        return NB_INVALID;
    }
    if (esp_flash_encryption_enabled()) {
        return NB_PROTECTED;
    }
    uint32_t size;
    if (esp_flash_get_size(NULL, &size) != ESP_OK) {
        return NB_IO;
    }
    const nb_geometry geometry = {size, ERASE_SIZE, 1};
    const nb_flash_ops ops = {read_flash, erase_flash, program_flash};
    nb_flash configured;
    const nb_status status = nb_flash_init(&configured, geometry, ops, NULL,
                                          protected_ranges, protected_count);
    if (status != NB_OK) {
        return status;
    }

    const esp_partition_t *running = esp_ota_get_running_partition();
    bool covers_bootstrap = false;
    bool covers_image = false;
    for (size_t i = 0; i < protected_count; ++i) {
        const nb_span range = protected_ranges[i];
        const uint32_t end = range.offset + range.size;
        covers_bootstrap |= range.offset == 0 &&
                            end >= CONFIG_PARTITION_TABLE_OFFSET + ERASE_SIZE;
        covers_image |= range.offset <= running->address &&
                        end >= running->address + running->size;
    }
    if (!covers_bootstrap || !covers_image) {
        return NB_PROTECTED;
    }
    *flash = configured;
    return NB_OK;
}
