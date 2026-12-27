/* The commands of an eMMC as 32-bit code on the real kernel: a jump into the host driver trips the guard, also of a second thread in the
 * middle of a command, and what a command itself calls; so does a start of the host by somebody else than the driver core; the door refuses what no eMMC is sent, and what leaves the device; the subsystem itself works. The host has the
 * whole test (tests/drivers/mmc/test_mmc_door.c).
 * 실제 커널에서 eMMC 명령을 32비트 코드로 시험한다. 호스트 드라이버로 바로 진입하면 보호 검사에 걸린다. 명령 처리 중 두 번째
 * 스레드가 진입하거나 명령 자체가 호출한 코드가 진입해도 같다. 드라이버 코어 외의 다른 쪽이 호스트를 시작할 때도 막힌다.
 * 진입점은 eMMC에 보내면 안 되는 명령과 장치 범위를 벗어나는 요청을 거부하고 서브시스템 자체는 동작한다. 전체 테스트는
 * 호스트에서 실행한다(tests/drivers/mmc/test_mmc_door.c). */
#include <string.h>
#include "../kernel/test_image.h"
#include "devicetree_generated.h"
#include <kw/emmc.h>
#include <kw/guard.h>
#include "rammmc.h"

/* The runner reads these.
 * 실행기가 이 값들을 읽는다. */
KW_USED volatile uint32_t failed_at, jumped, refused, guests, done;

static kw_thread_t tmain, tguest;
static uint32_t smain[1024] TEST_STACK, sguest[256] TEST_STACK;
static kw_sem_t come, gone;
static volatile int guest_result;

FATAL_ENDS_THE_RUN

static void bad(uint32_t line)
{
    failed_at = line;
    finish(line);
}
#define MUST(c) do { if (!(c)) bad(__LINE__); } while (0)

#define HOST  (&kw_dev_emmc0)
#define DATA  ((struct rammmc_data *)kw_dev_emmc0.data)
#define RD    KW_MMC_DATA_READ
#define WR    KW_MMC_DATA_WRITE
static uint8_t buf[8u * 512u], back[8u * 512u];

static struct kw_guard_trip trip(void)
{
    struct kw_guard_trip t;

    kw_guard_get(&t);
    return t;
}
static void after_reset(void) { kw_guard_record = (struct kw_guard_trip){ 0 }; }

static struct kw_mmc_req request(uint32_t opcode, uint32_t arg, uint32_t data, uint32_t blocks)
{
    return (struct kw_mmc_req){ .arg = arg, .resp = { 1 }, .buf = (data & RD) != 0u ? back : buf, .blocks = (uint16_t)blocks, .timeout_ms = 10,
                                .opcode = (uint8_t)opcode, .flags = (uint8_t)(KW_MMC_RSP_R1 | data) };
}
static int jump(void)
{
    struct kw_mmc_req q = request(24, 5, WR, 1);
    const int r = ((const struct kw_mmc_ops *)HOST->api)->request(HOST, &q);

    return r == KW_EGUARD && q.err == KW_MMC_ERR_HOST && q.resp[0] == 0u;
}
static int door(uint32_t opcode, uint32_t arg, uint32_t data, uint32_t blocks)
{
    struct kw_mmc_req q = request(opcode, arg, data, blocks);

    return DATA->door(HOST, &q);
}
/* A trip of the door, and the device has seen nothing.
 * 진입점에서 차단돼 장치에는 아무것도 전달되지 않았다. */
static void trips(uint32_t opcode, uint32_t arg, uint32_t data, uint32_t blocks)
{
    const uint32_t seen = DATA->seen;

    after_reset();
    MUST(door(opcode, arg, data, blocks) == KW_EGUARD && DATA->seen == seen);
    MUST(trip().trips == 1u && trip().site == KW_GUARD_SITE_MMC_CMD && trip().start == opcode && trip().count == arg && trip().latched == 1u);
    after_reset();
    refused++;
}

static void guest(void *arg)
{
    (void)arg;
    for (;;) {
        (void)kw_sem_take(&come, KW_FOREVER);
        guest_result = jump();
        guests++;
        (void)kw_sem_give(&gone);
    }
}
static void jump_again(void) { guest_result = jump(); }
static void let_the_guest_in(void)
{
    (void)kw_sem_give(&come);
    (void)kw_sem_take(&gone, KW_FOREVER);
}

static void works(uint32_t seed)
{
    uint32_t i;

    for (i = 0u; i < sizeof buf; i++)
        buf[i] = (uint8_t)(i * 7u + (i >> 8) + seed);
    MUST(kw_emmc_write(HOST, KW_EMMC_AREA_USER, 2, buf, 8) == KW_OK && kw_emmc_write(HOST, KW_EMMC_AREA_USER, 10, buf, 1) == KW_OK);
    memset(back, 0, sizeof back);
    MUST(kw_emmc_read(HOST, KW_EMMC_AREA_USER, 2, back, 8) == KW_OK && memcmp(buf, back, sizeof buf) == 0);
    MUST(kw_emmc_read(HOST, KW_EMMC_AREA_USER, 10, back, 1) == KW_OK && memcmp(buf, back, 512) == 0);
    MUST(kw_emmc_read(HOST, KW_EMMC_AREA_BOOT1, RAMMMC_BOOT - 1u, back, 1) == KW_OK);
    MUST(trip().trips == 0u);
}

static void main_thread(void *arg)
{
    static const uint8_t opcodes[] = { 4, 5, 10, 14, 15, 16, 19, 21, 22, 26, 27, 28, 29, 30, 35, 36, 38, 39, 42, 53, 54, 55, 56, 60, 63, 64, 88, 255 };
    static const uint32_t switches[] = { 0x03B30800u, 0x01B30300u, 0x01B30800u, 0x03A20100u, 0x01AD0400u, 0x03B70500u, 0x03B90200u, 0x04B70200u,
                                         0x03B70201u, 0x03A50100u, 0x03010100u, 0x00000001u };
    static const uint32_t bad_blocks[] = { RAMMMC_BLOCKS, RAMMMC_BLOCKS + 1u, 0x7FFFFFFFu, 0x80000000u, 0xFFFFFFFFu };
    uint32_t i, seen;

    (void)arg;
    MUST(kw_dev_init(1) == 0 && kw_dev_is_ready(HOST));
    works(1);

    /* Past the door, with the lock and without it.
     * 잠금을 잡은 경우와 잡지 않은 경우 모두 진입점을 건너뛴다. */
    for (i = 0u; i < 2u; i++) {
        MUST(i == 0u || DATA->lock(HOST) == KW_OK);
        seen = DATA->seen;
        MUST(jump() && DATA->seen == seen && trip().trips == 1u && trip().site == KW_GUARD_SITE_MMC_PASS && trip().count == 24u);
        MUST(trip().start == (uint32_t)(uintptr_t)HOST && trip().latched == 1u);
        jumped++;
        if (i != 0u)
            DATA->unlock(HOST);
        MUST(kw_emmc_write(HOST, KW_EMMC_AREA_USER, 2, buf, 1) == KW_EGUARD && kw_emmc_read(HOST, KW_EMMC_AREA_USER, 2, back, 1) == KW_OK);
        after_reset();
    }

    /* The function that starts the host, while the host is in use.
     * 호스트를 사용 중일 때 호스트 시작 함수를 호출한다. */
    seen = DATA->seen;
    MUST(HOST->drv->probe(HOST) == KW_EGUARD && DATA->seen == seen && kw_dev_is_ready(HOST));
    MUST(trip().trips == 1u && trip().site == KW_GUARD_SITE_MMC_PASS && trip().count == 0x102u && trip().start == (uint32_t)(uintptr_t)HOST);
    jumped++;
    after_reset();
    works(4);

    /* What a command calls runs in its thread, and the pass was for the command.
     * 명령이 호출하는 코드는 같은 스레드에서 실행되지만 통과 권한은 해당 명령에만 부여됐다. */
    DATA->inside = jump_again;
    MUST(kw_emmc_read(HOST, KW_EMMC_AREA_USER, 10, back, 1) == KW_OK && memcmp(buf, back, 512) == 0);
    MUST(guest_result == 1 && trip().trips == 1u && trip().site == KW_GUARD_SITE_MMC_PASS);
    jumped++;
    after_reset();

    /* Through the door.
     * 진입점을 거쳐 접근한다. */
    seen = DATA->seen;
    MUST(door(24, 5, WR, 1) == KW_EPERM && DATA->seen == seen && trip().trips == 0u);       /* it does not hold the lock
         * 잠금을 잡고 있지 않다 */
    MUST(DATA->lock(HOST) == KW_OK);
    for (i = 0u; i < sizeof opcodes; i++)
        trips(opcodes[i], 0x00010000u, 0, 0);
    for (i = 0u; i < sizeof switches / sizeof switches[0]; i++)
        trips(6, switches[i], 0, 0);
    trips(0, 0xF0F0F0F0u, 0, 0);
    trips(23, 0, 0, 0);
    trips(23, 0x40000001u, 0, 0);
    for (i = 0u; i < sizeof bad_blocks / sizeof bad_blocks[0]; i++) {
        trips(24, bad_blocks[i], WR, 1);
        trips(17, bad_blocks[i], RD, 1);
        MUST(door(23, 4, 0, 0) == KW_OK);
        trips(25, bad_blocks[i], WR, 4);
    }
    trips(25, 2, WR, 4);
    MUST(door(23, 4, 0, 0) == KW_OK);
    trips(25, RAMMMC_BLOCKS - 3u, WR, 4);
    MUST(door(23, 4, 0, 0) == KW_OK && door(25, RAMMMC_BLOCKS - 4u, WR, 4) == KW_OK && DATA->last == 25u && trip().trips == 0u);
    seen = DATA->seen;
    MUST(door(24, 39, WR, 1) == KW_EPERM && door(24, 32, WR, 1) == KW_EPERM && DATA->seen == seen && trip().trips == 0u);   /* read-only
         * 읽기 전용 */
    MUST(door(24, 40, WR, 1) == KW_OK && DATA->last == 24u);
    MUST(door(6, 0x01B30100u, 0, 0) == KW_OK);                      /* the wire says boot area 1, the subsystem does not know of it
         * 선로에는 부트 영역 1로 표시되지만 서브시스템은 그 사실을 모른다 */
    trips(24, 16, WR, 1);
    MUST(door(6, 0x02B30700u, 0, 0) == KW_OK && door(24, 16, WR, 1) == KW_OK);
    DATA->unlock(HOST);
    works(2);

    /* Another thread, while a command is on its way: before the host has asked for the pass, and behind that.
     * 명령이 진행되는 동안 다른 스레드에서 시도한다. 호스트가 통과 권한을 요청하기 전과 후를 모두 시험한다. */
    for (i = 1u; i <= 20u; i++) {
        if (i % 2u != 0u)
            DATA->entry = let_the_guest_in;
        else
            DATA->inside = let_the_guest_in;
        MUST(kw_emmc_read(HOST, KW_EMMC_AREA_USER, 10, back, 1) == KW_OK && memcmp(buf, back, 512) == 0);
        MUST(guests == i && guest_result == 1 && trip().trips == i && trip().site == KW_GUARD_SITE_MMC_PASS);
    }
    after_reset();
    works(3);
    done = 1u;
    finish(0);
}

int main(void)
{
    kw_kernel_init();
    kw_sem_init(&come, 0, 0);
    kw_sem_init(&gone, 0, 0);
    MUST(kw_dev_init(0) == 0);
    (void)kw_thread_create(&tmain, "main", main_thread, NULL, smain, sizeof smain, 4, KW_AFFINITY_ANY);
    (void)kw_thread_create(&tguest, "guest", guest, NULL, sguest, sizeof sguest, 5, KW_AFFINITY_ANY);
    (void)kw_arch_start_secondaries();
    kw_kernel_start();
    return 0;
}
