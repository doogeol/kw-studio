/* The test host "kw,sim-mmctest": it counts the calls that reach its table. There is no controller and no device behind it,
 * and its probe() stops after the class part. */
#ifndef MMCTEST_H
#define MMCTEST_H

#include <kw/drivers/mmc.h>
#include "mmc/mmc_owner.h"

struct mmctest_data {
    struct kw_mmc_host host;            /* first: the class finds it at dev->data */
    uint32_t requests, ios_calls, busy_asked, resets;
    const struct kw_mmc_req *req;       /* argument of the last request() */
    const struct kw_mmc_ios *ios;       /* argument of the last set_ios() */
    int result;                         /* what every operation answers */
};

#endif /* MMCTEST_H */
