/* One flash chip and one console, used by two threads: what the drivers keep in order, and what the program has to.
 *
 * The recorder writes a record of 32 bytes into the partition "nor-data" ten times a second and erases a sector when it enters
 * it. The reporter reads the newest record back three times a second and prints it. Both print on the console.
 *
 *   One call is whole. kw_part_read(), kw_part_write() and kw_printf() take the lock of the driver themselves: a read never
 *   meets a chip that is at work, whoever has started the work, and lines never mix. So neither thread needs a lock of its own
 *   for a single call, and nobody has to know who else uses the device.
 *
 *   Several calls that belong together are not. Between the erase and the write of the recorder the place of the newest record
 *   holds 0xFF, and `newest` changes a moment after the flash does. That is a matter of the program: log_lock.
 *
 * Which chip it is and where its controller lies stands in the devicetree of the board.
 * 두 스레드가 플래시 칩 하나와 콘솔 하나를 함께 쓸 때 드라이버와 프로그램이 각각 어떤 순서를 보장해야 하는지 보여 준다. 기록
 * 스레드는 1초에 10번씩 "nor-data" 파티션에 32바이트 레코드를 쓰며 섹터에 진입할 때 지운다. 보고 스레드는 1초에 3번씩 최신
 * 레코드를 다시 읽고 출력한다. 둘 다 콘솔에 출력한다. 개별 호출은 통째로 처리된다. kw_part_read(), kw_part_write(),
 * kw_printf()가 직접 드라이버 락을 잡으므로 누가 작업을 시작했든 작업 중인 칩에서 읽지 않으며 출력 행도 섞이지 않는다. 따라서
 * 한 번의 호출에는 스레드별 락도, 다른 사용자를 알 필요도 없다. 여러 호출을 묶을 때는 다르다. 기록 스레드가 지우고 다시 쓰기
 * 전에는 최신 레코드 자리에 0xFF가 있고 `newest`는 플래시보다 조금 늦게 바뀐다. 프로그램이 log_lock으로 해결할 부분이다. 칩
 * 종류와 컨트롤러 위치는 보드의 devicetree에 있다. */
#include "devicetree_generated.h"
#include <kw/console.h>
#include <kw/device.h>
#include <kw/fmt.h>
#include <kw/kw.h>
#include <kw/kw_arch.h>
#include <kw/storage.h>

#ifdef KW_DT_PART_NOR_DATA_DEVICE
#define WORDS   8u                              /* of a record: its number, six values, the sum of the seven
                                                 * 레코드는 번호 하나, 값 6개와 이 7개의 합으로 구성된다. */
#define BYTES   (4u * WORDS)
#define SECTORS 2u                              /* that the log uses, in turn: the record before is there until the next sector ends
                                                 * 로그가 번갈아 쓰는 영역이다. 이전 레코드는 다음 섹터가 끝날 때까지 남는다. */

static kw_mutex_t log_lock;                     /* the order of erase, write and newest / 지우기, 쓰기, newest 갱신의 순서 */
static uint32_t newest;                         /* place of the last record that was written whole: offset in the partition
                                                 * 마지막으로 온전히 쓴 레코드의 위치로 파티션 안의 오프셋이다. */
static uint32_t sector;                         /* bytes in an erase block / 지우기 블록의 바이트 수 */
static uint32_t recorder_stack[1024 / 4] __attribute__((aligned(KW_ARCH_STACK_BASE_ALIGN)));
static uint32_t reporter_stack[1024 / 4] __attribute__((aligned(KW_ARCH_STACK_BASE_ALIGN)));
static kw_thread_t recorder_t, reporter_t;

/* For a debugger, and for a board without a console.
 * 디버거와 콘솔이 없는 보드용이다. */
KW_USED volatile uint32_t two_users_written, two_users_reported;
KW_USED volatile int two_users_error;           /* the first error, or KW_OK / 첫 오류 또는 KW_OK */

static uint32_t sum(const uint32_t *record)
{
    uint32_t s = 0x5A5A5A5Au, i;

    for (i = 0; i < WORDS - 1u; i++)
        s = (s << 1 | s >> 31) ^ record[i];
    return s;
}

static int record(uint32_t number)
{
    const struct kw_partition *part = &kw_partitions[KW_PART_NOR_DATA];
    uint32_t place = number * BYTES % (SECTORS * sector), i, words[WORDS] = { number };
    int r;

    for (i = 1; i < WORDS - 1u; i++)
        words[i] = number * i;
    words[WORDS - 1u] = sum(words);

    r = kw_mutex_lock(&log_lock, KW_FOREVER);
    if (r != KW_OK)
        return r;
    if (place % sector == 0u)
        r = kw_part_erase(part, place, sector); /* tens of milliseconds; the thread sleeps, others use the chip meanwhile
                                                 * 수십 밀리초가 걸려 스레드가 잠든다. 그동안 다른 스레드가 칩을 쓴다. */
    if (r == KW_OK)
        r = kw_part_write(part, place, words, BYTES);
    if (r == KW_OK) {
        newest = place;
        two_users_written = number + 1u;
    }
    (void)kw_mutex_unlock(&log_lock);
    if (r == KW_OK && place % sector == 0u)
        (void)kw_printf("recorder: sector %u\n", (unsigned)(place / sector));
    return r;
}

static int report(void)
{
    uint32_t words[WORDS];
    int r = kw_mutex_lock(&log_lock, KW_FOREVER);

    if (r != KW_OK)
        return r;
    r = two_users_written == 0u ? KW_EAGAIN : kw_part_read(&kw_partitions[KW_PART_NOR_DATA], newest, words, BYTES);
    (void)kw_mutex_unlock(&log_lock);           /* printing takes long: not with the lock
                                                 * 출력은 오래 걸리므로 락을 놓고 한다. */
    if (r == KW_EAGAIN)
        return KW_OK;                           /* nothing yet / 아직 없다. */
    if (r == KW_OK && words[WORDS - 1u] != sum(words))
        r = KW_EIO;
    if (r == KW_OK) {
        (void)kw_printf("reporter: record %u, %u\n", (unsigned)words[0], (unsigned)words[1]);
        two_users_reported++;
    }
    return r;
}

static void ended(const char *who, int r)
{
    if (two_users_error == KW_OK)
        two_users_error = r;
    (void)kw_printf("%s: error %d\n", who, r);
}

static void recorder(void *arg)
{
    struct kw_storage_geometry g;
    uint32_t number = 0;
    int r;

    (void)arg;
    (void)kw_dev_init(1);                       /* the devices that are not there since kw_dev_init(0)
                                                 * kw_dev_init(0) 때부터 준비된 장치 외의 장치 */
    r = kw_part_geometry(&kw_partitions[KW_PART_NOR_DATA], &g);     /* KW_ENODEV: no chip is fitted
         * KW_ENODEV는 칩이 장착되지 않았다는 뜻이다. */
    if (r == KW_OK && g.count < SECTORS * g.erase_units)
        r = KW_ENOSPC;
    sector = g.erase_units;
    while (r == KW_OK) {
        r = record(number++);
        (void)kw_thread_sleep(KW_MS(100));
    }
    ended("recorder", r);
}

static void reporter(void *arg)
{
    int r = KW_OK;

    (void)arg;
    while (r == KW_OK) {
        (void)kw_thread_sleep(KW_MS(300));
        r = report();
    }
    ended("reporter", r);
}
#endif

int main(void)
{
    kw_kernel_init();
    (void)kw_dev_init(0);                       /* the console, and what it needs / 콘솔과 그 동작에 필요한 항목 */
    kw_console_puts("kw-rtos two_users\n");
#ifdef KW_DT_PART_NOR_DATA_DEVICE
    kw_mutex_init(&log_lock);
    if (kw_thread_create(&recorder_t, "recorder", recorder, NULL, recorder_stack, sizeof recorder_stack, KW_PRIO_LOWEST / 2,
                         KW_AFFINITY_ANY) != KW_OK ||
        kw_thread_create(&reporter_t, "reporter", reporter, NULL, reporter_stack, sizeof reporter_stack, KW_PRIO_LOWEST / 2,
                         KW_AFFINITY_ANY) != KW_OK)
        kw_fatal_hook(2, NULL);
#else
    kw_console_puts("the board has no partition \"nor-data\"\n");      /* a derived board may have removed it
         * 파생 보드가 제거했을 수도 있다. */
#endif
    (void)kw_arch_start_secondaries();          /* a core that does not answer is left out / 응답하지 않는 코어는 제외한다. */
    kw_kernel_start();                          /* never returns / 반환하지 않는다 */
    return 0;
}
