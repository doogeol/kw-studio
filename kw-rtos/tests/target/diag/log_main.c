/* A firmware whose texts are not in the image: every core logs in a thread and in an interrupt handler. Read by the tools of
 * the PC (tests/emu/test_log.py).
 * 텍스트를 이미지에 넣지 않은 펌웨어다. 모든 코어가 스레드와 인터럽트 핸들러에서 로그를 남긴다. PC 도구로
 * 읽는다(tests/emu/test_log.py). */
#include "../test_host.h"
#include <kw/console.h>
#include <kw/counters.h>
#include <kw/diag.h>
#include <kw/kw_shell.h>
#include <kw/kw_work.h>
#include <kw/log.h>
#include <kw/serial_shell.h>

#define ROUNDS 3

static kw_shell_t shell;
static kw_thread_t talker[KW_CFG_NUM_CORES];
static uint32_t shell_stack[384], talker_stack[KW_CFG_NUM_CORES][192];

KW_COUNTER(handler_records);
KW_COUNTER(thread_records);

static void in_handler(void *arg)
{
    KW_LOG_WRN("marmot in a handler of core %u, round %u", kw_core_id(), *(const uint32_t *)arg);
    if (kw_core_id() == 0u)
        KW_COUNT(handler_records);              /* not atomic: one core counts / 코어 하나만 세므로 원자 연산을 쓰지 않는다 */
}

static void talk(void *arg)
{
    uint32_t core = (uint32_t)(uintptr_t)arg, i;

    for (i = 0; i < ROUNDS; i++) {
        KW_LOG_INF("walrus in a thread of core %u, %s %d", core, "round", (int)i - 1);
        if (core == 0u)
            KW_COUNT(thread_records);
        (void)kw_smp_call(1u << (core + 1u) % KW_CFG_NUM_CORES, in_handler, &i);     /* in an interrupt, if there is another core
             * 다른 코어가 있으면 인터럽트 안에서 실행한다 */
        (void)kw_thread_sleep(5);
    }
    KW_LOG_DBG("quokka");
}

int main(void);
int main(void)
{
    kw_shell_io_t io;
    uint32_t i;

    kw_kernel_init();
    (void)kw_diag_init();
    KW_LOG_ERR("pangolin before the console, %08X", 0xBEEFu);
    if (kw_dev_init(0) != 0 || kw_shell_serial_io(&io, KW_DT_CONSOLE) != KW_OK || kw_sys_workq_start() != KW_OK)
        test_exit(0xE1);
    kw_shell_init(&shell, &io);
    if (kw_shell_start(&shell, shell_stack, sizeof(shell_stack), 3) != KW_OK)
        test_exit(0xE2);
    for (i = 0; i < KW_CFG_NUM_CORES; i++)
        if (kw_thread_create(&talker[i], "talker", talk, (void *)(uintptr_t)i, talker_stack[i], sizeof(talker_stack[i]), 4, 1u << i) != KW_OK)
            test_exit(0xE3);
    (void)kw_arch_start_secondaries();
    kw_kernel_start();
    return 0;
}
