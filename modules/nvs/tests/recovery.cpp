#include "nabootloader/nvs.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>

#define CHECK(condition) do { \
    if (!(condition)) { \
        std::fprintf(stderr, "check failed at line %d: %s\n", __LINE__, #condition); \
        std::exit(EXIT_FAILURE); \
    } \
} while (0)

namespace {

constexpr uint32_t sector = 4096;
constexpr uint32_t page = 256;
constexpr nb_span test_region{sector, 3 * sector};
constexpr uint32_t intent_offset = 5 * sector;
constexpr nb_span protected_regions[] = {{0, sector}, {4 * sector, sector}, {6 * sector, sector}};

using Value = std::array<uint8_t, 300>;

enum class Cut { none, before, prefix, suffix, after };

struct SimulatedFlash {
    std::array<uint8_t, 7 * sector> bytes;
    size_t mutations = 0;
    size_t erases = 0;
    size_t fault_at = 0;
    Cut cut = Cut::none;
    bool powered_off = false;
    nb_span interrupted{};
    bool interrupted_erase = false;

    SimulatedFlash() { bytes.fill(0xff); }

    nb_span mutation(nb_span span)
    {
        ++mutations;
        if (mutations != fault_at) {
            return span;
        }
        interrupted = span;
        switch (cut) {
        case Cut::before: span.size = 0; break;
        case Cut::prefix: span.size /= 2; break;
        case Cut::suffix: span.offset += span.size / 2; span.size -= span.size / 2; break;
        default: break;
        }
        return span;
    }

    nb_status finish()
    {
        if (mutations == fault_at) {
            powered_off = true;
            return NB_IO;
        }
        return NB_OK;
    }

    static nb_status read(void *context, nb_span span, void *out)
    {
        auto &self = *static_cast<SimulatedFlash *>(context);
        if (self.powered_off) {
            return NB_IO;
        }
        std::memcpy(out, self.bytes.data() + span.offset, span.size);
        return NB_OK;
    }

    static nb_status program(void *context, nb_span span, const void *data)
    {
        auto &self = *static_cast<SimulatedFlash *>(context);
        if (self.powered_off) {
            return NB_IO;
        }
        const auto *input = static_cast<const uint8_t *>(data);
        const auto part = self.mutation(span);
        for (size_t i = 0; i < part.size; ++i) {
            self.bytes[part.offset + i] &= input[part.offset - span.offset + i];
        }
        return self.finish();
    }

    static nb_status erase(void *context, nb_span span)
    {
        auto &self = *static_cast<SimulatedFlash *>(context);
        if (self.powered_off) {
            return NB_IO;
        }
        ++self.erases;
        const auto part = self.mutation(span);
        if (self.mutations == self.fault_at) {
            self.interrupted_erase = true;
        }
        std::memset(self.bytes.data() + part.offset, 0xff, part.size);
        return self.finish();
    }
};

using Mount = std::unique_ptr<nb_nvs, decltype(&nb_nvs_unmount)>;

Mount mount(SimulatedFlash &flash, nb_flash &device)
{
    CHECK(nb_flash_init(&device, {static_cast<uint32_t>(flash.bytes.size()), sector, page},
                        {SimulatedFlash::read, SimulatedFlash::erase, SimulatedFlash::program},
                        &flash, protected_regions, 3) == NB_OK);
    nb_nvs *store = nullptr;
    const auto mounted = nb_nvs_mount(&device, test_region, intent_offset, &store);
    if (mounted != NB_NVS_OK) {
        std::fprintf(stderr, "mount status: %d\n", static_cast<int>(mounted));
    }
    CHECK(mounted == NB_NVS_OK);
    return Mount(store, nb_nvs_unmount);
}

void set(nb_nvs *store, const char *space, const Value &value)
{
    CHECK(nb_nvs_set(store, space, "shared", value.data(), value.size()) == NB_NVS_OK);
}

Value get(nb_nvs *store, const char *space)
{
    Value value;
    size_t size = value.size();
    const auto status = nb_nvs_get(store, space, "shared", value.data(), &size);
    if (status != NB_NVS_OK) {
        std::fprintf(stderr, "get %s/shared: %d\n", space, static_cast<int>(status));
    }
    CHECK(status == NB_NVS_OK);
    CHECK(size == value.size());
    return value;
}

void test_image(const char *path)
{
    SimulatedFlash flash;
    auto *file = std::fopen(path, "rb");
    CHECK(file);
    CHECK(std::fread(flash.bytes.data() + test_region.offset, 1, 3 * sector, file) ==
          3 * sector);
    CHECK(std::fgetc(file) == EOF);
    std::fclose(file);
    nb_flash device;
    auto store = mount(flash, device);
    size_t size = 0;
    CHECK(nb_nvs_get(store.get(), "wifi", "shared", nullptr, &size) == NB_NVS_OK);
    CHECK(size == 4);
    std::array<uint8_t, 4> bytes;
    size = 1;
    CHECK(nb_nvs_get(store.get(), "wifi", "shared", bytes.data(), &size) == NB_NVS_BUFFER_TOO_SMALL);
    CHECK(size == 4);
    CHECK(nb_nvs_get(store.get(), "wifi", "shared", bytes.data(), &size) == NB_NVS_OK);
    CHECK((bytes == std::array<uint8_t, 4>{0x11, 0x22, 0x33, 0x44}));
    CHECK(nb_nvs_get(store.get(), "video", "shared", bytes.data(), &size) == NB_NVS_OK);
    CHECK((bytes == std::array<uint8_t, 4>{0xaa, 0xbb, 0xcc, 0xdd}));
    CHECK(nb_nvs_erase(store.get(), "video", "shared") == NB_NVS_OK);
    store = mount(flash, device);
    CHECK(nb_nvs_get(store.get(), "video", "shared", nullptr, &size) == NB_NVS_NOT_FOUND);
    CHECK(nb_nvs_get(store.get(), "wifi", "shared", nullptr, &size) == NB_NVS_OK);
    std::puts("ESP-IDF image: namespaces, read, erase, remount OK");
}

size_t simulate_cuts(const SimulatedFlash &initial, const Value &previous, const Value &next,
                     const Value &other, size_t writes)
{
    size_t scenarios = 0;
    for (const Cut cut : {Cut::before, Cut::prefix, Cut::suffix, Cut::after}) {
        for (size_t i = 1; i <= writes; ++i) {
            SimulatedFlash flash = initial;
            nb_flash device;
            auto store = mount(flash, device);
            flash.fault_at = flash.mutations + i;
            flash.cut = cut;
            nb_nvs_set(store.get(), "wifi", "shared", next.data(), next.size());
            CHECK(flash.powered_off);
            store.reset();
            flash.fault_at = 0;
            flash.powered_off = false;
            std::printf("cut kind=%d op=%zu/%zu %s offset=%x bytes=%u\n", static_cast<int>(cut),
                        i, writes, flash.interrupted_erase ? "erase" : "program",
                        flash.interrupted.offset, flash.interrupted.size);
            store = mount(flash, device);
            const auto saved = get(store.get(), "wifi");
            CHECK(saved == previous || saved == next);
            CHECK(get(store.get(), "video") == other);
            set(store.get(), "wifi", next);
            CHECK(get(store.get(), "wifi") == next);
            CHECK(get(store.get(), "video") == other);
            CHECK(flash.bytes.front() == 0x42 && flash.bytes.back() == 0x24);
            ++scenarios;
        }
    }
    return scenarios;
}

void test_updates()
{
    SimulatedFlash flash;
    flash.bytes.front() = 0x42;
    flash.bytes.back() = 0x24;
    nb_flash device;
    auto store = mount(flash, device);
    Value previous, next, other;
    previous.fill(0x57);
    next.fill(0x57);
    other.fill(0xa3);
    set(store.get(), "video", other);
    set(store.get(), "wifi", previous);
    size_t cuts = 0;
    bool tested_plain = false;
    bool tested_erase = false;
    for (size_t revision = 0; revision < 96; ++revision) {
        const SimulatedFlash snapshot = flash;
        const size_t first = flash.mutations;
        const size_t erases = flash.erases;
        next[0] = static_cast<uint8_t>(revision);
        set(store.get(), "wifi", next);
        if (erases != flash.erases && !tested_erase) {
            cuts += simulate_cuts(snapshot, previous, next, other, flash.mutations - first);
            tested_erase = true;
        } else if (!tested_plain) {
            cuts += simulate_cuts(snapshot, previous, next, other, flash.mutations - first);
            tested_plain = true;
        }
        previous = next;
    }
    store = mount(flash, device);
    CHECK(tested_plain && tested_erase);
    CHECK(get(store.get(), "wifi") == previous);
    CHECK(get(store.get(), "video") == other);
    // Also interrupt the same update the Pico lab runs after its 96 writes.
    const SimulatedFlash snapshot = flash;
    const size_t first = flash.mutations;
    next.fill(0xe4);
    set(store.get(), "wifi", next);
    cuts += simulate_cuts(snapshot, previous, next, other, flash.mutations - first);
    std::printf("96 overwrites, %zu erases, %zu simulated power cuts OK\n", flash.erases, cuts);
}

}

int main(int argc, char **argv)
{
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    CHECK(argc == 2);
    test_image(argv[1]);
    test_updates();
}
