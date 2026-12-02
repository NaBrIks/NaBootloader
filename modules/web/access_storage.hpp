#pragma once

#include <array>
#include "access.hpp"

namespace nb::web::detail
{
    inline constexpr char access_space[] = "nabootloader";
    inline constexpr char access_record_key[] = "update_key";
    using AccessRecord = std::array<char, access_key_limit + 1>;

    enum class AccessRead { found, missing, error };

    void initializeAccessLock();
    void lockAccessState();
    void unlockAccessState();
    AccessRead readAccessRecord(AccessRecord &record, std::size_t &size);
    bool writeAccessRecord(std::string_view record);
}
