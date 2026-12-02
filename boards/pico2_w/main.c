#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "hardware/regs/addressmap.h"
#include "hardware/watchdog.h"
#include "pico/bootrom.h"
#include "pico/stdlib.h"
#include "nabootloader/rp2350.h"
#include "board_layout.h"

#if NB_BOARD_NVS
#include "nabootloader/nvs.h"
#endif

_Static_assert(NB_NVS_INTENT_SIZE == 4096, "The port uses one erase-intent sector");
_Static_assert(NB_APP_OFFSET + NB_APP_SIZE <= NB_FS_OFFSET, "App must end before LittleFS");

/* The ROM must keep this area intact while loading the application's data. */
static uint32_t boot_workarea[832] __attribute__((section(".nb_rom_workarea")));
static nb_span app = {NB_APP_OFFSET, NB_APP_SIZE};

static nb_span protected_ranges[] = {
    {0, NB_NVS_OFFSET},
    {NB_NVS_INTENT_OFFSET + NB_NVS_INTENT_SIZE,
     NB_APP_OFFSET - (NB_NVS_INTENT_OFFSET + NB_NVS_INTENT_SIZE)},
    {NB_FS_OFFSET, PICO_FLASH_SIZE_BYTES - NB_FS_OFFSET}
};

#if NB_BOARD_NVS
static void report_nvs(const nb_flash *flash)
{
    const nb_span data = {NB_NVS_OFFSET, NB_NVS_SIZE};
    nb_nvs *store = NULL;
    const nb_nvs_result status = nb_nvs_mount(flash, data, NB_NVS_INTENT_OFFSET, &store);
    if (status != NB_NVS_OK) {
        printf("NVS mount=%d\n", (int)status);
        return;
    }
    const char *slots[] = {"cfg0", "cfg1"};
    static uint8_t profile[2048];
    unsigned found = 0;
    for (size_t i = 0; i < sizeof(slots) / sizeof(slots[0]); ++i) {
        size_t length = sizeof(profile);
        const nb_nvs_result read = nb_nvs_get(store, "nawfstore", slots[i], profile, &length);
        if (read == NB_NVS_OK && length >= 22 && memcmp(profile, "NWF1", 4) == 0) {
            ++found;
        }
    }
    volatile uint8_t *wipe = profile;
    for (size_t i = 0; i < sizeof(profile); ++i) {
        wipe[i] = 0;
    }
    printf("NVS mount=0 nawfstore_records=%u\n", found);
    nb_nvs_unmount(store);
}
#endif

#if NB_BOARD_WEB
void nb_web_run(const nb_flash *flash, nb_status boot);
#endif

int main(void)
{
    nb_rp2350_boot_context context = {boot_workarea, sizeof(boot_workarea)};
    const nb_boot_ops ops = nb_rp2350_boot_ops(&context);
    nb_rp2350_partition current_app;
    const bool valid_app = nb_rp2350_partition_read(3, &current_app) == NB_OK &&
        current_app.span.offset == NB_APP_OFFSET &&
        current_app.span.size <= PICO_FLASH_SIZE_BYTES - NB_APP_OFFSET;
    if (valid_app) {
        app = current_app.span;
        protected_ranges[2].offset = app.offset + app.size;
        protected_ranges[2].size = PICO_FLASH_SIZE_BYTES - protected_ranges[2].offset;
    }
    nb_flash flash;
    const nb_status initialized = nb_rp2350_flash_init(&flash, protected_ranges,
                                     sizeof(protected_ranges) / sizeof(protected_ranges[0]));
    const nb_status boot = initialized == NB_OK && valid_app
        ? nb_boot_try_application(&flash, &ops, app) : initialized;

    stdio_init_all();
#if NB_BOARD_WEB
    if (initialized == NB_OK) {
        nb_web_run(&flash, boot);
    }
#endif
    for (;;) {
        switch (getchar_timeout_us(100000)) {
        case 'a':
            watchdog_reboot(0, 0, 25);
            break;
        case 'b':
            reset_usb_boot(0, 0);
            break;
        case 'r':
            printf("NaBootloader service boot=%d app_offset=%08lx\n",
                   (int)boot, (unsigned long)app.offset);
#if NB_BOARD_NVS
            if (initialized == NB_OK) {
                report_nvs(&flash);
            }
#endif
            break;
        default:
            break;
        }
    }
}
