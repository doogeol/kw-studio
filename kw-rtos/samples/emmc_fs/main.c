/* A file system on the eMMC of the board: partition "fs" of its devicetree.
 *
 * The thread mounts it, counts the starts of the board in a file and shows the count with what the device is. Then it adds a line
 * to a log every second.
 *
 * It erases nothing: if the partition cannot be mounted, it says so and ends. Whether the medium is blank or holds data that this
 * firmware cannot read, only you know. For a blank one, build once with -DKW_SAMPLE_EMMC_FS_FORMAT=ON: that firmware FORMATS a
 * partition that it cannot mount, and all data of the partition is lost.
 *
 * Which controller the board has, where it is and how the card is divided stands in the devicetree: this file and its
 * CMakeLists.txt are the same for all of them.
 * 보드 eMMC에 둔 파일 시스템으로 devicetree의 "fs" 파티션이다. 스레드는 이를 마운트하고 보드 시작 횟수를 파일에 기록해 장치
 * 정보와 함께 표시한다. 그 뒤 1초마다 로그에 한 줄씩 추가한다. 이 예제는 아무것도 지우지 않는다. 파티션을 마운트할 수 없으면
 * 알리고 끝낸다. 매체가 비었는지, 이 펌웨어가 읽지 못하는 자료가 있는지는 사용자만 안다. 빈 매체라면
 * -DKW_SAMPLE_EMMC_FS_FORMAT=ON으로 한 번 빌드한다. 그 펌웨어는 마운트할 수 없는 파티션을 포맷하며 파티션의 자료는 모두
 * 사라진다. 보드의 컨트롤러 종류와 위치, 카드 분할 방식은 devicetree에 있어 이 파일과 CMakeLists.txt는 모든 보드에서 같다. */
#include "devicetree_generated.h"
#include <kw/console.h>
#include <kw/device.h>
#include <kw/emmc.h>
#include <kw/kw.h>
#include <kw/kw_arch.h>
#include <kw/kw_fs.h>
#include <kw/storage.h>

#ifndef KW_SAMPLE_EMMC_FS_FORMAT
#define KW_SAMPLE_EMMC_FS_FORMAT 0      /* 1: format what cannot be mounted; CMakeLists.txt sets it
                                         * 1이면 마운트할 수 없는 파티션을 포맷한다. CMakeLists.txt가 설정한다. */
#endif

#ifdef KW_DT_PART_FS_DEVICE
#define LOG_MAX 4096                    /* bytes; then it begins anew / 바이트 단위다. 이후 처음부터 다시 시작한다. */

static kw_fs_t fs;
static struct kw_part_blockdev disk;
static kw_file_t file;                  /* large, with a cache of 512 bytes: not on the stack
                                         * 512바이트 캐시가 있어 크므로 스택에 두지 않는다. */
static kw_thread_t thread;
/* littlefs needs about 1 KB, an eMMC call that has to initialise the device again 640 bytes, kw_dev_init(1) 950 bytes.
 * littlefs에는 약 1 KB, 장치를 다시 초기화해야 하는 eMMC 호출에는 640바이트, kw_dev_init(1)에는 950바이트가 필요하다. */
static uint32_t stack[2048 / 4] __attribute__((aligned(KW_ARCH_STACK_BASE_ALIGN)));

/* For a debugger, and for a board without a console.
 * 디버거와 콘솔이 없는 보드용이다. */
KW_USED int emmc_fs_result;             /* KW_OK, or the error that has ended the demo / KW_OK 또는 데모를 종료시킨 오류 */
KW_USED uint32_t emmc_fs_starts, emmc_fs_lines;

static void print(const char *text, uint32_t n)
{
    char line[12];                      /* ten digits, the line feed, the 0 / 숫자 10자리와 줄바꿈, 끝의 0 */
    uint32_t i = sizeof line;

    line[--i] = 0;
    line[--i] = '\n';
    do {
        line[--i] = (char)('0' + n % 10u);
        n /= 10u;
    } while (n != 0u);
    kw_console_puts(text);
    kw_console_puts(line + i);
}

static int count_starts(void)
{
    int r = kw_fs_read_file(&fs, "/starts", &emmc_fs_starts, sizeof emmc_fs_starts);

    if (r != (int)sizeof emmc_fs_starts) {
        if (r < 0 && r != KW_ENOENT)
            return r;
        emmc_fs_starts = 0;
    }
    emmc_fs_starts++;
    return kw_fs_write_file(&fs, "/starts", &emmc_fs_starts, sizeof emmc_fs_starts);
}

static int add_line(void)
{
    static const char line[] = "one second more\n";
    static kw_fs_dirent_t log;          /* holds a name: not on the stack / 이름을 담으므로 스택에 두지 않는다. */
    int full = kw_fs_stat(&fs, "/log", &log) == KW_OK && log.size >= LOG_MAX;
    int r = kw_fs_open(&fs, &file, "/log", KW_FS_O_WRONLY | KW_FS_O_CREAT | (full ? KW_FS_O_TRUNC : KW_FS_O_APPEND)), end;

    if (r != KW_OK)
        return r;
    r = kw_fs_write(&file, line, sizeof line - 1u);
    end = kw_fs_close(&file);           /* here it is on the medium / 여기서는 매체에 기록된 상태다. */
    return r < 0 ? r : end;
}

static int mount(void)
{
    int r = kw_fs_mount(&fs, &disk.bd);

    if (r == KW_OK)
        return r;
    print("partition \"fs\" cannot be mounted: -", (uint32_t)-r);
#if KW_SAMPLE_EMMC_FS_FORMAT
    kw_console_puts("formatting it (KW_SAMPLE_EMMC_FS_FORMAT=ON): all its data is lost\n");
    r = kw_fs_format(&fs, &disk.bd);
    return r == KW_OK ? kw_fs_mount(&fs, &disk.bd) : r;
#else
    kw_console_puts("nothing was erased. If the medium is blank, build once with -DKW_SAMPLE_EMMC_FS_FORMAT=ON to format it\n");
    return r;
#endif
}

static int start(void)
{
    struct kw_emmc_info info;
    int r;

    (void)kw_dev_init(1);
    if (!kw_dev_is_ready(KW_DT_PART_FS_DEVICE))
        return kw_dev_error(KW_DT_PART_FS_DEVICE);      /* KW_ENODEV: no eMMC is fitted
                                                         * KW_ENODEV는 eMMC가 장착되지 않았다는 뜻이다. */
    r = kw_emmc_get_info(KW_DT_PART_FS_DEVICE, &info);
    if (r != KW_OK)
        return r;
    print("MiB: ", info.sec_count / 2048u);
    print("clock: ", info.clock_hz);
    print("lines: ", info.bus_width);
    r = kw_blockdev_from_partition(&kw_partitions[KW_PART_FS], &disk, 0);
    if (r == KW_OK)
        r = mount();
    if (r == KW_OK)
        r = count_starts();
    if (r == KW_OK)
        print("starts: ", emmc_fs_starts);
    return r;
}

static void demo(void *arg)
{
    (void)arg;
    emmc_fs_result = start();
    while (emmc_fs_result == KW_OK) {
        kw_thread_sleep(KW_MS(1000));
        emmc_fs_result = add_line();
        emmc_fs_lines++;
    }
    print("ended: -", (uint32_t)-emmc_fs_result);
}
#endif

int main(void)
{
    kw_kernel_init();
    (void)kw_dev_init(0);               /* the console, and what it needs / 콘솔과 그 동작에 필요한 항목 */
    kw_console_puts("kw-rtos emmc_fs\n");
#ifdef KW_DT_PART_FS_DEVICE
    if (kw_thread_create(&thread, "demo", demo, NULL, stack, sizeof stack, KW_PRIO_LOWEST / 2, KW_AFFINITY_ANY) != KW_OK)
        kw_fatal_hook(2, &thread);
#else
    kw_console_puts("the board has no partition \"fs\"\n");   /* a derived board may have switched its eMMC off
                                                               * 파생 보드에서 eMMC를 껐을 수도 있다. */
#endif
    (void)kw_arch_start_secondaries();  /* a core that does not answer is left out / 응답하지 않는 코어는 제외한다. */
    kw_kernel_start();                  /* never returns / 반환하지 않는다 */
    return 0;
}
