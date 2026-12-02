#include "storage.hpp"
#include "board_layout.h"
#include "nabootloader/rp2350.h"
#include "boot/picobin.h"
#include "pico.h"
#include <atomic>
#include <cstring>

namespace nb::web
{
    namespace
    {
        constexpr nb_span protected_ranges[]{{0, NB_APP_OFFSET}};
        std::atomic<bool> busy{false};
    }

    bool lockLittlefs() { return !busy.exchange(true); }
    void unlockLittlefs() { busy.store(false); }
    bool littlefsBusy() { return busy.load(); }
    std::size_t littlefsUploadLimit() { return PICO_FLASH_SIZE_BYTES; }

    bool findLittlefsFlash(nb_flash &flash, nb_span &region)
    {
        const int count = nb_rp2350_partition_count();
        nb_rp2350_partition app{};
        if(nb_rp2350_partition_read(3, &app) != NB_OK || app.span.offset != NB_APP_OFFSET) return false;
        for(int i = 4; i < count; ++i)
        {
            nb_rp2350_partition part{};
            if(nb_rp2350_partition_read(i, &part) != NB_OK || std::strcmp(part.name, "LittleFS")) continue;
            constexpr auto required = PICOBIN_PARTITION_PERMISSION_S_W_BITS | PICOBIN_PARTITION_PERMISSION_S_R_BITS;
            if((part.flags & required) != required || part.span.offset < app.span.offset + app.span.size ||
               part.span.offset >= PICO_FLASH_SIZE_BYTES || part.span.size > PICO_FLASH_SIZE_BYTES - part.span.offset ||
               nb_rp2350_flash_init(&flash, protected_ranges, 1) != NB_OK) return false;
            region = part.span;
            return true;
        }
        return false;
    }
}
