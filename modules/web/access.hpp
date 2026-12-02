#pragma once

#include <string_view>

namespace nb::web
{
    inline constexpr std::size_t access_key_limit = 63;
    inline constexpr char access_path[] = "/api/bootloader/access";
    inline constexpr char enter_path[] = "/api/bootloader/enter";
    inline constexpr char status_path[] = "/api/bootloader/status";
    inline constexpr char key_header[] = "X-Update-Key";

    enum class AccessKeyResult { ok, invalid, storage_error, busy };

    // Call once at startup before publishing routes. Read errors fail closed.
    bool initializeAccessKey();
    bool accessKeyRequired();
    bool authorized(std::string_view supplied);

    // Task context only. An empty value persists an explicit unprotected mode.
    AccessKeyResult setAccessKey(std::string_view key);
}
