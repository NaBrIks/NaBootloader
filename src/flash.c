#include "nabootloader/flash.h"

static int in_range(nb_span span, uint32_t capacity)
{
    return span.size != 0 && span.offset < capacity &&
           span.size <= capacity - span.offset;
}

static int aligned(nb_span span, uint32_t unit)
{
    return span.offset % unit == 0 && span.size % unit == 0;
}

/* All callers validate both spans against the same device first. */
static int overlaps(nb_span first, nb_span second)
{
    return first.offset < second.offset + second.size &&
           second.offset < first.offset + first.size;
}

static nb_status writable(const nb_flash *flash, nb_span span, uint32_t unit)
{
    if (!in_range(span, flash->geometry.size)) {
        return NB_RANGE;
    }
    if (!aligned(span, unit)) {
        return NB_ALIGNMENT;
    }
    for (size_t i = 0; i < flash->protected_count; ++i) {
        if (overlaps(span, flash->protected_ranges[i])) {
            return NB_PROTECTED;
        }
    }
    return NB_OK;
}

nb_status nb_flash_init(nb_flash *flash, nb_geometry geometry, nb_flash_ops ops,
                        void *context, const nb_span *protected_ranges,
                        size_t protected_count)
{
    if (!flash || !ops.read || !ops.erase || !ops.program ||
        (!protected_ranges && protected_count) ||
        !geometry.size || !geometry.erase_size || !geometry.program_size ||
        geometry.size % geometry.erase_size || geometry.erase_size % geometry.program_size) {
        return NB_INVALID;
    }
    for (size_t i = 0; i < protected_count; ++i) {
        if (!in_range(protected_ranges[i], geometry.size)) {
            return NB_RANGE;
        }
        if (!aligned(protected_ranges[i], geometry.erase_size)) {
            return NB_ALIGNMENT;
        }
    }
    *flash = (nb_flash){geometry, ops, context, protected_ranges, protected_count};
    return NB_OK;
}

nb_status nb_flash_read(const nb_flash *flash, nb_span span, void *data)
{
    if (!flash || !data) {
        return NB_INVALID;
    }
    if (!in_range(span, flash->geometry.size)) {
        return NB_RANGE;
    }
    return flash->ops.read(flash->context, span, data);
}

nb_status nb_flash_erase(const nb_flash *flash, nb_span span)
{
    if (!flash) {
        return NB_INVALID;
    }
    nb_status status = writable(flash, span, flash->geometry.erase_size);
    return status == NB_OK ? flash->ops.erase(flash->context, span) : status;
}

nb_status nb_flash_program(const nb_flash *flash, nb_span span, const void *data)
{
    if (!flash || !data) {
        return NB_INVALID;
    }
    nb_status status = writable(flash, span, flash->geometry.program_size);
    return status == NB_OK ? flash->ops.program(flash->context, span, data) : status;
}

static const nb_partition *find_partition(nb_layout layout, uint32_t id)
{
    for (size_t i = 0; i < layout.count; ++i) {
        if (layout.entries[i].id == id) {
            return &layout.entries[i];
        }
    }
    return NULL;
}

nb_status nb_layout_validate(const nb_flash *flash, nb_layout layout)
{
    if (!flash || (!layout.entries && layout.count)) {
        return NB_INVALID;
    }
    uint32_t end = 0;
    for (size_t i = 0; i < layout.count; ++i) {
        const nb_partition *entry = &layout.entries[i];
        nb_status status = writable(flash, entry->span, flash->geometry.erase_size);
        if (status != NB_OK) {
            return status;
        }
        if (entry->flags & ~(uint32_t)NB_PARTITION_RETAIN) {
            return NB_INVALID;
        }
        nb_layout previous = {layout.entries, i};
        if (entry->span.offset < end || find_partition(previous, entry->id)) {
            return NB_CONFLICT;
        }
        end = entry->span.offset + entry->span.size;
    }
    return NB_OK;
}

nb_status nb_layout_validate_change(const nb_flash *flash, nb_layout active,
                                    nb_layout proposed)
{
    nb_status status = nb_layout_validate(flash, active);
    if (status != NB_OK) {
        return status;
    }
    status = nb_layout_validate(flash, proposed);
    if (status != NB_OK) {
        return status;
    }
    for (size_t i = 0; i < active.count; ++i) {
        const nb_partition *old = &active.entries[i];
        if (!(old->flags & NB_PARTITION_RETAIN)) {
            continue;
        }
        const nb_partition *next = find_partition(proposed, old->id);
        if (!next || !(next->flags & NB_PARTITION_RETAIN) ||
            next->span.offset != old->span.offset || next->span.size != old->span.size) {
            return NB_PROTECTED;
        }
    }
    return NB_OK;
}

nb_status nb_layout_apply(const nb_flash *flash, nb_layout active, nb_layout proposed,
                          nb_layout_publish_fn publish, void *context)
{
    if (!publish) {
        return NB_INVALID;
    }
    const nb_status status = nb_layout_validate_change(flash, active, proposed);
    return status == NB_OK ? publish(context, active, proposed) : status;
}

nb_status nb_layout_resolve(nb_layout layout, uint32_t id, nb_span relative,
                            nb_span *absolute)
{
    if (!absolute || (!layout.entries && layout.count)) {
        return NB_INVALID;
    }
    const nb_partition *entry = find_partition(layout, id);
    if (!entry || !in_range(relative, entry->span.size) ||
        entry->span.size > UINT32_MAX - entry->span.offset) {
        return NB_RANGE;
    }
    *absolute = (nb_span){entry->span.offset + relative.offset, relative.size};
    return NB_OK;
}
