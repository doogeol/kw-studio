/* Stack guard: a thread recurses until a push meets the guard. It is reported as a stack overflow and removed, five times
 * with five alignments of the stack, and the rest goes on. FRAME_WORDS: words that a call leaves unwritten. The compiler adds one
 * where the stack would not stay aligned to 8 bytes, and with 8 words the known limit of such a guard is reached: the stack
 * pointer can stand at the lower end of its 32 bytes when the first write meets them. The overflow is still found, but the CPU
 * has saved its registers below the guard, which is what `saved` counts. With 7 that depends on where the linker puts the
 * stack; ROOM words below it take the registers. Runner: run_guard.py.
 * 스레드가 push로 가드에 닿을 때까지 재귀 호출한다. 스택 정렬 5가지로 5번 시험해 스택 오버플로로 보고되고 해당 스레드만
 * 제거되는지 확인한다. FRAME_WORDS는 호출에서 쓰지 않고 남겨 두는 워드 수다. 스택의 8바이트 정렬이 깨질 때는 컴파일러가 한
 * 워드를 추가한다. 8워드에서는 이 가드 방식의 알려진 한계에 도달한다. 첫 쓰기가 32바이트 가드에 닿을 때 스택 포인터는 이미
 * 가드 아래쪽 끝에 있을 수 있다. 오버플로는 감지되지만 CPU가 가드 아래에 레지스터를 저장한 횟수를 `saved`로 센다. 7워드에서는
 * 링커가 스택을 어디에 놓는지에 따라 달라진다. 스택 아래 ROOM워드에 레지스터가 들어간다. 실행기는 run_guard.py다. */
#include "test_image.h"
#include <kw/kw_fault.h>

/* The runner reads these.
 * 실행기가 이 값들을 읽는다. */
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
    saved += f->frame_valid;                    /* no: the registers would lie in the guard
                                                 * 아니면 레지스터가 가드 안에 놓인다 */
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
