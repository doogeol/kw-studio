/* The test host "kw,sim-mmctest": it counts the calls that reach its table. There is no controller and no device behind it,
 * and its probe() stops after the class part.
 * 테스트 호스트 "kw,sim-mmctest"는 자체 표에 도달한 호출을 센다. 컨트롤러나 연결된 장치가 없으며 probe()는 클래스 부분 뒤에
 * 멈춘다. */
#ifndef MMCTEST_H
#define MMCTEST_H

#include <kw/drivers/mmc.h>
#include "mmc/mmc_owner.h"

struct mmctest_data {
    struct kw_mmc_host host;            /* first: the class finds it at dev->data
                                         * 클래스가 dev->data에서 찾으므로 맨 앞에 둔다. */
    uint32_t requests, ios_calls, busy_asked, resets;
    const struct kw_mmc_req *req;       /* argument of the last request() / 마지막 request()의 인수 */
    const struct kw_mmc_ios *ios;       /* argument of the last set_ios() / 마지막 set_ios()의 인수 */
    int result;                         /* what every operation answers / 모든 연산의 응답 */
};

#endif /* MMCTEST_H / MMCTEST_H 헤더 가드 끝 */
