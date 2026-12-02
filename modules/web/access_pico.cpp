#include "access_storage.hpp"

#include "board_layout.h"
#include "nabootloader/nvs.h"
#include "nabootloader/rp2350.h"
#include "pico/critical_section.h"

namespace nb::web::detail
{
    namespace
    {
        critical_section_t key_lock;
        constexpr nb_span protected_ranges[] = {
            {0, NB_NVS_OFFSET},
            {NB_NVS_INTENT_OFFSET + NB_NVS_INTENT_SIZE,
             PICO_FLASH_SIZE_BYTES - (NB_NVS_INTENT_OFFSET + NB_NVS_INTENT_SIZE)}
        };

        nb_nvs *mount(nb_flash &flash)
        {
            nb_nvs *store = nullptr;
            if(nb_rp2350_flash_init(&flash, protected_ranges, 2) != NB_OK) return nullptr;
            return nb_nvs_mount(&flash, {NB_NVS_OFFSET, NB_NVS_SIZE}, NB_NVS_INTENT_OFFSET, &store) == NB_NVS_OK
                ? store : nullptr;
        }
    }

    void initializeAccessLock() { critical_section_init(&key_lock); }
    void lockAccessState() { critical_section_enter_blocking(&key_lock); }
    void unlockAccessState() { critical_section_exit(&key_lock); }

    AccessRead readAccessRecord(AccessRecord &record, std::size_t &size)
    {
        nb_flash flash;
        auto *store = mount(flash);
        if(!store) return AccessRead::error;
        const auto result = nb_nvs_get(store, access_space, access_record_key, record.data(), &size);
        nb_nvs_unmount(store);
        if(result == NB_NVS_NOT_FOUND) return AccessRead::missing;
        return result == NB_NVS_OK ? AccessRead::found : AccessRead::error;
    }

    bool writeAccessRecord(std::string_view record)
    {
        nb_flash flash;
        auto *store = mount(flash);
        if(!store) return false;
        const auto result = nb_nvs_set(store, access_space, access_record_key, record.data(), record.size());
        nb_nvs_unmount(store);
        return result == NB_NVS_OK;
    }
}
