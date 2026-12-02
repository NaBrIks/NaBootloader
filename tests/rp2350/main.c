#include "nabootloader/rp2350.h"

/* Link check only. Neither writes nor resets the device if executed. */
int main(void)
{
    nb_flash flash;
    static const nb_span protected_ranges[] = {{0, 0x80000}};
    static uint32_t workarea[832];
    nb_rp2350_boot_context context = {workarea, sizeof(workarea)};
    nb_boot_ops boot = nb_rp2350_boot_ops(&context);
    const nb_status init = nb_rp2350_flash_init(&flash, protected_ranges, 1);
    if (init != NB_OK) {
        return (int)init;
    }
    uint32_t word;
    if (!boot.take_service_request) {
        return NB_INVALID;
    }
    return (int)nb_flash_read(&flash, (nb_span){0, sizeof(word)}, &word);
}
