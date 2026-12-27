/* The eMMC protocol, as little of it as a test of a host controller needs: single commands, the way from CMD0 to the
 * transfer state, transfers of blocks of the user area. It uses the operations of the host only and stops at the first
 * error, without a repeat. The caller owns the lock of the host, or each command takes it for itself (mmc_door.h).
 * 호스트 컨트롤러 테스트에 필요한 만큼만 구현한 eMMC 프로토콜이다. 단일 명령, CMD0부터 전송 상태까지의 과정과 사용자 영역 블록
 * 전송을 다룬다. 호스트 연산만 사용하고 첫 오류에서 재시도 없이 멈춘다. 호출자가 호스트 잠금을 잡거나 각 명령이 직접
 * 잡는다(mmc_door.h). */
#ifndef MMC_WALK_H
#define MMC_WALK_H

#include "mmc_door.h"

#define WALK_RCA 0x00010000u
/* The request of the last command, with what the host has put into it.
 * 마지막 명령의 요청과 호스트가 채운 내용 */
extern struct kw_mmc_req walk_req;

/* One command without data. The result of the host.
 * 데이터 없는 명령 하나다. 호스트의 결과를 반환한다. */
int walk_cmd(const struct kw_device *dev, uint32_t opcode, uint32_t arg, uint32_t flags);
/* One command with data: n blocks at buf. dir: KW_MMC_DATA_*.
 * 데이터가 있는 명령 하나다. buf에서 n블록을 처리하며 dir은 KW_MMC_DATA_*다. */
int walk_data(const struct kw_device *dev, uint32_t opcode, uint32_t arg, uint32_t dir, void *buf, uint32_t n, uint32_t ms);
/* set_ios of the host.
 * 호스트의 set_ios */
int walk_ios(const struct kw_device *dev, uint32_t hz, uint32_t width, uint32_t timing);
/* Waits up to one second for the end of busy. KW_OK, KW_ETIMEOUT.
 * 사용 중 상태가 끝날 때까지 최대 1초를 기다린다. KW_OK 또는 KW_ETIMEOUT을 반환한다. */
int walk_busy(const struct kw_device *dev);
/* CMD0 to CMD7, then the clock and the width: 52 MHz with high-speed timing for hz > 26,000,000. KW_ENODEV: nothing answers
 * CMD1. *sector: whether the device takes sector numbers.
 * CMD0부터 CMD7까지 실행한 뒤 클록과 폭을 설정한다. hz > 26,000,000이면 고속 타이밍에 52 MHz를 쓴다. CMD1에 응답이 없으면
 * KW_ENODEV다. *sector는 장치가 섹터 번호를 받는지 나타낸다. */
int walk_up(const struct kw_device *dev, uint32_t hz, uint32_t width, int *sector);
/* The device back to the transfer state behind a failed command: CMD13, CMD12 if it asks for it, busy.
 * 명령 실패 뒤 장치를 전송 상태로 돌린다. CMD13, 필요하면 CMD12를 보내고 사용 중 상태를 처리한다. */
int walk_settle(const struct kw_device *dev);
/* n blocks from `block` on: CMD17 or CMD24 for one, CMD23 and CMD18 or CMD25 for more; then the end of busy.
 * `block`부터 n블록을 처리한다. 하나면 CMD17 또는 CMD24, 여러 개면 CMD23과 CMD18 또는 CMD25를 쓴다. 이후 사용 중 상태가
 * 끝나기를 기다린다. */
int walk_rw(const struct kw_device *dev, int sector, uint32_t block, void *buf, uint32_t n, uint32_t dir);

#endif /* MMC_WALK_H / MMC_WALK_H 헤더 가드 끝 */
