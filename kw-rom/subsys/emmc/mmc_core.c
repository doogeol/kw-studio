/* kw-rom: eMMC device: identification, choice of the area, read of single blocks. Commands 0, 1, 2, 3, 6, 7, 13 and 17
 * only, one data line, at most 400 kHz until CMD7 and at most 20 MHz after it (contract 3.1). There is one recovery
 * for every error: everything again from the controller reset.
 * kw-rom의 eMMC 장치 식별, 영역 선택과 단일 블록 읽기다. 명령 0, 1, 2, 3, 6, 7, 13, 17만 사용하고 데이터 라인은 하나다.
 * CMD7까지는 최대 400 kHz, 이후는 최대 20 MHz다(규약 3.1). 모든 오류의 복구 방식은 하나로 컨트롤러 리셋부터 전부 다시 한다. */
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
    const struct kw_mmc_cfg *c = dev->cfg;              /* the common members come first in the cfg of every host
                                                         * 모든 호스트의 cfg는 공통 멤버로 시작한다 */
    uint32_t r, n;

    mmc_state[1] = mmc_state[0];        /* nothing is known until the device has answered
                                         * 장치가 응답할 때까지는 아무것도 알 수 없다 */
    if (kw_mmc_host_init(dev))
        return -1;
    kw_delay_ms(c->power_ms);                          /* supply ramp of the device; >= 74 clocks at 400 kHz
                                                        * 장치 전원이 올라오는 시간이다. 400 kHz에서 최소 74클럭이다. */
    if (kw_mmc_host_cmd(dev, KW_MMC_CMD0_INIT, 0, 0))   /* sent whatever DAT0 shows: legal in every state
                                                         * 모든 상태에서 허용되므로 DAT0 상태와 무관하게 보낸다 */
        return -1;                                      /* no answer is due: the host is dead or DAT0 stays low
                                                         * 응답을 기다릴 명령이 없다. 호스트가 멈췄거나 DAT0이 계속 낮다. */
    for (n = 0; ; n++) {
        if (n == 1000)
            return give_up(dev);                        /* not ready after about 1 s / 약 1 s 뒤에도 준비되지 않음 */
        if (!kw_mmc_host_cmd(dev, KW_MMC_CMD1, 0x40FF8080u, &r)) {
            if (r & 0x80000000u)
                break;
        } else {
            if (n >= 50)
                return give_up(dev);                    /* silent: no device / 응답이 없으므로 장치가 없다 */
            /* It may have missed CMD0 while its supply was rising, or be ready with its answer lost: no CMD1 before a CMD0.
             * 전원이 올라오는 동안 CMD0을 놓쳤거나 준비됐는데 응답이 유실됐을 수 있다. CMD0보다 먼저 CMD1을 보내지 않는다. */
            if (kw_mmc_host_cmd(dev, KW_MMC_CMD0_INIT, 0, 0))
                return give_up(dev);                    /* the host did not send it: again from the controller reset
                                                         * 호스트가 보내지 않아 컨트롤러 리셋부터 다시 시작한다 */
        }
        kw_delay_ms(1);
    }
    keep((r >> 22) & BY_SECTOR);        /* bit 30; CMD0 selected area 0 / 비트 30이다. CMD0이 영역 0을 선택했다. */
    if (kw_mmc_host_cmd(dev, KW_MMC_CMD2, 0, 0) || kw_mmc_host_cmd(dev, KW_MMC_CMD3, 1u << 16, &r) ||
        kw_mmc_host_cmd(dev, KW_MMC_CMD7, 1u << 16, &r) || kw_mmc_host_clock(dev, c->div_xfer))
        return give_up(dev);
    return 0;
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

/* The answer to CMD1 is the only one without a CRC, and its bit 30 decides what every address means. "Byte" where it is "sector"
 * would read wrong blocks that exist, and a confirmed image would count as unconfirmed. So "byte", which only devices up to 2 GB
 * say, is believed when the device behaves so and says it twice: it has to refuse a block at an address that is no multiple of
 * 512. A device that counts sectors delivers that one, block 1 of slot 1, and is not used. "Sector" is tested in kw_mmc_read().
 * What rom_blk holds is lost; no caller needs it.
 * CMD1 응답에만 CRC가 없으며 그 응답의 비트 30이 모든 주소의 의미를 결정한다. 섹터 주소를 바이트 주소로 오인하면 실제로
 * 존재하는 다른 블록을 읽어 확정된 이미지를 미확정으로 판단할 수 있다. 따라서 2 GB 이하 장치만 보고하는 바이트 주소는 장치가
 * 두 번 같은 응답을 하고 동작도 일치할 때만 믿는다. 주소가 512의 배수가 아닌 블록을 거부해야 한다. 섹터 단위 장치는 이 요청에
 * slot 1의 블록 1을 보내므로 사용하지 않는다. 섹터 주소는 kw_mmc_read()에서 검사한다. rom_blk의 기존 내용은 사라지지만 어떤
 * 호출자도 필요로 하지 않는다. */
int kw_mmc_init(const struct kw_device *dev)
{
    if (dev != KW_DEV_BOOT_MMC || identify(dev))
        return -1;
    if (mmc_state[0] & BY_SECTOR)
        return 0;
    if ((KW_DT_BOOT_EMMC == KW_MEDIUM_EMMC_BOOT && select_area(dev, 1)) || !block(dev, KW_ROM_LBA_ODD, rom_blk))
        return give_up(dev);
    return identify(dev);               /* the refused block may have left an error behind; and "byte" a second time
                                         * 거부한 블록에서 오류가 남았을 수 있다. 바이트 주소도 두 번째로 확인한다. */
}

_Static_assert(!(KW_ROM_LBA_CEIL & 511u) && (KW_ROM_LBA_ODD & 511u) && KW_ROM_LBA_ODD == KW_ROM_LBA_FLOOR + 1u,
               "the two blocks behind a multiple of 512 lie below the ceiling; the odd address is misaligned in bytes");

/* A device with byte addresses that is asked by sector numbers refuses them, but for the multiples of 512: a foreign block. So the
 * second block behind such a one is read before it, and thrown away. Not the next one: behind the header of slot 1 or 2 that is the
 * state block, and an image whose state block a power cut has left unreadable has to start (contract 2.3). Block 2 of a slot is
 * padding, which nobody rewrites. first and blk come apart: a sum could have wrapped.
 * 바이트 주소를 쓰는 장치에 섹터 번호로 읽기를 요청하면 512의 배수만 받아들이고 나머지는 거부한다. 받아들인 경우에는 다른
 * 블록을 읽게 된다. 그래서 이런 번호의 블록을 읽기 전에 두 블록 뒤를 먼저 읽고 버린다. 바로 다음 블록은 먼저 읽지 않는다. slot
 * 1이나 2의 헤더 바로 뒤는 상태 블록인데, 정전으로 이 블록을 읽지 못해도 이미지는 부팅해야 한다(규약 2.3). slot의 블록 2는
 * 다시 쓰지 않는 패딩이다. 합이 오버플로했을 수 있어 first와 blk는 따로 받는다. */
int kw_mmc_read(const struct kw_device *dev, uint32_t area, uint32_t first, uint32_t blk, uint8_t *dst)
{
    uint32_t t, lba = first + blk;      /* used behind the checks only, where it did not wrap
                                         * 검사 뒤 오버플로가 없음을 확인한 곳에서만 쓴다 */

    /* Outside of the slots: nothing is sent. The area goes into a CMD6: a larger number would change the boot configuration.
     * slot 밖이면 아무것도 보내지 않는다. 영역 번호는 CMD6에 들어가므로 더 큰 번호를 쓰면 부팅 설정이 바뀐다. */
    if (dev != KW_DEV_BOOT_MMC)
        return -1;
    if (area > 2u || first - KW_ROM_LBA_FLOOR > KW_ROM_LBA_CEIL - KW_ROM_LBA_FLOOR || blk >= KW_ROM_LBA_CEIL - first)
        return -1;
    for (t = 0; t < 2; t++) {
        if (!damaged() && !(KW_DT_BOOT_EMMC == KW_MEDIUM_EMMC_BOOT && select_area(dev, area)) &&
            !((mmc_state[0] & BY_SECTOR) && !(lba & 511u) && block(dev, lba + 2u, dst)) &&
            !block(dev, mmc_state[0] & BY_SECTOR ? lba : lba << 9, dst))
            return 0;
        if (kw_mmc_init(dev))                           /* the one recovery: again from the controller reset
                                                         * 유일한 복구 방법은 컨트롤러 리셋부터 다시 시작하는 것이다 */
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
    /* The device has to be idle at the jump (contract 7): once more when the host did not take the command.
     * 분기할 때 장치가 유휴 상태여야 하므로(규약 7) 호스트가 명령을 받지 않았다면 한 번 더 보낸다. */
    if (dev != KW_DEV_BOOT_MMC)
        return;
    mmc_state[1] = mmc_state[0];        /* what identify() noted is believed no longer: damaged() from here on */
    if (kw_mmc_host_cmd(dev, KW_MMC_CMD0, 0, 0))
        kw_mmc_host_cmd(dev, KW_MMC_CMD0, 0, 0);
}
