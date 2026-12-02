#include "nabootloader/rp2350.h"

#include <string.h>

#include "hardware/regs/addressmap.h"
#include "hardware/structs/watchdog.h"
#include "hardware/watchdog.h"
#include "pico/bootrom.h"
#include "pico/platform.h"

#define SERVICE_REQUEST UINT32_C(0x4E425350)

void nb_rp2350_request_service(void)
{
    watchdog_hw->scratch[0] = SERVICE_REQUEST;
    watchdog_hw->scratch[1] = ~SERVICE_REQUEST;
    watchdog_reboot(0, 0, 1);
    for (;;) {
        tight_loop_contents();
    }
}

static bool take_service_request(void *context)
{
    (void)context;
    const bool requested = watchdog_caused_reboot() &&
        watchdog_hw->scratch[0] == SERVICE_REQUEST &&
        watchdog_hw->scratch[1] == ~SERVICE_REQUEST;
    watchdog_hw->scratch[0] = 0;
    watchdog_hw->scratch[1] = 0;
    return requested;
}

static nb_status launch_image(void *context, nb_span image)
{
    const nb_rp2350_boot_context *boot = context;
    if (!boot || !boot->workarea || boot->workarea_size < 3264) {
        return NB_INVALID;
    }
    if ((uintptr_t)boot->workarea % sizeof(uint32_t)) {
        return NB_ALIGNMENT;
    }
    /* The ROM may read untouched fields in its work area during launch. */
    memset(boot->workarea, 0, boot->workarea_size);
    /* A successful ROM handoff never returns. */
    rom_chain_image((uint8_t *)boot->workarea, boot->workarea_size,
                    XIP_BASE + image.offset, image.size);
    return NB_IO;
}

nb_boot_ops nb_rp2350_boot_ops(nb_rp2350_boot_context *context)
{
    return (nb_boot_ops){context, take_service_request, launch_image};
}
