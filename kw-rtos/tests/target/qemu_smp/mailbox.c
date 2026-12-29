/* The guest-visible interface, before the kernel unmasks any line. Use literal bus values so the two
 * implementations cannot silently agree on a wrong layout.
 * 커널이 인터럽트를 풀기 전에 실제 버스 값으로 시험한다. 양쪽 구현이 같은 오류를 내도 검출한다. */
#include "../kernel/test_image.h"

#define REG(offset) (*(volatile uint32_t *)(0x40001000u + (offset)))
#define MUST(c) do { if (!(c)) finish(__LINE__); } while (0)

FATAL_ENDS_THE_RUN

static uint32_t send(uint32_t dst, uint32_t op, uint32_t seq)
{
    REG(0x10) = 0x00FFFF00u | op;    /* the device supplies both CPU numbers / 장치가 두 코어 번호를 채운다. */
    REG(0x14) = seq;
    REG(0x18) = 42u;
    REG(0x1C) = 19u + seq;
    REG(0x20) = dst;
    return REG(0x24);
}

static volatile uint32_t warm KW_NOINIT;
static kw_thread_t first;
static uint32_t stack[192];

static void run(void *arg)
{
    kw_key_t key = kw_arch_irq_save();
    kw_tick_t tick = kw_tick_get();
    uint64_t start = kw_time_us();
    uint32_t now = REG(0x6C);

    (void)arg;
    kw_arch_busy_wait(100);
    MUST(REG(0x6C) - now >= 100u);
    MUST(kw_time_us() - start >= 100u);
    /* A pending SysTick bit cannot count how many periods passed while the IRQ was masked.
     * 마스킹 중 지난 틱 수는 SysTick의 pending 비트 하나로 알 수 없다. */
    MUST(kw_core_id() == KW_CFG_TICK_CORE);
    kw_arch_busy_wait(4000000u / KW_CFG_TICK_HZ);
    MUST(kw_tick_get() == tick);
    kw_arch_irq_restore(key);
    while (kw_tick_get() == tick)
        kw_arch_cpu_relax();
    MUST(kw_tick_get() - tick >= 4u);
    finish(0);
}

int main(void)
{
    uint32_t i;

    kw_kernel_init();
    MUST((*(volatile uint32_t *)0xE000E004u & 15u) == 7u);
    MUST(REG(0x68) == 0u && REG(0x28) == 0u);
    /* Reset the whole machine with the level high, a masked FIFO and a CALL in flight.
     * 라인이 올라가고 FIFO가 마스킹되며 CALL이 대기 중일 때 보드 전체를 리셋한다. */
    if (warm != 0x4B574950u) {
        REG(0x68) = 1;
        REG(0x44) = 1;
        MUST(send(0, 2, 1) == 0u && send(0, 3, 2) == 0u);
        REG(0x64) = 0x100;
        MUST((REG(0x28) & 7u) == 7u && REG(0x100) == 3u);
        warm = 0x4B574950u;
        kw_arch_mb();
        *(volatile uint32_t *)0xE000ED0Cu = 0x05FA0004u;    /* AIRCR.SYSRESETREQ */
        for (;;)
            kw_arch_cpu_relax();
    }
    MUST(!REG(0x44) && !REG(0x2C) && !REG(0x30) && !REG(0x50) && !REG(0x100));
    MUST((*(volatile uint32_t *)0xE000E21Cu & 1u) == 0u);
    MUST(send(16, 2, 0) == 3u);
    MUST(send(1, 2, 0) == 2u);
    REG(0x68) = 1;
    MUST(REG(0x68) == 1u);
    MUST(send(0, 127, 0) == 3u);

    /* The seventeenth packet must not overwrite the first. Even a full, masked FIFO
     * must not stop a CALL or an atomic set-and-take of the fast requests.
     * 17번째 패킷은 첫 항목을 덮어쓰지 못한다. 대기열이 꽉 차도 CALL과 빠른 요청은 동작한다. */
    REG(0x44) = 1;
    for (i = 0; i < 16u; i++)
        MUST(send(0, 2, i) == 0u);
    MUST(send(0, 2, 16) == 1u);
    MUST(REG(0x44) == 1u && (REG(0x28) & 7u) == 4u);
    MUST((*(volatile uint32_t *)0xE000E21Cu & 1u) == 0u);
    MUST(send(0, 3, 92) == 0u && send(0, 3, 93) == 1u);
    MUST((*(volatile uint32_t *)0xE000E21Cu & 1u) != 0u);
    REG(0x64) = 0x100;
    REG(0x64) = 0x600;
    MUST((REG(0x28) & 7u) == 7u);
    MUST(REG(0x2C) == 0x10007u && REG(0x2C) == 0u);
    MUST(REG(0x50) == 3u && REG(0x54) == 92u && REG(0x58) == 42u && REG(0x5C) == 111u);
    REG(0x60) = 1;
    MUST((REG(0x28) & 7u) == 4u);

    /* Refill after the first POP, crossing the end of the ring.
     * 첫 POP 직후 다시 채워 링의 끝을 넘는다. */
    for (i = 0; i < 17u; i++) {
        MUST(REG(0x30) == 2u && REG(0x34) == i && REG(0x38) == 42u && REG(0x3C) == 19u + i);
        REG(0x40) = 1;
        if (!i)
            MUST(send(0, 2, 16) == 0u);
    }
    MUST((REG(0x28) & 7u) == 0u);
    REG(0x44) = 0;
    MUST(kw_thread_create(&first, "mailbox", run, NULL, stack, sizeof stack, 2, KW_CORE(0)) == KW_OK);
    (void)kw_arch_start_secondaries();
    kw_kernel_start();
    return 0;
}
