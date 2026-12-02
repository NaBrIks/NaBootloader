#pragma once

#include "nabootloader/flash.h"
#include <cstddef>

namespace nb::web
{
    inline constexpr unsigned littlefs_sector = 4096;
    inline constexpr unsigned littlefs_page_size = 256;

    // The port holds its operation guard while LittleFS or its HTTP stream is open.
    bool lockLittlefs();
    void unlockLittlefs();
    bool findLittlefsFlash(nb_flash &flash, nb_span &region);
    std::size_t littlefsUploadLimit();
}
