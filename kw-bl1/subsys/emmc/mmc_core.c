/* kw-bl1, class mmc: the eMMC device behind a host controller: identification, choice of the boot area, read and write of one
 * block. "dev" is the host; everything that depends on the controller is behind the kw_mmc_host_*() functions, and a command
 * is named by its index KW_MMC_CMD*. One data line, single blocks, polling. This is the only file that sends commands:
 * scripts/check_names.py checks it.
 * kw-bl1의 mmc 클래스는 호스트 컨트롤러에 연결된 eMMC 장치를 식별하고 부팅 영역을 선택하며 한 블록을 읽고 쓴다. "dev"는
 * 호스트다. 컨트롤러에 따라 달라지는 부분은 모두 kw_mmc_host_*() 함수에서 처리하고 명령은 인덱스 KW_MMC_CMD*로 지정한다.
 * 데이터 선 하나, 단일 블록, 폴링 방식을 쓴다. 이 파일만 명령을 보내며 scripts/check_names.py가 확인한다. */
#include <kw/driver.h>
#include <kw/boot_share.h>
#include <kw/block.h>
#include <kw/emmc.h>
#include <kw/drivers/mmc.h>

/* What gives an address its meaning, behind every guard: bit 8 = the device takes sector numbers, bits 7:0 = the area selected
 * last. Kept twice, the second time inverted: when a stray write hit one of them, neither is believed and nothing is sent.
 * 모든 보호 검사 뒤에서 주소의 의미를 결정하는 값이다. 비트 8은 장치가 섹터 번호를 받음을 나타내고 비트 7:0은 마지막으로
 * 선택한 영역이다. 두 번 저장하되 두 번째는 반전한다. 잘못된 쓰기로 하나가 손상되면 어느 쪽도 믿지 않고 아무것도 보내지
 * 않는다. */
#define BY_SECTOR 0x100u
KW_HOST_STATIC uint32_t mmc_state[2];

static void keep(uint32_t state)
{
    mmc_state[0] = state;
    mmc_state[1] = ~state;
}

static int damaged(void)
{
    return mmc_state[0] != ~mmc_state[1];
}

/* An identification that ends half way. The image that starts now comes from another medium or the stream, nobody calls
 * kw_mmc_done(), and the device has to be idle at the jump all the same (contract 7): so CMD0 goes out here.
 * 식별이 중간에 끝났다. 이제 시작할 이미지는 다른 매체나 스트림에서 오므로 kw_mmc_done()을 호출할 곳이 없다. 그래도 분기 시
 * 장치는 유휴 상태여야 하므로(규약 7) 여기서 CMD0을 보낸다. */
static int give_up(const struct kw_device *dev)
{
    kw_mmc_done(dev);
    return -1;
}

static int identify(const struct kw_device *dev)
{
    const struct kw_mmc_cfg *c = dev->cfg;      /* the members that every host of the class begins with
                                                 * 이 클래스의 모든 호스트 맨 앞에 있는 멤버 */
    uint32_t r, n;

    mmc_state[1] = mmc_state[0];        /* nothing is known until the device has answered
                                         * 장치가 응답할 때까지는 아무것도 알 수 없다 */
    if (kw_mmc_host_init(dev))
        return -1;
    kw_delay_ms(c->power_ms);           /* >= 74 clocks at 400 kHz; the supply, if BL1 is the first to use it
                                         * 400 kHz에서 클록 74회 이상과 BL1이 처음 사용할 때의 전원 공급 시간 */
    if (kw_mmc_host_cmd(dev, KW_MMC_CMD0_INIT, 0, 0))   /* whatever DAT0 shows: legal in every state
                                                         * DAT0의 값과 관계없이 모든 상태에서 허용된다. */
        return -1;                      /* it has no answer: the host is dead or DAT0 stays low, and more commands take minutes
                                         * 응답이 없다. 호스트가 동작하지 않거나 DAT0이 계속 저레벨이라 추가 명령에 몇 분이
                                         * 걸린다. */
    for (n = 0; ; n++) {
        if (n == 1000)
            return give_up(dev);        /* not ready after about 1 s / 약 1 s 뒤에도 준비되지 않음 */
        if (!kw_mmc_host_cmd(dev, KW_MMC_CMD1, 0x40FF8080u, &r)) {
            if (r & 0x80000000u)
                break;
        } else {
            if (n >= 50)
                return give_up(dev);    /* silent: no device / 응답이 없으므로 장치가 없다 */
            if (kw_mmc_host_cmd(dev, KW_MMC_CMD0_INIT, 0, 0))   /* it may have missed CMD0 while its supply was rising
                                                                 * 전원 전압이 올라가는 동안 CMD0을 놓쳤을 수 있다. */
                return -1;
        }
        kw_delay_ms(1);
    }
    keep((r >> 22) & BY_SECTOR);        /* bit 30; CMD0 selected area 0 / 비트 30이다. CMD0이 영역 0을 선택했다. */
    if (kw_mmc_host_cmd(dev, KW_MMC_CMD2, 0, 0) || kw_mmc_host_cmd(dev, KW_MMC_CMD3, 1u << 16, &r) ||
        kw_mmc_host_cmd(dev, KW_MMC_CMD7, 1u << 16, &r) || kw_mmc_host_clock(dev, c->div_xfer))
        return give_up(dev);
    return 0;
}

#define R1_ILLEGAL_COMMAND 0x00400000u  /* the command before this one: it had no answer / 바로 앞 명령은 응답이 없었다. */

/* A status (R1) without an error bit, state tran.
 * 오류 비트가 없고 tran 상태인 상태 응답(R1) */
static int good(uint32_t r)
{
    return (r & 0xFDF81E00u) == 0x0800u;
}

static int sw(const struct kw_device *dev, uint32_t arg)
{
    uint32_t r;

    if (kw_mmc_host_cmd(dev, KW_MMC_CMD6, arg, &r) || kw_mmc_host_cmd(dev, KW_MMC_CMD13, 1u << 16, &r))
        return -1;
    return (r & 0x1F80u) == 0x0900u ? 0 : -1;           /* tran, READY_FOR_DATA, no SWITCH_ERROR
                                                         * tran 상태로 READY_FOR_DATA이며 SWITCH_ERROR가 없다 */
}

static int select_area(const struct kw_device *dev, uint32_t area)
{
    uint32_t mode = mmc_state[0] & BY_SECTOR;

    if (area == (mmc_state[0] & 0xFFu))
        return 0;
    keep(mode | 0xFFu);
    if (sw(dev, 0x02B30700u) || (area && sw(dev, 0x01B30000u | area << 8)))
        return -1;
    keep(mode | area);
    return 0;
}

/* One block: 0 when the device took the address and the data came.
 * 한 블록을 읽는다. 장치가 주소를 받고 데이터가 들어오면 0이다. */
static int block(const struct kw_device *dev, uint32_t arg, uint8_t *dst)
{
    uint32_t r;

    return kw_mmc_host_cmd(dev, KW_MMC_CMD17, arg, &r) || (r & 0xC0000000u) || kw_mmc_host_read512(dev, dst);
}

/* No CRC protects bit 30 of the answer to CMD1. If it gets lost, BL1 would send 512 times the block number, to a write as well,
 * and the device would take it. So "byte addresses" is believed when the device behaves so and says it twice: it has to refuse a
 * block at an address that is no multiple of 512. A device that counts sectors delivers that one, block 1 of slot 3, and is not
 * used. "Sector" is tested in kw_mmc_read(). What bl1_blk holds is lost; no caller needs it.
 * CMD1 응답의 비트 30은 CRC로 보호되지 않는다. 이 비트가 사라지면 BL1은 쓸 때도 블록 번호의 512배를 보내고 장치는 그대로
 * 받아들인다. 따라서 장치가 바이트 주소 방식이라고 두 번 알리고 실제로도 그렇게 동작해야 믿는다. 512의 배수가 아닌 주소의
 * 블록은 거부해야 한다. 섹터 단위 장치는 해당 블록(slot 3의 블록 1)을 보내므로 사용하지 않는다. 섹터 방식은 kw_mmc_read()에서
 * 검사한다. bl1_blk의 내용은 사라지지만 필요한 호출자는 없다. */
int kw_mmc_init(const struct kw_device *dev)
{
    if (dev != KW_DEV_BOOT_MMC || identify(dev))
        return -1;
    if (mmc_state[0] & BY_SECTOR)
        return 0;
    if ((KW_DT_BOOT_EMMC == KW_MEDIUM_EMMC_BOOT && select_area(dev, 1)) || !block(dev, KW_BL1_LBA_ODD, bl1_blk))
        return give_up(dev);
    return identify(dev);               /* the refused block may have left an error behind; and "byte" a second time
                                         * 거부한 블록에서 오류가 남았을 수 있다. 바이트 주소도 두 번째로 확인한다. */
}

#ifndef KW_HOST_TEST                     /* there the layout is a variable / 거기서는 배치가 변수다. */
_Static_assert(!(KW_BL1_LBA_CEIL & 511u) && (KW_BL1_LBA_ODD & 511u) && KW_BL1_LBA_ODD == KW_BL1_LBA_FLOOR + 1u,
               "the block behind a multiple of 512 lies below the ceiling; the odd address is misaligned in bytes");
#endif

/* A device with byte addresses that is asked by sector numbers refuses them, but for the multiples of 512: a foreign block. So the
 * block behind such a one is read before it, and thrown away. first and blk come apart: a sum could have wrapped.
 * 바이트 주소 장치에 섹터 번호를 보내면 512의 배수가 아닌 번호는 거부하지만 512의 배수이면 엉뚱한 블록을 준다. 따라서 그런
 * 블록을 읽기 전에 바로 다음 블록을 먼저 읽고 버린다. 합산 시 넘쳤을 수 있어 first와 blk는 따로 받는다. */
int kw_mmc_read(const struct kw_device *dev, uint32_t area, uint32_t first, uint32_t blk, uint8_t *dst)
{
    uint32_t t, lba = first + blk;      /* used behind the checks only, where it did not wrap
                                         * 검사 뒤 오버플로가 없음을 확인한 곳에서만 쓴다 */

    /* Outside of the slots: nothing is sent. The area goes into a CMD6: a larger number would change the boot configuration.
     * slot 밖이면 아무것도 보내지 않는다. 영역 번호는 CMD6에 들어가므로 더 큰 번호를 쓰면 부팅 설정이 바뀐다. */
    if (dev != KW_DEV_BOOT_MMC || area > 2u || (area == 0u) != (KW_DT_BOOT_EMMC == KW_MEDIUM_EMMC_USER) ||
        first - KW_BL1_LBA_FLOOR > KW_BL1_LBA_CEIL - KW_BL1_LBA_FLOOR || blk >= KW_BL1_LBA_CEIL - first)
        return -1;
    for (t = 0; t < 2; t++) {
        if (!damaged() && !(KW_DT_BOOT_EMMC == KW_MEDIUM_EMMC_BOOT && select_area(dev, area)) &&
            !((mmc_state[0] & BY_SECTOR) && !(lba & 511u) && block(dev, lba + 1u, dst)) &&
            !block(dev, mmc_state[0] & BY_SECTOR ? lba : lba << 9, dst))
            return 0;
        if (kw_mmc_init(dev))           /* the one recovery, for every error: again from the controller reset
                                         * 모든 오류의 복구 방법은 하나다. 컨트롤러 리셋부터 다시 시작한다. */
            break;
    }
    return -1;
}

int kw_mmc_known(void)
{
    return !damaged();
}

void kw_mmc_done(const struct kw_device *dev)
{
    if (dev != KW_DEV_BOOT_MMC)
        return;
    mmc_state[1] = mmc_state[0];        /* what identify() noted is believed no longer: damaged() from here on */
    /* The device has to be idle at the jump (contract 7): once more when the host did not take the command.
     * 분기할 때 장치가 유휴 상태여야 하므로(규약 7) 호스트가 명령을 받지 않았다면 한 번 더 보낸다. */
    if (kw_mmc_host_cmd(dev, KW_MMC_CMD0, 0, 0))
        kw_mmc_host_cmd(dev, KW_MMC_CMD0, 0, 0);
}

int kw_mmc_write(const struct kw_device *dev, uint32_t area, uint32_t lba, uint8_t *rec, uint32_t off)
{
    uint32_t r, v, cmd = KW_MMC_CMD24, *w;

    if (dev != KW_DEV_BOOT_MMC)
        return -1;
    /* Block 1, the state record, of slot 3 or 4 (contract 3): BL1 has nothing else to write.
     * slot 3 또는 4의 상태 기록인 블록 1이다(규약 3). BL1은 그 외에는 쓰지 않는다. */
    if (KW_DT_BOOT_EMMC == KW_MEDIUM_EMMC_BOOT ? area - 1u > 1u || lba != 128u + 1u :
        area || (lba != 2048u + 256u + 1u && lba != 2048u + 1152u + 1u))
        return -1;
    if ((off & 15u) || off - 32u > 48u)
        return -1;                      /* no tried word: the caller's block is not touched
                                         * 시도 표시 워드가 없으면 호출자의 블록에 손대지 않는다. */
    if (damaged())
        goto fail;                      /* asked before the read, which would repair the state and hide that */
    w = (uint32_t *)(void *)(rec + off);
    v = *w;                             /* the one word that is taken from the caller; the others are as the device has them now
                                         * 이 워드 하나만 호출자에게서 가져온다. 나머지는 장치의 현재 값 그대로다. */
    if (kw_mmc_read(dev, area, lba - 1u, 1u, rec))
        return -1;
    *w = v;
    if (damaged())
        goto fail;
    if (!(KW_DT_BOOT_EMMC == KW_MEDIUM_EMMC_BOOT && select_area(dev, area))) {
        if (KW_CFG_BL1_EMMC_RELIABLE) {
            if (!kw_mmc_host_cmd(dev, KW_MMC_CMD23, 0x80000001u, &r)) {
                if (good(r))            /* an error bit: the device says no, and gets a plain write
                                         * 오류 비트가 있으면 장치가 거부한 것이므로 일반 쓰기를 보낸다. */
                    cmd = KW_MMC_CMD25; /* reliable write of one sector: old or new after a power cut
                                         * 한 섹터를 신뢰성 쓰기로 기록하면 전원이 끊겨도 옛 값이나 새 값 중 하나가 남는다. */
            } else if (kw_mmc_host_cmd(dev, KW_MMC_CMD13, 1u << 16, &r) || !good(r ^ R1_ILLEGAL_COMMAND)) {
                goto fail;              /* no answer, and not because the device does not know CMD23: no plain write then
                                         * 응답이 없고 장치가 CMD23을 모르는 경우도 아니므로 일반 쓰기를 하지 않는다. */
            }
        }
        if (!kw_mmc_host_cmd(dev, cmd, mmc_state[0] & BY_SECTOR ? lba : lba << 9, &r) && !kw_mmc_host_write512(dev, rec) &&
            !kw_mmc_host_cmd(dev, KW_MMC_CMD13, 1u << 16, &r) && good(r))
            return 0;
    }
fail:
    kw_mmc_init(dev);                   /* a refused block can leave the device in the receive state: start it again;
                                         * 블록을 거부한 뒤 장치가 수신 상태로 남을 수 있어 다시 시작한다. */
    return -1;                          /* the write is not repeated (no trial then)
                                         * 쓰기는 반복하지 않는다. 이때는 시험 부팅도 하지 않는다. */
}
