#include "nabootloader/rp2350.h"

#include "boot/picobin.h"
#include "pico/bootrom.h"
#include "pico/sha256.h"
#include <stdbool.h>
#include <string.h>

enum { sector_bytes = 4096, first_item = 1, first_partition = 3 };
static const uint32_t location_and_name = PT_INFO_PARTITION_LOCATION_AND_FLAGS | PT_INFO_PARTITION_NAME;
static const uint32_t secure_write = PICOBIN_PARTITION_PERMISSION_S_W_BITS;
static const uint32_t ignored = PICOBIN_PARTITION_FLAGS_IGNORED_DURING_ARM_BOOT_BITS |
                                PICOBIN_PARTITION_FLAGS_IGNORED_DURING_RISCV_BOOT_BITS;

int nb_rp2350_partition_count(void)
{
    uint32_t info[4] = {0};
    const int result = rom_get_partition_table_info(info, 4, PT_INFO_PT_INFO);
    const unsigned count = info[1] & 0xffu;
    return result == 4 && (info[1] & 0x100u) && count > 0 && count <= NB_RP2350_MAX_PARTITIONS
        ? (int)count : -1;
}

static nb_span physical_span(uint32_t word)
{
    const uint32_t start = word & PICOBIN_PARTITION_LOCATION_FIRST_SECTOR_BITS;
    const uint32_t end = (word & PICOBIN_PARTITION_LOCATION_LAST_SECTOR_BITS) >> PICOBIN_PARTITION_LOCATION_LAST_SECTOR_LSB;
    return end >= start ? (nb_span){start * sector_bytes, (end - start + 1) * sector_bytes} : (nb_span){0, 0};
}

nb_status nb_rp2350_partition_read(unsigned index, nb_rp2350_partition *result)
{
    uint32_t info[36];
    if (!result || index >= NB_RP2350_MAX_PARTITIONS) return NB_INVALID;
    const uint32_t flags = location_and_name | PT_INFO_SINGLE_PARTITION | (index << 24);
    const int words = rom_get_partition_table_info(info, 36, flags);
    if (words < 3) return NB_RANGE;
    result->span = physical_span(info[1]);
    result->flags = info[2];
    memset(result->name, 0, sizeof(result->name));
    if (words > 3) {
        const uint8_t *name = (const uint8_t *)&info[3];
        const unsigned length = name[0];
        if (length >= sizeof(result->name) || length >= (unsigned)(words - 3) * 4) return NB_INVALID;
        memcpy(result->name, name + 1, length);
    }
    return result->span.size ? NB_OK : NB_INVALID;
}

/* The platform's sector-0 flash operation is private to this validator. */
nb_status nb_rp2350_replace_partition_sector(const uint8_t *next, uint8_t *previous, uint8_t *verify);

static uint32_t word(const uint8_t *bytes, unsigned index)
{
    uint32_t value;
    memcpy(&value, bytes + 4 * index, sizeof(value));
    return value;
}

static bool valid_hash(const uint8_t *bytes, unsigned cursor, unsigned total)
{
    if (cursor + 12 != total || word(bytes, cursor) != 0x0000094b ||
        word(bytes, cursor + 9) != ((cursor + 8) << 8 | PICOBIN_BLOCK_ITEM_2BS_LAST) ||
        word(bytes, cursor + 10) != 0 || word(bytes, cursor + 11) != PICOBIN_BLOCK_MARKER_END)
        return false;
    pico_sha256_state_t hash;
    if (pico_sha256_try_start(&hash, SHA256_BIG_ENDIAN, false) != PICO_OK) return false;
    pico_sha256_update_blocking(&hash, bytes, cursor * 4);
    sha256_result_t digest;
    pico_sha256_finish(&hash, &digest);
    return memcmp(digest.bytes, bytes + (cursor + 1) * 4, sizeof(digest.bytes)) == 0;
}

static bool validate(const uint8_t *table, size_t size)
{
    if (size != sector_bytes || word(table, 0) != PICOBIN_BLOCK_MARKER_START) return false;
    const uint32_t header = word(table, first_item);
    const unsigned count = (header >> 24) & 0x7f;
    const unsigned end = first_item + ((header >> 8) & 0xffff);
    if ((header & 0xff) != PICOBIN_BLOCK_ITEM_PARTITION_TABLE || count < 4 ||
        count > NB_RP2350_MAX_PARTITIONS || end > PICOBIN_MAX_PARTITION_TABLE_BLOCK_SIZE / 4 ||
        word(table, 2) != 0xcc008000u) return false;

    unsigned cursor = first_partition;
    uint32_t last_end = sector_bytes;
    for (unsigned i = 0; i < count; ++i) {
        if (cursor + 2 > end) return false;
        const uint32_t location = word(table, cursor++);
        const uint32_t flags = word(table, cursor++);
        const nb_span span = physical_span(location);
        if (!span.size || span.offset < last_end || span.offset >= PICO_FLASH_SIZE_BYTES ||
            span.size > PICO_FLASH_SIZE_BYTES - span.offset ||
            ((location ^ flags) & PICOBIN_PARTITION_PERMISSIONS_BITS) ||
            (flags & PICOBIN_PARTITION_FLAGS_LINK_TYPE_BITS)) return false;
        last_end = span.offset + span.size;

        if (flags & PICOBIN_PARTITION_FLAGS_HAS_ID_BITS) cursor += 2;
        cursor += (flags & PICOBIN_PARTITION_FLAGS_ACCEPTS_NUM_EXTRA_FAMILIES_BITS) >>
                  PICOBIN_PARTITION_FLAGS_ACCEPTS_NUM_EXTRA_FAMILIES_LSB;
        if (cursor > end) return false;
        const uint8_t *name = table + cursor * 4;
        const unsigned name_length = flags & PICOBIN_PARTITION_FLAGS_HAS_NAME_BITS && cursor < end ? name[0] : 0;
        if (name_length == 0 || name_length >= NB_RP2350_PARTITION_NAME) return false;
        cursor += (name_length + 4) / 4;
        if (cursor > end) return false;
        for (unsigned j = 1; j <= name_length; ++j)
            if (name[j] < 32 || name[j] == '"' || name[j] == '\\') return false;

        if (i < 4) {
            nb_rp2350_partition old;
            if (nb_rp2350_partition_read(i, &old) != NB_OK ||
                old.span.offset != span.offset || old.flags != flags ||
                (i < 3 && old.span.size != span.size) ||
                strlen(old.name) != name_length || memcmp(old.name, name + 1, name_length)) return false;
        } else if ((flags & ignored) != ignored || !(flags & secure_write) ||
                   !(flags & PICOBIN_PARTITION_PERMISSION_S_R_BITS) ||
                   (flags & (PICOBIN_PARTITION_PERMISSION_NS_R_BITS | PICOBIN_PARTITION_PERMISSION_NS_W_BITS))) {
            return false;
        }
    }
    if (cursor != end || (word(table, cursor) & 0xffff) != 0x0248u) return false;
    cursor += 2;
    if (word(table, cursor) != 0x01000247u || word(table, cursor + 1) != cursor + 2)
        return false;
    cursor += 2;
    if (cursor + 12 > sector_bytes / 4 || !valid_hash(table, cursor, cursor + 12)) return false;
    for (size_t i = (cursor + 12) * 4; i < size; ++i)
        if (table[i] != 0xff) return false;
    return true;
}

nb_status nb_rp2350_partition_publish(const void *table, size_t size, void *scratch, size_t scratch_size)
{
    if (!table || !scratch || scratch_size < 2 * sector_bytes || !validate(table, size))
        return NB_INVALID;
    uint8_t *previous = scratch;
    return nb_rp2350_replace_partition_sector(table, previous, previous + sector_bytes);
}
