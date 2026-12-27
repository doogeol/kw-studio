/* For host tests: the first bytes of data RAM, and what the stage before a firmware does with them at a reset. It behaves as
 * the boot contract says and is no loader: it reads no image and starts none.
 *
 * This header stands in front of every other one in subsys/boot/kw_boot.c, too (CMakeLists.txt): it gives the component the
 * RAM of the stub instead of that of a board.
 * 호스트 테스트용 데이터 RAM 앞부분과 리셋 시 펌웨어 직전 단계가 이 영역을 처리하는 방식을 구현한다. 부트 규약대로 동작하며
 * 로더 기능은 없다. 이미지를 읽거나 시동하지 않는다. subsys/boot/kw_boot.c에서도 이 헤더를 다른 모든 헤더보다 먼저
 * 포함한다(CMakeLists.txt). 구성 요소가 보드 RAM 대신 스텁의 RAM을 쓰게 한다. */
#ifndef BOOT_STUB_H
#define BOOT_STUB_H

#include <stdint.h>

#define BOOT_STUB_WORDS     64          /* the block for 16 cores has 57 words; the rest shows a write behind it
                                         * 코어 16개용 블록은 57워드다. 나머지 영역으로 블록 끝을 넘는 쓰기를 감지한다 */
extern uint32_t boot_stub_ram[BOOT_STUB_WORDS];
#define KW_BOOT_SHARE_BASE  boot_stub_ram
#ifndef BOOT_STUB_CPUS                  /* the cores of the chip: those of the test variant, or more (CMakeLists.txt)
                                         * 칩의 코어 수는 테스트 빌드의 코어 수 이상이다(CMakeLists.txt) */
#define BOOT_STUB_CPUS      KW_CFG_NUM_CORES
#endif
#define KW_BOOT_NUM_CPUS    BOOT_STUB_CPUS
#include <kw/boot_share.h>

/* RAM after the power has come back: random, the same for the same seed.
 * 전원이 다시 들어온 뒤 RAM은 임의의 값이다. 시드가 같으면 값도 같다. */
void boot_stub_power_on(uint32_t seed);

/* A reset that keeps RAM. The stage takes what is meant for it out of the request (contract 5.3) and writes the relay word
 * and `info`, with a fitting CRC. NULL: it writes no information block, as when a debugger starts the firmware.
 * Returns the request that it acts on, 0 without a valid one.
 * RAM을 유지하는 리셋이다. 앞 단계가 요청에서 자기 몫을 꺼내고(규약 5.3) 릴레이 워드와 `info`를 올바른 CRC와 함께 쓴다.
 * NULL이면 디버거가 펌웨어를 시동할 때처럼 정보 블록을 쓰지 않는다. 실제 처리한 요청을 반환하고 유효한 요청이 없으면 0을
 * 반환한다. */
uint32_t boot_stub_reset(const struct kw_boot_info *info);

/* Writes the CRC that fits to the other fields.
 * 다른 필드에 맞는 CRC를 쓴다. */
void boot_stub_seal(struct kw_boot_info *info);

#endif /* BOOT_STUB_H / BOOT_STUB_H 끝 */
