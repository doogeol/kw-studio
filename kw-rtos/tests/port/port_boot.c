/* Level 1: the image has started with everything that a C program expects.
 * 레벨 1에서는 C 프로그램에 필요한 모든 조건을 갖춰 이미지가 시작됐는지 본다. */
#include "port_items.h"
#include <kw/boot.h>
#include <kw/linker.h>

#define DATA_WORD 0x600DDA7Au
#define WAITS     10u                   /* calls of kw_arch_busy_wait(1000) / kw_arch_busy_wait(1000) 호출 횟수 */

static volatile uint32_t data_words[4] = { DATA_WORD, ~DATA_WORD, 1u, 0x80000000u };
static volatile uint32_t bss_words[16];

/* The line of this item is the first one of the table: main(), the kernel, a thread and the console are there.
 * 이 항목이 테이블의 첫 줄이다. main(), 커널, 스레드, 콘솔이 동작한다. */
void item_boot_entry(void) { PORT_CHECK(kw_thread_self() != NULL); }

void item_boot_data(void)
{
    PORT_CHECK(data_words[0] == DATA_WORD && data_words[1] == ~DATA_WORD);
    PORT_CHECK(data_words[2] == 1u && data_words[3] == 0x80000000u);
}

/* Means something only if RAM held other values before: after a warm start, or on the simulator, which fills it.
 * 웜 부팅 직후나 RAM을 채워 두는 시뮬레이터처럼 이전에 RAM에 다른 값이 있었을 때만 의미가 있다. */
void item_boot_bss(void)
{
    uint32_t i;

    for (i = 0; i < sizeof bss_words / sizeof bss_words[0]; i++)
        PORT_CHECK(bss_words[i] == 0u);
}

void item_boot_stack(void)
{
#if KW_CFG_SIM_BUS
    PORT_SKIP(PORT_SKIP_HARDWARE);      /* threads of the host / 호스트의 스레드 */
#else
    PORT_CHECK(port_boot_sp % (KW_ARCH_STACK_ALIGN > 8 ? KW_ARCH_STACK_ALIGN : 8) == 0u);
    PORT_CHECK(port_boot_sp > KW_DT_DATA_RAM_BASE && port_boot_sp - KW_DT_DATA_RAM_BASE <= KW_DT_DATA_RAM_SIZE);
#endif
}

static void set_flag(void *flag) { *(volatile uint32_t *)flag = 1u; }

/* A more urgent thread runs before the call that starts it returns. The switch is made by a software exception or interrupt of
 * the CPU, which therefore finds its handler.
 * 우선순위가 더 높은 스레드는 시작 호출이 반환하기 전에 실행된다. CPU의 소프트웨어 예외나 인터럽트가 전환을 일으키므로 해당
 * 핸들러를 찾았다는 뜻이다. */
void item_boot_vectors(void)
{
    volatile uint32_t ran = 0;

    PORT_NEED(kw_thread_migrate(NULL, kw_core_id()) == KW_OK);
    port_spawn(0, set_flag, (void *)(uintptr_t)&ran, PORT_PRIO_HIGH, KW_CORE(kw_core_id()));
    PORT_CHECK(ran == 1u);
    PORT_CHECK(port_join(KW_MS(100)));
}

/* A valid block was found (kw_boot_init() has checked version and CRC); here: do its fields make sense.
 * kw_boot_init()이 버전과 CRC를 검사한 유효한 블록이다. 여기서는 필드가 타당한지 본다. */
void item_boot_info(void)
{
#if !KW_CFG_BOOT
    PORT_SKIP(PORT_SKIP_OPTION);
#else
    const struct kw_boot_info *info = kw_boot_info();

    if (info == NULL)
        PORT_SKIP(PORT_SKIP_HARDWARE);  /* a debugger or a chip without such a ROM has started the image
                                         * 디버거 또는 해당 ROM이 없는 칩이 이미지를 시작했다. */
    PORT_CHECK(info->cores >= 1u && info->cores <= KW_BOOT_NUM_CPUS);
    PORT_CHECK(info->reset <= KW_BOOT_RESET_BROWNOUT || info->reset >= 0x80u);
    PORT_CHECK(info->medium <= KW_BOOT_MEDIUM_STREAM);
    PORT_CHECK(info->bl1_slot <= 2u && (info->fw_slot == 0u || info->fw_slot == 3u || info->fw_slot == 4u));
    PORT_CHECK((info->flags & KW_BOOT_F_CLK) == 0u || info->clk_hz != 0u);
#endif
}

#if !KW_CFG_SIM_BUS
/* Two patterns, because a data line that is stuck shows in one of them. The old value comes back: the memory may have an owner.
 * 데이터 라인이 한 값에 고정되면 두 패턴 중 하나에서 드러난다. 메모리에 소유자가 있을 수 있어 원래 값을 복원한다. */
static int word_works(volatile uint32_t *p)
{
    uint32_t key = kw_irq_lock(), old = *p, a, b;

    *p = 0xA5A55A5Au;
    kw_arch_mb();
    a = *p;
    *p = 0x5A5AA5A5u;
    kw_arch_mb();
    b = *p;
    *p = old;
    kw_irq_unlock(key);
    return a == 0xA5A55A5Au && b == 0x5A5AA5A5u;
}

static void check_region(uint8_t *start, uint8_t *end)
{
    uintptr_t first = ((uintptr_t)start + 3u) & ~(uintptr_t)3, last = ((uintptr_t)end & ~(uintptr_t)3) - 4u;

    if (last < first)
        return;                         /* the image fills the memory / 이미지가 메모리를 가득 채운다. */
    PORT_CHECK(word_works((volatile uint32_t *)first));
    PORT_CHECK(word_works((volatile uint32_t *)last));
}
#endif

/* The memory map of the devicetree is that of the chip.
 * devicetree의 메모리 맵이 칩과 일치한다. */
void item_boot_regions(void)
{
#if KW_CFG_SIM_BUS
    PORT_SKIP(PORT_SKIP_HARDWARE);
#else
    check_region(__kw_data_free_start, __kw_data_free_end);
    check_region(__kw_code_free_start, __kw_code_free_end);
#endif
}

/* The loop of kw_arch_busy_wait() against the time of the kernel, which has the resolution of a tick: ten waits from the
 * beginning of a tick. A wrong KW_CFG_CPU_HZ shows only where the two count different clocks: see time.clock.
 * kw_arch_busy_wait()의 루프를 한 틱 단위인 커널 시간과 대조한다. 틱 시작부터 열 번 기다린다. 두 측정이 서로 다른 클록을 셀
 * 때만 잘못된 KW_CFG_CPU_HZ가 드러난다. time.clock을 본다. */
void item_time_busy_wait(void)
{
#if KW_CFG_SIM_BUS
    PORT_SKIP(PORT_SKIP_HARDWARE);      /* its waits move the clock of the simulated devices, not that of the host
                                         * 이 대기는 가상 장치의 시계만 진행시키며 호스트의 시계에는 영향을 주지 않는다. */
#else
    uint64_t start, us, tick_us = 1000000u / KW_CFG_TICK_HZ;
    uint32_t i;

    PORT_CHECK(kw_thread_sleep(1) == KW_OK);
    start = kw_arch_time_us();
    for (i = 0; i < WAITS; i++)
        kw_arch_busy_wait(1000);
    us = kw_arch_time_us() - start;
    PORT_CHECK(us + tick_us > WAITS * 1000u);
    PORT_CHECK(us <= WAITS * 3000u + tick_us);
#endif
}

void item_console_out(void) { PORT_CHECK(port_lines_lost == 0u); }
