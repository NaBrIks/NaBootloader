#include "nabootloader/boot.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "line %d: %s\n", __LINE__, #condition); \
        exit(EXIT_FAILURE); \
    } \
} while (0)

enum { CAPACITY = 32768, SECTOR = 4096, PAGE = 256 };

typedef struct {
    uint8_t data[CAPACITY];
    unsigned write_calls;
    unsigned launches;
    bool requested;
    bool fail_program;
} fixture;

static nb_status read_flash(void *context, nb_span span, void *dst)
{
    const fixture *memory = context;
    memcpy(dst, memory->data + span.offset, span.size);
    return NB_OK;
}

static nb_status erase_flash(void *context, nb_span span)
{
    fixture *memory = context;
    ++memory->write_calls;
    memset(memory->data + span.offset, 0xff, span.size);
    return NB_OK;
}

static nb_status program_flash(void *context, nb_span span, const void *src)
{
    fixture *memory = context;
    ++memory->write_calls;
    if (memory->fail_program) {
        return NB_IO;
    }
    const uint8_t *bytes = src;
    for (uint32_t i = 0; i < span.size; ++i) {
        memory->data[span.offset + i] &= bytes[i];
    }
    return NB_OK;
}

static bool take_request(void *context)
{
    fixture *memory = context;
    const bool requested = memory->requested;
    memory->requested = false;
    return requested;
}

static nb_status launch(void *context, nb_span span)
{
    fixture *memory = context;
    ++memory->launches;
    CHECK(span.size == SECTOR);
    return NB_IO;
}

static nb_status publish_layout(void *context, nb_layout current, nb_layout next)
{
    nb_layout *published = context;
    CHECK(published->entries == current.entries);
    *published = next;
    return NB_OK;
}

static void test_storage(fixture *memory, const nb_flash *flash)
{
    uint8_t page[PAGE] = {0x55};
    uint8_t received[PAGE];
    CHECK(nb_flash_erase(flash, (nb_span){SECTOR, SECTOR}) == NB_OK);
    CHECK(nb_flash_program(flash, (nb_span){SECTOR, PAGE}, page) == NB_OK);
    CHECK(nb_flash_read(flash, (nb_span){SECTOR, PAGE}, received) == NB_OK);
    CHECK(memcmp(page, received, PAGE) == 0);
    CHECK(nb_flash_read(flash, (nb_span){0, 1}, received) == NB_OK);
    CHECK(nb_flash_read(flash, (nb_span){CAPACITY - 1, 1}, received) == NB_OK);
    CHECK(nb_flash_erase(flash, (nb_span){0, 2 * SECTOR}) == NB_PROTECTED);
    CHECK(nb_flash_erase(flash, (nb_span){6 * SECTOR, 2 * SECTOR}) == NB_PROTECTED);
    CHECK(nb_flash_program(flash, (nb_span){CAPACITY - PAGE, PAGE}, page) == NB_PROTECTED);
    CHECK(nb_flash_program(flash, (nb_span){SECTOR, PAGE - 1}, page) == NB_ALIGNMENT);
    CHECK(nb_flash_read(flash, (nb_span){UINT32_MAX, 2}, received) == NB_RANGE);
    CHECK(nb_flash_read(flash, (nb_span){1, UINT32_MAX}, received) == NB_RANGE);
    CHECK(memory->write_calls == 2);
    memory->fail_program = true;
    CHECK(nb_flash_program(flash, (nb_span){SECTOR, PAGE}, page) == NB_IO);
}

static void test_layout(const nb_flash *flash)
{
    const nb_partition old[] = {
        {1, {SECTOR, SECTOR}, 0},
        {2, {4 * SECTOR, 2 * SECTOR}, NB_PARTITION_RETAIN}
    };
    nb_partition next[] = {
        {1, {2 * SECTOR, 2 * SECTOR}, 0},
        {2, {4 * SECTOR, 2 * SECTOR}, NB_PARTITION_RETAIN}
    };
    const nb_layout active = {old, 2};
    const nb_layout proposed = {next, 2};
    CHECK(nb_layout_validate_change(flash, active, proposed) == NB_OK);
    nb_layout published = active;
    CHECK(nb_layout_apply(flash, active, (nb_layout){next, 1},
                          publish_layout, &published) == NB_PROTECTED);
    CHECK(published.entries == old);
    CHECK(nb_layout_apply(flash, active, proposed, publish_layout, &published) == NB_OK);
    CHECK(published.entries == next);
    nb_span absolute;
    CHECK(nb_layout_resolve(proposed, 1, (nb_span){SECTOR, PAGE}, &absolute) == NB_OK);
    CHECK(absolute.offset == 3 * SECTOR && absolute.size == PAGE);
    CHECK(nb_layout_resolve(proposed, 1, (nb_span){2 * SECTOR, 1}, &absolute) == NB_RANGE);
    CHECK(nb_layout_validate_change(flash, active, (nb_layout){next, 1}) == NB_PROTECTED);
    next[1].flags = 0;
    CHECK(nb_layout_validate_change(flash, active, proposed) == NB_PROTECTED);
    next[1].flags = NB_PARTITION_RETAIN;
    next[1].span.offset += SECTOR;
    CHECK(nb_layout_validate_change(flash, active, proposed) == NB_PROTECTED);
    next[1].span.offset -= 2 * SECTOR;
    CHECK(nb_layout_validate(flash, proposed) == NB_CONFLICT);
    next[1].span.offset = 4 * SECTOR;
    next[1].id = 1;
    CHECK(nb_layout_validate(flash, proposed) == NB_CONFLICT);
    next[0].span.offset = 0;
    CHECK(nb_layout_validate(flash, proposed) == NB_PROTECTED);
}

static void test_boot(fixture *memory, const nb_flash *flash)
{
    const nb_boot_ops boot = {memory, take_request, launch};
    const nb_span app = {SECTOR, SECTOR};
    memory->requested = true;
    CHECK(nb_boot_try_application(flash, &boot, app) == NB_OK);
    CHECK(memory->launches == 0);
    CHECK(nb_boot_try_application(flash, &boot, app) == NB_IO);
    CHECK(memory->launches == 1);
    CHECK(nb_boot_try_application(flash, &boot, (nb_span){0, SECTOR}) == NB_PROTECTED);
    CHECK(memory->launches == 1);
}

int main(void)
{
    static fixture memory;
    const nb_flash_ops ops = {read_flash, erase_flash, program_flash};
    const nb_span anchors[] = {{0, SECTOR}, {CAPACITY - SECTOR, SECTOR}};
    nb_flash flash;
    CHECK(nb_flash_init(&flash, (nb_geometry){CAPACITY, 0, PAGE}, ops, &memory,
                         anchors, 2) == NB_INVALID);
    CHECK(nb_flash_init(&flash, (nb_geometry){CAPACITY, SECTOR, PAGE}, ops, &memory,
                         anchors, 2) == NB_OK);
    test_storage(&memory, &flash);
    test_layout(&flash);
    test_boot(&memory, &flash);
    return EXIT_SUCCESS;
}
