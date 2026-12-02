#include "storage.hpp"
#include "nabootloader/esp_idf.h"
#include "esp_flash.h"
#include "lfs.h"

namespace nb::web
{
    bool lockLittlefs() { return nb_esp_try_lock(); }
    void unlockLittlefs() { nb_esp_unlock(); }
    std::size_t littlefsUploadLimit() { return LFS_FILE_MAX; }

    bool findLittlefsFlash(nb_flash &flash, nb_span &region)
    {
        const auto *partition = esp_partition_find_first(
            ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_LITTLEFS, "littlefs");
        uint32_t flash_size;
        if(!partition || partition->encrypted || partition->readonly || !partition->size ||
           esp_flash_get_size(nullptr, &flash_size) != ESP_OK ||
           partition->address >= flash_size || partition->size > flash_size - partition->address ||
           partition->address % littlefs_sector || partition->size % littlefs_sector) return false;

        const uint32_t end = partition->address + partition->size;
        // The core platform binding additionally requires that the running
        // service and the boot chain lie in the protected space.
        static nb_span protected_ranges[2];
        protected_ranges[0] = {0, partition->address};
        protected_ranges[1] = {end, flash_size - end};
        if(nb_esp_flash_init(&flash, protected_ranges, end == flash_size ? 1 : 2) != NB_OK)
            return false;
        region = {partition->address, partition->size};
        return true;
    }
}
