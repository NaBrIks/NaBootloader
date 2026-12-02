#include "nabootloader/boot.h"

nb_status nb_boot_try_application(const nb_flash *flash, const nb_boot_ops *ops,
                                  nb_span image)
{
    if (!flash || !ops || !ops->take_service_request || !ops->launch) {
        return NB_INVALID;
    }
    if (ops->take_service_request(ops->context)) {
        return NB_OK;
    }
    const nb_partition application = {0, image, 0};
    const nb_status status = nb_layout_validate(flash, (nb_layout){&application, 1});
    if (status != NB_OK) {
        return status;
    }
    const nb_status launch = ops->launch(ops->context, image);
    return launch == NB_OK ? NB_IO : launch;
}
