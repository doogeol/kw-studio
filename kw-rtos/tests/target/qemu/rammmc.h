/* TEST: an eMMC host for machines that have none, with the device: 8,388,608 blocks with sector addresses, boot areas of 1,024 blocks, 1
 * line. It holds the first blocks of the user area; the others take every write and read as 0.
 * eMMC 호스트가 없는 장비를 위한 테스트용 호스트와 장치다. 섹터 주소를 쓰는 8,388,608블록과 각각 1,024블록인 부트 영역, 라인
 * 1개가 있다. 사용자 영역의 첫 블록들만 보관하고 나머지는 모든 쓰기를 받아들이며 읽으면 0을 반환한다. */
#ifndef RAMMMC_H
#define RAMMMC_H

#include <kw/drivers/mmc.h>

#define RAMMMC_BLOCKS   0x800000u
#define RAMMMC_BOOT     1024u
#define RAMMMC_HELD     12u

struct rammmc_data {
    struct kw_mmc_host host;                /* first: the class part / 맨 앞에 클래스 부분을 둔다. */
    volatile uint32_t seen;                 /* commands and changes of the bus that have reached the device
                                             * 장치에 전달된 명령과 버스 변경 */
    volatile uint32_t last;                 /* the last opcode / 마지막 명령 코드 */
    void (*volatile entry)(void);           /* called at the start of the next request, before it asks for its pass, once
                                             * 다음 요청 시작 시 통과 권한을 요청하기 전에 한 번 호출한다 */
    void (*volatile inside)(void);          /* called in the middle of the next CMD17, once / 다음 CMD17 도중 한 번 호출한다 */
    /* The door of the subsystem, for the test: its object is none of the eMMC stack, and the build lets no other name it.
     * 테스트용 서브시스템 진입점이다. 해당 오브젝트는 eMMC 스택에 속하지 않으며 빌드에서는 다른 오브젝트가 이 진입점을
     * 참조하지 못하게 한다. */
    int (*door)(const struct kw_device *host, struct kw_mmc_req *req);
    int (*lock)(const struct kw_device *host);
    void (*unlock)(const struct kw_device *host);
    uint8_t medium[RAMMMC_HELD][KW_MMC_BLOCK];
};

#endif /* RAMMMC_H / RAMMMC_H 끝 */
