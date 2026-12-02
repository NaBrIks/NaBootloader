#include "access_storage.hpp"

#if NB_ACCESS_PRIVATE_KEY
#include "bootloader_key.h"
#endif

#include <atomic>
#include <cstring>

namespace nb::web
{
    namespace
    {
        constexpr char record_version = 1;
#if NB_ACCESS_PRIVATE_KEY
        constexpr std::string_view initial_key = NABOOTLOADER_ACCESS_KEY;
#else
        constexpr std::string_view initial_key = "";
#endif

        constexpr bool validKey(std::string_view key)
        {
            if(key.size() > access_key_limit) return false;
            for(const unsigned char byte : key)
                if(byte < 0x21 || byte > 0x7e) return false;
            return true;
        }

        static_assert(validKey(initial_key), "Initial update key must be at most 63 visible ASCII bytes");

        detail::AccessRecord effective{};
        std::size_t effective_size = 0;
        bool attempted = false;
        bool writing = false;
        std::atomic<bool> initialized{false};

        struct StateLock
        {
            StateLock() { detail::lockAccessState(); }
            ~StateLock() { detail::unlockAccessState(); }
        };
    }

    bool initializeAccessKey()
    {
        if(attempted) return initialized.load();
        attempted = true;

        std::size_t record_size = effective.size();
        switch(detail::readAccessRecord(effective, record_size))
        {
        case detail::AccessRead::found:
            if(!record_size || record_size > effective.size() || effective[0] != record_version ||
               !validKey({effective.data() + 1, record_size - 1})) return false;
            effective_size = record_size - 1;
            break;
        case detail::AccessRead::missing:
            effective[0] = record_version;
            if(!initial_key.empty()) std::memcpy(effective.data() + 1, initial_key.data(), initial_key.size());
            effective_size = initial_key.size();
            break;
        case detail::AccessRead::error:
            return false;
        }

        detail::initializeAccessLock();
        initialized.store(true);
        return true;
    }

    bool accessKeyRequired()
    {
        if(!initialized.load()) return true;
        const StateLock lock;
        return effective_size != 0;
    }

    bool authorized(std::string_view supplied)
    {
        if(!initialized.load()) return false;
        const StateLock lock;
        if(!effective_size) return true;
        if(supplied.size() != effective_size) return false;
        unsigned mismatch = 0;
        for(std::size_t i = 0; i < effective_size; ++i)
            mismatch |= static_cast<unsigned char>(supplied[i] ^ effective[i + 1]);
        return mismatch == 0;
    }

    AccessKeyResult setAccessKey(std::string_view key)
    {
        if(!validKey(key)) return AccessKeyResult::invalid;
        if(!initialized.load()) return AccessKeyResult::storage_error;
        {
            const StateLock lock;
            if(writing) return AccessKeyResult::busy;
            writing = true;
        }

        detail::AccessRecord next{};
        next[0] = record_version;
        if(!key.empty()) std::memcpy(next.data() + 1, key.data(), key.size());
        detail::AccessRecord check{};
        std::size_t check_size = check.size();
        const auto record_size = key.size() + 1;
        const bool saved = detail::writeAccessRecord({next.data(), record_size}) &&
            detail::readAccessRecord(check, check_size) == detail::AccessRead::found &&
            check_size == record_size && std::memcmp(check.data(), next.data(), record_size) == 0;
        {
            const StateLock lock;
            if(saved)
            {
                effective = next;
                effective_size = key.size();
            }
            writing = false;
        }
        return saved ? AccessKeyResult::ok : AccessKeyResult::storage_error;
    }
}
