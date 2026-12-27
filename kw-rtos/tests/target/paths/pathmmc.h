/* An eMMC host whose operations do nothing, so that the instructions of a call are those of the way to the driver. The device behind it
 * says that all is well: 8,388,608 blocks with sector addresses, one line, no boot areas.
 * 연산이 아무 일도 하지 않는 eMMC 호스트다. 호출에 든 명령어는 드라이버까지 가는 경로의 명령어뿐이다. 연결된 장치는 정상이라고
 * 응답하며 섹터 주소를 쓰는 8,388,608블록과 라인 하나가 있고 부트 영역은 없다. */
#ifndef PATHMMC_H
#define PATHMMC_H

#include <kw/drivers/mmc.h>

struct pathmmc_data {
    struct kw_mmc_host host;            /* first: the class part / 맨 앞에 클래스 부분을 둔다. */
    uint32_t commands;                  /* calls of request() / request() 호출 횟수 */
    uint32_t moved;                     /* blocks that they were to move / 이 호출들이 옮기기로 한 블록 수 */
};

#endif /* PATHMMC_H / PATHMMC_H 끝 */
