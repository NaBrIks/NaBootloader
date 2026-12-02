#include "access_storage.hpp"

#include "freertos/FreeRTOS.h"
#include "nvs.h"
#include "nvs_flash.h"

namespace nb::web::detail
{
    namespace
    {
        portMUX_TYPE key_lock = portMUX_INITIALIZER_UNLOCKED;
    }

    void initializeAccessLock() {}
    void lockAccessState() { portENTER_CRITICAL(&key_lock); }
    void unlockAccessState() { portEXIT_CRITICAL(&key_lock); }

    AccessRead readAccessRecord(AccessRecord &record, std::size_t &size)
    {
        if(nvs_flash_init() != ESP_OK) return AccessRead::error;
        nvs_handle_t handle;
        auto result = nvs_open(access_space, NVS_READONLY, &handle);
        if(result == ESP_OK)
        {
            result = nvs_get_blob(handle, access_record_key, record.data(), &size);
            nvs_close(handle);
        }
        if(result == ESP_ERR_NVS_NOT_FOUND) return AccessRead::missing;
        return result == ESP_OK ? AccessRead::found : AccessRead::error;
    }

    bool writeAccessRecord(std::string_view record)
    {
        nvs_handle_t handle;
        auto result = nvs_open(access_space, NVS_READWRITE, &handle);
        if(result != ESP_OK) return false;
        result = nvs_set_blob(handle, access_record_key, record.data(), record.size());
        if(result == ESP_OK) result = nvs_commit(handle);
        nvs_close(handle);
        return result == ESP_OK;
    }
}
