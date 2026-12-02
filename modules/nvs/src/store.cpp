#include "nabootloader/nvs.h"

#include "nvs_storage.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <new>

namespace {

constexpr uint32_t sector_size = 4096;
constexpr uint32_t max_program_size = 256;
constexpr uint32_t erase_magic = 0x4e564552;

struct EraseIntent {
    uint32_t magic;
    uint32_t sector_offset;
    uint32_t inverse_offset;
};

class FlashPartition final : public nvs::Partition {
public:
    FlashPartition(const nb_flash *flash, nb_span span, uint32_t erase_intent_offset)
        : flash_(flash), span_(span), erase_intent_offset_(erase_intent_offset) {}

    const char *get_partition_name() override { return "nvs"; }
    uint32_t get_address() override { return span_.offset; }
    uint32_t get_size() override { return span_.size; }
    bool get_readonly() override { return false; }

    esp_err_t read_raw(size_t offset, void *data, size_t size) override
    {
        if (!contains(offset, size)) {
            return ESP_ERR_INVALID_ARG;
        }
        return checked(nb_flash_read(flash_, physical(offset, size), data));
    }

    esp_err_t read(size_t offset, void *data, size_t size) override
    {
        return read_raw(offset, data, size);
    }

    esp_err_t write_raw(size_t offset, const void *data, size_t size) override
    {
        if (!contains(offset, size) || !data) {
            return ESP_ERR_INVALID_ARG;
        }
        const auto *input = static_cast<const uint8_t *>(data);
        const size_t page_size = flash_->geometry.program_size;
        std::array<uint8_t, max_program_size> page;
        while (size) {
            const size_t in_page = offset % page_size;
            const size_t count = std::min(size, page_size - in_page);
            const nb_span target = physical(offset - in_page, page_size);
            page.fill(0xff);
            const nb_status read_result =
                nb_flash_read(flash_, physical(offset, count), page.data() + in_page);
            if (read_result != NB_OK) {
                return checked(read_result);
            }
            bool dirty = false;
            for (size_t i = 0; i < count; ++i) {
                const uint8_t current = page[in_page + i];
                // Send zeroes only for bits being cleared in this write.
                page[in_page + i] = static_cast<uint8_t>(~current | input[i]);
                dirty |= page[in_page + i] != 0xff;
            }
            if (dirty && nb_flash_program(flash_, target, page.data()) != NB_OK) {
                return ESP_ERR_FLASH_OP_FAIL;
            }
            offset += count;
            input += count;
            size -= count;
        }
        return ESP_OK;
    }

    esp_err_t write(size_t offset, const void *data, size_t size) override
    {
        return write_raw(offset, data, size);
    }

    esp_err_t erase_range(size_t offset, size_t size) override
    {
        if (!contains(offset, size) || offset % sector_size || !size || size % sector_size) {
            return ESP_ERR_INVALID_ARG;
        }
        for (; size; offset += sector_size, size -= sector_size) {
            const EraseIntent intent{erase_magic, static_cast<uint32_t>(offset),
                                     ~static_cast<uint32_t>(offset)};
            std::array<uint8_t, max_program_size> encoded;
            encoded.fill(0xff);
            std::memcpy(encoded.data(), &intent, sizeof(intent));
            if (nb_flash_program(flash_, {erase_intent_offset_, max_program_size}, encoded.data()) != NB_OK ||
                !read_and_match(intent) || recover_erase() != ESP_OK) {
                return ESP_ERR_FLASH_OP_FAIL;
            }
        }
        return ESP_OK;
    }

    esp_err_t recover_erase()
    {
        EraseIntent intent;
        if (nb_flash_read(flash_, {erase_intent_offset_, sizeof(intent)}, &intent) != NB_OK) {
            return ESP_ERR_FLASH_OP_FAIL;
        }
        if (intent.magic == UINT32_MAX && intent.sector_offset == UINT32_MAX &&
            intent.inverse_offset == UINT32_MAX) {
            return ESP_OK;
        }
        // A verified intent always precedes erasing a data sector. An incomplete
        // intent can be discarded. A surviving intent can safely be replayed:
        // the sector cannot be reused until the intent has been erased.
        if (intent.magic == erase_magic && intent.sector_offset == ~intent.inverse_offset &&
            intent.sector_offset % sector_size == 0 &&
            contains(intent.sector_offset, sector_size) &&
            nb_flash_erase(flash_, physical(intent.sector_offset, sector_size)) != NB_OK) {
            return ESP_ERR_FLASH_OP_FAIL;
        }
        return checked(nb_flash_erase(flash_, {erase_intent_offset_, sector_size}));
    }

private:
    bool read_and_match(const EraseIntent &expected) const
    {
        EraseIntent actual;
        return nb_flash_read(flash_, {erase_intent_offset_, sizeof(actual)}, &actual) == NB_OK &&
               actual.magic == expected.magic && actual.sector_offset == expected.sector_offset &&
               actual.inverse_offset == expected.inverse_offset;
    }

    bool contains(size_t offset, size_t size) const
    {
        return offset <= span_.size && size <= span_.size - offset;
    }

    nb_span physical(size_t offset, size_t size) const
    {
        return {span_.offset + static_cast<uint32_t>(offset), static_cast<uint32_t>(size)};
    }

    static esp_err_t checked(nb_status status)
    {
        return status == NB_OK ? ESP_OK : ESP_ERR_FLASH_OP_FAIL;
    }

    const nb_flash *flash_;
    nb_span span_;
    uint32_t erase_intent_offset_;
};

nb_nvs_result result(esp_err_t code)
{
    switch (code) {
    case ESP_OK: return NB_NVS_OK;
    case ESP_ERR_INVALID_ARG:
    case ESP_ERR_NVS_INVALID_NAME:
    case ESP_ERR_NVS_KEY_TOO_LONG:
    case ESP_ERR_NVS_VALUE_TOO_LONG: return NB_NVS_INVALID;
    case ESP_ERR_NO_MEM: return NB_NVS_NO_MEMORY;
    case ESP_ERR_NVS_NOT_FOUND: return NB_NVS_NOT_FOUND;
    case ESP_ERR_NVS_NOT_ENOUGH_SPACE:
    case ESP_ERR_NVS_NO_FREE_PAGES: return NB_NVS_NO_SPACE;
    case ESP_ERR_NVS_NEW_VERSION_FOUND: return NB_NVS_UNSUPPORTED_FORMAT;
    case ESP_ERR_NVS_TYPE_MISMATCH: return NB_NVS_TYPE_MISMATCH;
    default: return NB_NVS_IO;
    }
}

bool valid_name(const char *value)
{
    if (!value || !*value) {
        return false;
    }
    for (size_t i = 0; i < NVS_KEY_NAME_MAX_SIZE; ++i) {
        if (value[i] == '\0') {
            return true;
        }
    }
    return false;
}

}

struct nb_nvs {
    FlashPartition partition;
    nvs::Storage storage;

    nb_nvs(const nb_flash *flash, nb_span region, uint32_t erase_intent_offset)
        : partition(flash, region, erase_intent_offset), storage(&partition) {}
};

nb_nvs_result nb_nvs_mount(const nb_flash *flash, nb_span region,
                           uint32_t erase_intent_offset, nb_nvs **store)
{
    if (!store) {
        return NB_NVS_INVALID;
    }
    *store = nullptr;
    nb_partition layout[] = {{0, region, 0}, {1, {erase_intent_offset, sector_size}, 0}};
    if (region.offset > erase_intent_offset) {
        std::swap(layout[0], layout[1]);
    }
    if (!flash || flash->geometry.erase_size != sector_size ||
        flash->geometry.program_size == 0 ||
        flash->geometry.program_size > max_program_size ||
        region.size < 3 * sector_size || nb_layout_validate(flash, {layout, 2}) != NB_OK) {
        return NB_NVS_INVALID;
    }
    void *memory = std::malloc(sizeof(nb_nvs));
    if (!memory) {
        return NB_NVS_NO_MEMORY;
    }
    auto *instance = new (memory) nb_nvs(flash, region, erase_intent_offset);
    const auto recovered = instance->partition.recover_erase();
    const auto status = result(recovered == ESP_OK
        ? instance->storage.init(0, instance->partition.get_size() / sector_size)
        : recovered);
    if (status != NB_NVS_OK) {
        nb_nvs_unmount(instance);
        return status;
    }
    *store = instance;
    return NB_NVS_OK;
}

void nb_nvs_unmount(nb_nvs *store)
{
    if (store) {
        store->~nb_nvs();
        std::free(store);
    }
}

nb_nvs_result nb_nvs_get(nb_nvs *store, const char *space, const char *key, void *data, size_t *size)
{
    if (!store || !valid_name(space) || !valid_name(key) || !size) {
        return NB_NVS_INVALID;
    }
    uint8_t index;
    auto error = store->storage.createOrOpenNamespace(space, false, index);
    if (error != ESP_OK) {
        return result(error);
    }
    size_t required = 0;
    error = store->storage.getItemDataSize(index, nvs::ItemType::BLOB, key, required);
    if (error != ESP_OK) {
        return result(error);
    }
    const bool fits = !data || *size >= required;
    *size = required;
    if (!fits) {
        return NB_NVS_BUFFER_TOO_SMALL;
    }
    return data ? result(store->storage.readItem(index, nvs::ItemType::BLOB, key, data, required))
                : NB_NVS_OK;
}

nb_nvs_result nb_nvs_set(nb_nvs *store, const char *space, const char *key, const void *data, size_t size)
{
    if (!store || !valid_name(space) || !valid_name(key) || !data || !size) {
        return NB_NVS_INVALID;
    }
    uint8_t index;
    const auto error = store->storage.createOrOpenNamespace(space, true, index);
    return error == ESP_OK
        ? result(store->storage.writeItem(index, nvs::ItemType::BLOB, key, data, size))
        : result(error);
}

nb_nvs_result nb_nvs_erase(nb_nvs *store, const char *space, const char *key)
{
    if (!store || !valid_name(space) || !valid_name(key)) {
        return NB_NVS_INVALID;
    }
    uint8_t index;
    const auto error = store->storage.createOrOpenNamespace(space, false, index);
    return error == ESP_OK ? result(store->storage.eraseItem(index, key)) : result(error);
}
