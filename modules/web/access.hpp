#pragma once

#include "bootloader_key.h"
#include <string_view>

namespace nb::web
{
    inline bool authorized(std::string_view supplied)
    {
        constexpr std::string_view secret = NABOOTLOADER_ACCESS_KEY;
        static_assert(secret.size() >= 32, "Set a private installation key");
        if(supplied.size() != secret.size())
            return false;
        unsigned mismatch = 0;
        for(std::size_t i = 0; i < secret.size(); ++i)
            mismatch |= static_cast<unsigned char>(supplied[i] ^ secret[i]);
        return mismatch == 0;
    }

    inline constexpr char enter_path[] = "/api/bootloader/enter";
    inline constexpr char status_path[] = "/api/bootloader/status";
    inline constexpr char key_header[] = "X-Update-Key";
}
