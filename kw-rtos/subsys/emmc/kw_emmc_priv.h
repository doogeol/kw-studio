/* Private to subsys/emmc: numbers of the eMMC standard (JESD84-B51), time limits, and what the sources share.
 * subsys/emmc 내부에서 쓰는 eMMC 표준(JESD84-B51)의 수치, 시간 제한과 소스 간 공유 항목이다. */
#ifndef KW_EMMC_PRIV_H
#define KW_EMMC_PRIV_H

#include <kw/emmc.h>
#include <kw/guard.h>
#include "mmc/mmc_owner.h"

/* Commands.
 * 명령 */
#define EMMC_GO_IDLE        0u
#define EMMC_SEND_OP_COND   1u
#define EMMC_ALL_SEND_CID   2u
#define EMMC_SET_RCA        3u
#define EMMC_SLEEP          5u
#define EMMC_SWITCH         6u
#define EMMC_SELECT         7u
#define EMMC_SEND_EXT_CSD   8u
#define EMMC_SEND_CSD       9u
#define EMMC_STOP           12u
#define EMMC_SEND_STATUS    13u
#define EMMC_READ_ONE       17u
#define EMMC_READ_MANY      18u
#define EMMC_BLOCK_COUNT    23u
#define EMMC_WRITE_ONE      24u
#define EMMC_WRITE_MANY     25u
#define EMMC_ERASE_FIRST    35u
#define EMMC_ERASE_LAST     36u
#define EMMC_ERASE          38u             /* its argument is KW_EMMC_ERASE_* / 인자는 KW_EMMC_ERASE_*다 */
#define EMMC_RCA_ARG        0x00010000u     /* the host gives the address, always 1 / 호스트가 주소를 지정하며 항상 1이다 */
#define EMMC_OCR_ARG        0x40FF8080u     /* CMD1: all voltages, and the host knows sector addresses
                                             * CMD1은 모든 전압을 허용하며 호스트가 섹터 주소를 지원함을 알린다 */
#define EMMC_SLEEP_BIT      0x00008000u     /* CMD5: go to sleep / CMD5로 절전 상태에 들어간다 */
#define EMMC_RELIABLE_BIT   0x80000000u     /* CMD23: a reliable write follows / CMD23 뒤에 신뢰성 쓰기가 이어진다 */

/* Bytes of EXT_CSD. Written with CMD6 are only those marked W, all of them volatile: CMD0 or a loss of power takes them
 * back. There is no function that writes a byte given by a caller, so a byte that can be programmed only once is out of
 * reach; and the door in drivers/mmc/mmc_core.c has a list of its own of the commands, bytes and values that it lets through: what
 * is new here needs a row there.
 * EXT_CSD 바이트다. CMD6로 쓰는 것은 W로 표시한 것뿐이며 모두 휘발성이라 CMD0 또는 전원 차단으로 되돌아간다. 호출자가 지정한
 * 임의의 바이트를 쓰는 함수가 없으므로 한 번만 프로그램할 수 있는 바이트에는 접근할 수 없다. drivers/mmc/mmc_core.c의 검사
 * 코드에도 허용할 명령, 바이트, 값 목록이 따로 있으므로 여기에 추가하면 그쪽에도 행을 추가해야 한다. */
#define EXT_FLUSH_CACHE     32u     /* W / 쓰기 가능(W) */
#define EXT_CACHE_CTRL      33u     /* W / 쓰기 가능(W) */
#define EXT_POWER_OFF       34u     /* W / 쓰기 가능(W) */
#define EXT_DATA_SECTOR     61u
#define EXT_RST_N           162u
#define EXT_WR_REL_PARAM    166u
#define EXT_BOOT_WP         173u    /* W, bit 0 only; goes with the power or RST_n, not with CMD0
                                     * W이며 비트 0만 쓴다. 전원 차단 또는 RST_n으로 해제되며 CMD0으로는 해제되지 않는다. */
#define EXT_ERASE_GROUP     175u    /* W / 쓰기 가능(W) */
#define EXT_PARTITION       179u    /* bits 2:0 only, see emmc_area_set() / 비트 2:0만 사용한다. emmc_area_set()을 참고한다. */
#define EXT_BUS_WIDTH       183u    /* W, reads as 0 / W이며 읽으면 0 */
#define EXT_HS_TIMING       185u    /* W / 쓰기 가능(W) */
#define EXT_POWER_CLASS     187u    /* W / 쓰기 가능(W) */
#define EXT_REV             192u
#define EXT_DEVICE_TYPE     196u
#define EXT_PART_SWITCH     199u
#define EXT_PWR_CL          200u    /* 200, 201: at 1.95 V, 52 and 26 MHz; 202, 203: at 3.6 V
                                     * 200, 201은 1.95 V에서 각각 52, 26 MHz이며 202, 203은 3.6 V 기준이다 */
#define EXT_SEC_COUNT       212u
#define EXT_SLEEP_NOTIFY    216u
#define EXT_BOOT_MULT       226u
#define EXT_SEC_FEATURE     231u
#define EXT_TRIM_MULT       232u
#define EXT_CMD6_TIME       248u
#define EXT_CACHE_SIZE      249u

/* Device status, the response R1.
 * 장치 상태를 담은 R1 응답이다. */
#define ST_STATE(st)        (((st) >> 9) & 15u)
#define ST_TRAN             4u
#define ST_DATA             5u
#define ST_RCV              6u
#define ST_READY            0x00000100u     /* READY_FOR_DATA / READY_FOR_DATA 상태 */
#define ST_ADDRESS          0xC0000000u     /* out of range, misaligned / 범위를 벗어났거나 정렬이 맞지 않음 */
#define ST_WRITE_PROTECT    0x04008000u     /* bit 15: an erase has left out protected blocks
                                             * 비트 15는 지우기에서 보호된 블록이 제외됐다는 뜻이다 */
#define ST_COM_CRC          0x00800000u     /* the command before was damaged on its way and not executed
                                             * 앞 명령이 전송 중 손상돼 실행되지 않았다 */
#define ST_UNREADABLE       0x00380000u     /* CARD_ECC_FAILED, CC_ERROR, ERROR: a read that ended without data was the fault of the block
                                             * CARD_ECC_FAILED, CC_ERROR, ERROR는 데이터 없이 읽기가 끝난 원인이 해당 블록에
                                             * 있음을 나타낸다. */
#define ST_ERRORS           0xFDF90080u     /* every error bit but 15, which is above, and 13: an erase sequence was given up
                                             * 위의 비트 15와 지우기 시퀀스 중단을 뜻하는 비트 13을 제외한 모든 오류 비트 */

#define ST_SWITCH_ERROR     0x00000080u     /* one of them: the CMD6 before was refused
                                             * 그중 하나로 이전 CMD6가 거부됐다는 뜻이다 */

/* Time limits in milliseconds, constants because the device states the others in EXT_CSD.
 * 밀리초 단위의 시간 제한 상수다. 나머지는 장치가 EXT_CSD에서 알려 준다. */
#define EMMC_RAMP_MS        50u             /* no answer to CMD1 at all: the supply may rise for 35 ms
                                             * CMD1에 응답이 전혀 없는 경우다. 전원 상승에 35 ms가 걸릴 수 있다. */
#define EMMC_READY_MS       1000u           /* the device answers and is not ready / 장치가 응답하지만 아직 준비되지 않았다 */
#define EMMC_CMD6_MS        2600u           /* before EXT_CSD is known / EXT_CSD를 확인하기 전 */
#define EMMC_CMD6_MIN_MS    500u            /* what a device states is taken as at least this
                                             * 장치가 더 작은 값을 알려도 최소한 이 값으로 본다 */
#define EMMC_FLUSH_MS       30000u
#define EMMC_SLEEP_MS       1000u           /* S_A_TIMEOUT is at most 0.84 s / S_A_TIMEOUT은 최대 0.84 s다 */
#define EMMC_BUSY_MAX_MS    60000u          /* no wait for the device is longer, but for an erase
                                             * 지우기를 제외하고 장치를 더 오래 기다리는 일은 없다 */
#define EMMC_ERASE_UNIT_MS  300u            /* TRIM_MULT counts these; the longest limit is 2 x 255 of them
                                             * TRIM_MULT는 이 단위를 세며 가장 긴 제한은 2 x 255단위다 */
/* A limit in ticks is computed in 32 bits: at most 153,000 ms.
 * tick 단위 제한 시간은 32비트로 계산하며 최대 153,000 ms다. */
_Static_assert(KW_CFG_TICK_HZ <= 10000, "an eMMC needs KW_CFG_TICK_HZ of at most 10000");

#define EMMC_ERASE_BLOCKS   1024u           /* most blocks of one erase sequence: 512 KiB
                                             * 한 지우기 시퀀스의 최대 블록 수는 512 KiB에 해당한다 */
#define EMMC_BYTE_BLOCKS    0x800000u       /* 32 bits of byte address reach no further, whatever size is stored
                                             * 저장된 크기와 관계없이 32비트 바이트 주소로는 더 멀리 갈 수 없다 */
#define EMMC_BLOCK_SHIFT    9u              /* kw_emmc_card.shift of a device with byte addresses: blocks of 512 bytes
                                             * 바이트 주소를 쓰는 장치의 kw_emmc_card.shift다. 블록 크기는 512바이트다. */
#define EMMC_AREA_UNSURE    0xFFu           /* kw_emmc_card.area / kw_emmc_card.area 값 */

/* What a call does. The first three: kw_emmc_transfer().
 * 호출의 작업 종류다. 처음 세 가지는 kw_emmc_transfer()에서 처리한다. */
#define EMMC_OP_READ        0u
#define EMMC_OP_WRITE       1u
#define EMMC_OP_WRITE_REL   2u              /* with the reliable-write request / 신뢰성 쓰기 요청 포함 */
#define EMMC_OP_ERASE       3u              /* no buffer / 버퍼 없음 */

static inline struct kw_emmc_card *emmc_card(const struct kw_device *dev)
{
    return &((struct kw_mmc_host *)dev->data)->card;
}

/* The start of every call of a user: asks for the arguments and the state of the device, takes the lock and makes the checks of
 * kw_emmc_enter(). op: EMMC_OP_*; all but READ are refused after a guard has tripped (KW_EGUARD), and
 * where nobody has opened the area for writing (KW_EPERM, kw_guard_write()). buf: count blocks, or for an erase
 * anything but NULL. KW_OK: the caller owns the lock and the card is ready. Otherwise nobody does.
 * 사용자 호출마다 먼저 인자와 장치 상태를 확인하고 잠금을 잡은 뒤 kw_emmc_enter()의 검사를 수행한다. op는 EMMC_OP_*다. READ
 * 외에는 보호 검사가 실패한 뒤(KW_EGUARD) 또는 아무도 쓰기용으로 영역을 열지 않은 경우(KW_EPERM, kw_guard_write()) 거부한다.
 * buf는 count블록 크기이며 지우기에서는 NULL이 아닌 값이면 된다. KW_OK이면 호출자가 잠금을 소유하고 카드는 준비된 상태다. 그
 * 밖에는 잠금 소유자가 없다. */
int kw_emmc_begin(const struct kw_device *dev, uint32_t area, uint32_t block, const void *buf, uint32_t count, uint32_t op);

/* May this be done with count blocks now? KW_OK, always for a read; KW_EGUARD: a guard has tripped; KW_EPERM: a part of it is closed
 * for writing. Asked behind the lock, for which the caller may have waited, and again between two pieces.
 * 지금 count개 블록에 이 작업을 해도 되는지 확인한다. 읽기는 항상 KW_OK다. 보호 검사가 실패했으면 KW_EGUARD, 일부라도 쓰기가
 * 닫혀 있으면 KW_EPERM이다. 잠금을 기다렸을 수 있으므로 획득한 뒤 확인하고 두 조각 사이에서 다시 확인한다. */
int kw_emmc_may(const struct kw_device *dev, uint32_t area, uint32_t block, uint32_t count, uint32_t op);

/* All functions below: thread, with the lock of the host held. Those that send a command return the result of the host, or
 * what the status of the device says: KW_EPERM, KW_EINVAL or KW_EIO.
 *
 * What holds whenever the lock is free and the card state is READY: the device is in transfer state and not busy, with the
 * modes that struct kw_emmc_card names and the user area selected. In every other state the next command is CMD0.
 * 아래 함수는 모두 스레드에서 호스트 잠금을 잡고 호출한다. 명령을 보내는 함수는 호스트의 결과 또는 장치 상태에 따른 KW_EPERM,
 * KW_EINVAL, KW_EIO를 반환한다. 잠금이 풀려 있고 카드가 READY이면 장치는 항상 전송 상태로 busy가 아니며 struct kw_emmc_card의
 * 모드가 적용되고 사용자 영역이 선택돼 있다. 그 밖의 상태에서 다음 명령은 CMD0이다. */

/* The checks behind the lock: device ready, card in use, [block, block + count) inside the area. Sets a stale card up again.
 * 잠금을 잡은 뒤 장치가 준비됐고 카드를 사용 중이며 [block, block + count)가 해당 영역 안인지 검사한다. 오래된 상태의 카드는
 * 다시 설정한다. */
int kw_emmc_enter(const struct kw_device *dev, uint32_t area, uint32_t block, uint32_t count);
/* The issue check, on its own copy of the size: [block, block + count), count not 0, lies in the area and within the reach of the
 * addresses of the device. KW_EGUARD: it does not, or the copy is damaged. Once for a whole request before its first command, so that
 * none stops half-way, and by kw_emmc_issue() for every piece.
 * 별도로 복사한 크기를 바탕으로 전송 전에 검사한다. count가 0이 아니며 [block, block + count)가 영역 안에 있고 장치 주소로
 * 닿아야 한다. 조건에 맞지 않거나 복사본이 손상됐으면 KW_EGUARD다. 중간에 멈추지 않도록 첫 명령 전에 요청 전체를 한 번
 * 검사하고 kw_emmc_issue()가 조각마다 검사한다. */
int kw_emmc_guard(const struct kw_device *dev, uint32_t area, uint32_t block, uint32_t count);
/* The last thing before a command with an address: kw_emmc_guard(), and `area` is the one that is selected now, and count is at most
 * `most`. KW_OK: *arg is what the command says for `block`. KW_EGUARD: nothing may be sent.
 * 주소가 있는 명령 직전의 마지막 검사다. kw_emmc_guard()를 통과하고 `area`가 현재 선택된 영역이며 count가 `most` 이하여야
 * 한다. KW_OK이면 *arg에 `block`에 대한 명령 인자를 담는다. KW_EGUARD이면 아무것도 보내면 안 된다. */
int kw_emmc_issue(const struct kw_device *dev, uint32_t area, uint32_t block, uint32_t count, uint32_t most, uint32_t *arg);
/* r, the answer of the device to a range that kw_emmc_issue() has accepted. KW_EINVAL means that what is known of its size is
 * wrong: it is recorded as a trip.
 * r은 kw_emmc_issue()가 허용한 범위에 대한 장치의 응답이다. KW_EINVAL이면 알고 있던 크기가 틀린 것이므로 보호 검사 실패로
 * 기록한다. */
int kw_emmc_judged(int r, uint32_t block, uint32_t count);
/* One command without data. resp: NULL, or gets the 32 bits of the response, 0 if there is none.
 * 데이터가 없는 명령 하나다. resp는 NULL이거나 32비트 응답을 받는다. 응답이 없으면 0이다. */
int kw_emmc_cmd(const struct kw_device *dev, uint32_t opcode, uint32_t arg, uint32_t flags, uint32_t *resp);
/* KW_OK, or the error that a device status names.
 * KW_OK 또는 장치 상태에 표시된 오류다. */
int kw_emmc_status_error(uint32_t st);
/* Asks for the status: KW_OK if it names no error and the device is in transfer state, ready for data.
 * 상태를 요청한다. 오류가 없고 장치가 전송 상태로 데이터를 받을 준비가 됐으면 KW_OK다. */
int kw_emmc_check(const struct kw_device *dev);
/* Waits until the device lets DAT0 go. KW_ETIMEOUT: not before limit_ms, at most 4 ticks after it.
 * 장치가 DAT0을 놓을 때까지 기다린다. KW_ETIMEOUT은 limit_ms보다 이르게 반환하지 않으며 늦어도 그 뒤 4 tick 안에 반환한다. */
int kw_emmc_wait_busy(const struct kw_device *dev, uint32_t limit_ms);
/* After a failed command: the device back in transfer state, its latched errors dropped.
 * 명령 실패 후 장치를 전송 상태로 돌려놓고 래치된 오류를 지운다. */
int kw_emmc_recover(const struct kw_device *dev);
/* kw_emmc_recover() for a caller that ends here: a device that does not come back makes the card stale.
 * 여기서 처리를 끝내는 호출자용 kw_emmc_recover()다. 장치가 복귀하지 않으면 카드를 stale 상태로 표시한다. */
void kw_emmc_settle(const struct kw_device *dev);
/* Behind an attempt that failed: 1: the caller tries once more. *left is KW_CFG_EMMC_RETRIES at first: so many repeats, then the
 * device from CMD0 and one more, for which *left is EMMC_RENEWED. 0: that was the last one, and the card is stale or failed.
 * 전송 실패 뒤 1을 반환하면 호출자가 다시 시도한다. *left는 처음에 KW_CFG_EMMC_RETRIES다. 그만큼 반복한 뒤 장치를 CMD0부터
 * 다시 설정하고 한 번 더 시도한다. 이때 *left는 EMMC_RENEWED다. 0이면 마지막 시도였고 카드는 stale 또는 실패 상태다. */
#define EMMC_RENEWED 0xFFFFFFFFu
int kw_emmc_again(const struct kw_device *dev, uint32_t *left);
/* Selects a boot area, or returns with the user area selected and the error.
 * 부팅 영역을 선택한다. 오류가 나면 사용자 영역을 선택한 상태로 오류를 반환한다. */
int kw_emmc_area_begin(const struct kw_device *dev, uint32_t area);
/* Selects the user area again. r: result of the work in between, returned unless it is KW_OK and this fails.
 * 사용자 영역을 다시 선택한다. r은 그동안 수행한 작업의 결과다. r이 KW_OK인데 이번 선택이 실패한 경우를 제외하면 r을 반환한다. */
int kw_emmc_area_end(const struct kw_device *dev, int r);
/* Moves count (not 0) blocks between buf and a range that kw_emmc_enter() has accepted. op: EMMC_OP_*.
 * buf와 kw_emmc_enter()가 허용한 범위 사이에 0이 아닌 count개 블록을 옮긴다. op는 EMMC_OP_*다. */
int kw_emmc_transfer(const struct kw_device *dev, uint32_t area, uint32_t block, void *buf, uint32_t count, uint32_t op);
/* Reads the 512 bytes of EXT_CSD.
 * EXT_CSD의 512바이트를 읽는다. */
int kw_emmc_read_ext_csd(const struct kw_device *dev, void *buf);
/* Everything that was acknowledged is on the medium. KW_EIO also once after a loss.
 * 기록을 확인한 데이터가 모두 매체에 있다. 유실이 있었다면 그 뒤에도 한 번 KW_EIO를 반환한다. */
#if KW_CFG_EMMC_CACHE
int kw_emmc_flush(const struct kw_device *dev);
#else
static inline int kw_emmc_flush(const struct kw_device *dev) { (void)dev; return KW_OK; }
#endif

#endif /* KW_EMMC_PRIV_H / KW_EMMC_PRIV_H 끝 */
