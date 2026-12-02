#include "pico/stdlib.h"
#include "pico/bootrom.h"

#include <cstddef>
#include <cstdio>
#include <cstring>
#include <malloc.h>

#if NVS_LAB_ENABLED
#include "nabootloader/nvs.h"
#include <array>
#endif

#ifdef NVS_LAB_FLASH_OFFSET
#include "hardware/flash.h"
#include "pico/flash.h"
#endif

namespace {

std::size_t peak;

std::size_t heap_used()
{
    return static_cast<size_t>(mallinfo().uordblks);
}

void sample_heap()
{
    const auto used = heap_used();
    if (used > peak) {
        peak = used;
    }
}

}

#if NVS_LAB_ENABLED
namespace {

constexpr uint32_t sector = 4096;
constexpr uint32_t page = 256;
constexpr uint32_t capacity = 3 * sector;
using Value = std::array<uint8_t, 300>;

#ifdef NVS_LAB_FLASH_OFFSET
constexpr nb_span region{NVS_LAB_FLASH_OFFSET, capacity};
constexpr uint32_t intent_offset = NVS_LAB_INTENT_OFFSET;
static_assert(region.offset >= sector && region.offset % sector == 0);
static_assert(intent_offset > region.offset + region.size && intent_offset % sector == 0);
static_assert(intent_offset + sector <= 0x200000u,
              "The HDMI demo's LittleFS and settings are beyond 2 MiB");
constexpr nb_span protected_areas[] = {
    {0, region.offset},
    {region.offset + region.size, intent_offset - region.offset - region.size},
    {intent_offset + sector, PICO_FLASH_SIZE_BYTES - intent_offset - sector}
};
constexpr nb_geometry geometry{PICO_FLASH_SIZE_BYTES, sector, page};
unsigned cut_after_programs;
bool cut_via_reset;

struct Mutation {
    nb_span span;
    const uint8_t *source;
};

void apply(void *arg)
{
    const auto &op = *static_cast<const Mutation *>(arg);
    if (op.source) {
        flash_range_program(op.span.offset, op.source, op.span.size);
    } else {
        flash_range_erase(op.span.offset, op.span.size);
    }
}

nb_status flash_read(void *, nb_span span, void *data)
{
    std::memcpy(data, reinterpret_cast<const void *>(XIP_BASE + span.offset), span.size);
    return NB_OK;
}

nb_status flash_program(void *, nb_span span, const void *data)
{
    Mutation op{span, static_cast<const uint8_t *>(data)};
    if (flash_safe_execute(apply, &op, 1000) != PICO_OK) {
        return NB_IO;
    }
    if (data && cut_after_programs && --cut_after_programs == 0) {
        if (cut_via_reset) {
            reset_usb_boot(0, 0);
        }
        std::puts("NVS-LAB cut power now");
        while (true) {
            sleep_ms(100);
        }
    }
    return NB_OK;
}

nb_status flash_erase(void *context, nb_span span)
{
    return flash_program(context, span, nullptr);
}
#else
constexpr nb_span region{0, capacity};
constexpr uint32_t intent_offset = capacity;
constexpr nb_geometry geometry{capacity + sector, sector, page};
std::array<uint8_t, geometry.size> simulated;

nb_status flash_read(void *, nb_span span, void *data)
{
    std::memcpy(data, simulated.data() + span.offset, span.size);
    return NB_OK;
}

nb_status flash_program(void *, nb_span span, const void *data)
{
    const auto *source = static_cast<const uint8_t *>(data);
    for (size_t i = 0; i < span.size; ++i) {
        simulated[span.offset + i] &= source[i];
    }
    return NB_OK;
}

nb_status flash_erase(void *, nb_span span)
{
    std::memset(simulated.data() + span.offset, 0xff, span.size);
    return NB_OK;
}
#endif

nb_status flash_init(nb_flash &flash)
{
    const nb_flash_ops ops{flash_read, flash_erase, flash_program};
#ifdef NVS_LAB_FLASH_OFFSET
    return nb_flash_init(&flash, geometry, ops, nullptr, protected_areas, 3);
#else
    return nb_flash_init(&flash, geometry, ops, nullptr, nullptr, 0);
#endif
}

bool read_values(nb_nvs *store, Value &wifi, Value &video)
{
    size_t size = wifi.size();
    const auto wifi_result = nb_nvs_get(store, "wifi", "shared", wifi.data(), &size);
    if (wifi_result != NB_NVS_OK ||
        size != wifi.size()) {
        std::printf("wifi read status=%d length=%u\n", wifi_result, static_cast<unsigned>(size));
        return false;
    }
    size = video.size();
    const auto video_result = nb_nvs_get(store, "video", "shared", video.data(), &size);
    if (video_result != NB_NVS_OK || size != video.size()) {
        std::printf("video read status=%d length=%u\n", video_result, static_cast<unsigned>(size));
        return false;
    }
    return true;
}

bool run_lab(char command)
{
    nb_flash flash;
    nb_nvs *store = nullptr;
    if (flash_init(flash) != NB_OK) {
        return false;
    }
#ifdef NVS_LAB_FLASH_OFFSET
    if (command == 'e') {
        return nb_flash_erase(&flash, region) == NB_OK &&
               nb_flash_erase(&flash, {intent_offset, sector}) == NB_OK;
    }
#endif
    if (nb_nvs_mount(&flash, region, intent_offset, &store) != NB_NVS_OK) {
        return false;
    }
    sample_heap();
    Value wifi{}, video{};
    bool ok = true;
#ifdef NVS_LAB_FLASH_OFFSET
    if ((command == 'p' || command == 'q') && read_values(store, wifi, video) && wifi[0] == 95) {
        wifi.fill(0xe4);
        cut_after_programs = 2;
        cut_via_reset = command == 'q';
        nb_nvs_set(store, "wifi", "shared", wifi.data(), wifi.size());
        cut_after_programs = 0;
        nb_nvs_unmount(store);
        return false;
    }
#endif
    if (command == 'w') {
        wifi.fill(0x57);
        video.fill(0xa3);
        ok = nb_nvs_set(store, "video", "shared", video.data(), video.size()) == NB_NVS_OK;
        for (unsigned i = 0; ok && i < 96; ++i) {
            wifi[0] = static_cast<uint8_t>(i);
            ok = nb_nvs_set(store, "wifi", "shared", wifi.data(), wifi.size()) == NB_NVS_OK;
            sample_heap();
        }
        nb_nvs_unmount(store);
        store = nullptr;
        ok = ok && nb_nvs_mount(&flash, region, intent_offset, &store) == NB_NVS_OK;
        sample_heap();
    }
    ok = ok && read_values(store, wifi, video) && wifi[0] == 95 && wifi[1] == 0x57 &&
         video.front() == 0xa3 && video.back() == 0xa3;
    nb_nvs_unmount(store);
    return ok;
}

}
#endif

int main()
{
    stdio_init_all();
#if NVS_LAB_ENABLED && !defined(NVS_LAB_FLASH_OFFSET)
    simulated.fill(0xff);
#endif
    while (true) {
        const int command = getchar_timeout_us(100000);
        if (command == 'b') {
            reset_usb_boot(0, 0);
        }
        if (command != 'w' && command != 'r' && command != '?' &&
            command != 'p' && command != 'q' && command != 'e') {
            continue;
        }
        const auto before = heap_used();
        peak = before;
        bool ok = true;
#if NVS_LAB_ENABLED
        if (command != '?') {
            ok = run_lab(static_cast<char>(command));
        }
#endif
        std::printf("NVS-LAB mode=%s status=%s heap_sample_extra=%zu heap_after=%zu\n",
#ifdef NVS_LAB_FLASH_OFFSET
                    "flash",
#elif NVS_LAB_ENABLED
                    "nor-ram",
#else
                    "baseline",
#endif
                    ok ? "ok" : "error", peak - before, heap_used());
    }
}
