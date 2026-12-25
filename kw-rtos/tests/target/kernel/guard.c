/* Stack guard: a thread recurses until a push meets the guard. It is reported as a stack overflow and removed, five times
 * with five alignments of the stack, and the rest goes on. FRAME_WORDS: words that a call leaves unwritten. The compiler adds one
 * where the stack would not stay aligned to 8 bytes, and with 8 words the known limit of such a guard is reached: the stack
 * pointer can stand at the lower end of its 32 bytes when the first write meets them. The overflow is still found, but the CPU
 * has saved its registers below the guard, which is what `saved` counts. With 7 that depends on where the linker puts the
 * stack; ROOM words below it take the registers. Runner: run_guard.py. */
#include "test_image.h"
#include <kw/kw_fault.h>

/* The runner reads these. */
KW_USED volatile uint32_t faults, overflows, saved, highest, resumed;

static volatile uint32_t base;
static kw_thread_t tr, tc;
#define ROOM 8u
static uint32_t sr[ROOM + KW_ARCH_STACK_MIN_WORDS + 68u], sc[KW_ARCH_STACK_MIN_WORDS + 96u];

FATAL_ENDS_THE_RUN

int kw_fault_hook(const kw_fault_info_t *f)
{
    faults++;
    overflows += f->stack_overflow;
    saved += f->frame_valid;                    /* no: the registers would lie in the guard */
    if ((int32_t)(f->sp - base) > (int32_t)highest)
        highest = f->sp - base;
    return KW_FAULT_KILL_THREAD;
}

__attribute__((noinline)) static uint32_t dig(uint32_t n)
{
    volatile uint32_t pad[FRAME_WORDS];

    pad[0] = n;
    if (n == 100000u)
        return 0;
    return dig(n + 1u) + pad[0];
}

static void recurse(void *arg)
{
    (void)arg;
    (void)dig(0);
}

static void other(void *arg)
{
    uint32_t i;

    (void)arg;
    for (i = 0; i < 5; i++) {
        base = (uint32_t)(uintptr_t)(sr + ROOM + i);
        (void)kw_thread_create(&tr, "rec", recurse, NULL, sr + ROOM + i, sizeof(sr) - 4u * ROOM - 32u, 3, KW_AFFINITY_ANY);
        if (kw_thread_join(&tr, 200) != KW_OK || faults != i + 1u)
            finish(0xE001);
        (void)kw_thread_sleep(2);
        resumed++;
    }
    finish(0);
}

int main(void)
{
    kw_kernel_init();
    (void)kw_thread_create(&tc, "other", other, NULL, sc, sizeof(sc), 7, KW_AFFINITY_ANY);
    (void)kw_arch_start_secondaries();
    kw_kernel_start();
    return 0;
}
