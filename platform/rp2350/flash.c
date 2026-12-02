#include "nabootloader/rp2350.h"
#include <string.h>

#include "hardware/flash.h"
#include "hardware/regs/addressmap.h"
#include "pico/bootrom.h"
#include "pico/flash.h"

extern const uint8_t __flash_binary_start[];
extern const uint8_t __flash_binary_end[];

static nb_status operation(unsigned kind, nb_span span, void *data)
{
    if (kind != CFLASH_OP_VALUE_ERASE) {
        const uintptr_t address = (uintptr_t)data;
        if (address < SRAM_BASE || address >= SRAM_END || span.size > SRAM_END - address) {
            return NB_RANGE;
        }
    }
    if (!bootrom_try_acquire_lock(BOOTROM_LOCK_FLASH_OP)) {
        return NB_IO;
    }
    const cflash_flags_t flags = {
        (kind << CFLASH_OP_LSB) |
        (CFLASH_SECLEVEL_VALUE_SECURE << CFLASH_SECLEVEL_LSB) |
        (CFLASH_ASPACE_VALUE_STORAGE << CFLASH_ASPACE_LSB)
    };
    int result = PICO_ERROR_GENERIC;
    rom_helper_flash_op_params_t args = {
        flags, XIP_BASE + span.offset, span.size, data, &result
    };
    const int safety = flash_safe_execute(rom_helper_flash_op, &args, 1000);
    bootrom_release_lock(BOOTROM_LOCK_FLASH_OP);
    return safety == PICO_OK && result == PICO_OK ? NB_OK : NB_IO;
}

static nb_status read_flash(void *context, nb_span span, void *data)
{
    (void)context;
    return operation(CFLASH_OP_VALUE_READ, span, data);
}

static nb_status erase_flash(void *context, nb_span span)
{
    (void)context;
    return operation(CFLASH_OP_VALUE_ERASE, span, NULL);
}

static nb_status program_flash(void *context, nb_span span, const void *data)
{
    (void)context;
    return operation(CFLASH_OP_VALUE_PROGRAM, span, (void *)data);
}

nb_status nb_rp2350_flash_init(nb_flash *flash, const nb_span *protected_ranges,
                               size_t protected_count)
{
    const nb_geometry geometry = {PICO_FLASH_SIZE_BYTES, FLASH_SECTOR_SIZE, FLASH_PAGE_SIZE};
    const nb_flash_ops ops = {read_flash, erase_flash, program_flash};
    nb_flash configured;
    if (!flash) {
        return NB_INVALID;
    }
    const nb_status status = nb_flash_init(&configured, geometry, ops, NULL,
                                          protected_ranges, protected_count);
    if (status != NB_OK) {
        return status;
    }
    const uintptr_t start = (uintptr_t)__flash_binary_start;
    const uintptr_t last = (uintptr_t)__flash_binary_end - 1u;
    const intptr_t physical_start = rom_flash_runtime_to_storage_addr(start);
    const intptr_t physical_last = rom_flash_runtime_to_storage_addr(last);
    if (physical_start < (intptr_t)XIP_BASE || physical_last < physical_start ||
        (uintptr_t)(physical_last - physical_start) != last - start ||
        (uintptr_t)(physical_last - XIP_BASE) >= geometry.size) {
        return NB_RANGE;
    }
    bool covers_bootstrap = false;
    bool covers_image = false;
    const uint32_t first_byte = (uint32_t)(physical_start - XIP_BASE);
    const uint32_t last_byte = (uint32_t)(physical_last - XIP_BASE);
    for (size_t i = 0; i < protected_count; ++i) {
        const nb_span range = protected_ranges[i];
        covers_bootstrap |= range.offset == 0;
        covers_image |= range.offset <= first_byte &&
                        last_byte < range.offset + range.size;
    }
    if (!covers_bootstrap || !covers_image) {
        return NB_PROTECTED;
    }
    *flash = configured;
    return NB_OK;
}

/* Access only the ROM table sector, using buffers validated by the layout service. */
nb_status nb_rp2350_replace_partition_sector(const uint8_t *next, uint8_t *previous, uint8_t *verify)
{
    const nb_span sector = {0, FLASH_SECTOR_SIZE};
    if (read_flash(NULL, sector, previous) != NB_OK) return NB_IO;
    if (erase_flash(NULL, sector) == NB_OK && program_flash(NULL, sector, next) == NB_OK &&
        read_flash(NULL, sector, verify) == NB_OK && memcmp(next, verify, sector.size) == 0) return NB_OK;
    (void)erase_flash(NULL, sector);
    (void)program_flash(NULL, sector, previous);
    return NB_IO;
}
