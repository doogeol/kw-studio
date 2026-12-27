/* kw-rtos, Cortex-M: collects the fault record and removes a killed thread. See kw/kw_fault.h.
 * kw-rtos Cortex-M에서 폴트 기록을 수집하고 강제 종료된 스레드를 제거한다. kw/kw_fault.h를 참고한다. */
#include "kw_internal.h"
#include <kw/kw_fault.h>
#include "kw_arm_scs.h"

static void parked(void)                /* where a killed thread is sent until PendSV removes it
                                         * PendSV가 제거할 때까지 강제 종료된 스레드를 보내는 곳이다. */
{
    for (;;) { }
}

void PendSV_Handler(void);
extern const char kw_arm_switch_saved[];

/* Did the switch handler fault while it saved the registers of the thread behind the frame of the CPU? Then the stack of
 * the thread ends there (stack guard, or no memory below it), and it is the thread that has to go: PendSV is the least
 * urgent exception, so nothing but thread code lies under it.
 * 문맥 전환 핸들러가 CPU 프레임 뒤에 스레드 레지스터를 저장하다 폴트가 났는지 확인한다. 이 경우 스택 가드가 있거나 그 아래에
 * 메모리가 없어 스레드 스택이 거기서 끝나므로 해당 스레드를 제거해야 한다. PendSV는 우선순위가 가장 낮은 예외이므로 그
 * 아래에는 스레드 코드만 있다. */
static int in_switch_save(uint32_t pc)
{
    return pc >= ((uint32_t)(uintptr_t)PendSV_Handler & ~1u) && pc < (uint32_t)(uintptr_t)kw_arm_switch_saved;
}

#if KW_ARM_V6M
/* ARMv6-M does not say whether stacking failed: is the frame where a frame can be?
 * ARMv6-M은 스태킹 실패 여부를 알려 주지 않으므로 프레임이 놓일 수 있는 위치인지 확인한다. */
static int frame_in(const uint32_t *frame, const kw_thread_t *t, uint32_t core, int on_psp)
{
    uintptr_t f = (uintptr_t)frame, lo = (uintptr_t)kw_arch_hstack[core], hi = lo + KW_CFG_HANDLER_STACK_SIZE;

    if (on_psp) {                       /* a thread or idle; boot code and handlers use MSP
                                         * 스레드 또는 유휴 상태다. 부팅 코드와 핸들러는 MSP를 쓴다. */
        lo = (uintptr_t)(t->stack_base ? t->stack_base : kw_arm_istack[core]);
        hi = lo + (t->stack_base ? t->stack_size : KW_CFG_IDLE_STACK_SIZE + KW_IDLE_STACK_LOG);
#if KW_CFG_MPU_STACK_GUARD
        lo = ((lo + 35u) & ~(uintptr_t)31u) + 32u;      /* nothing was written into the guard block
                                                         * 가드 블록에 아무것도 쓰지 않았다. */
#endif
    }
    return !(f & 3u) && f >= lo && f + 32u <= hi;
}
#endif

/* From the fault entries. `frame`: r0-r3, r12, lr, pc, xpsr as stacked. Returns the EXC_RETURN with
 * which the handler is left. No kw_atomic_* before kw_fault_handle() has found the fault recoverable.
 * 폴트 진입 코드에서 호출한다. `frame`은 스택에 저장된 r0-r3, r12, lr, pc, xpsr다. 핸들러를 빠져나갈 때 쓸 EXC_RETURN을
 * 반환한다. kw_fault_handle()이 복구 가능한 폴트로 판단할 때까지 kw_atomic_*를 쓰지 않는다. */
KW_USED uint32_t kw_arm_fault(uint32_t *frame, uint32_t exc_return)
{
    kw_fault_info_t f;
    uint32_t core = kw_arch_core_id(), mask, ipsr, i, below = 32u;
    uint32_t *entry = NULL, entry_return = exc_return;  /* of the switch handler, if it could not save the thread
                                                         * 스레드를 저장하지 못한 경우 전환 핸들러의 값이다. */
    kw_thread_t *t = kw_cpu_current(kw_cpu_ptr(core));

    if (!(exc_return & 8u) && in_switch_save(frame[6])) {
        entry = frame;                  /* the record is that of the thread: where it stood when the switch came
                                         * 기록 대상은 스레드다. 전환이 일어났을 때의 위치를 기록한다. */
        exc_return = entry[5];
        __asm volatile("mrs %0, psp" : "=r"(frame));
    }

    for (i = 0; i < sizeof(f); i++)
        ((volatile uint8_t *)&f)[i] = 0;
    __asm volatile("mrs %0, ipsr" : "=r"(ipsr));
    __asm volatile("mrs %0, primask" : "=r"(mask));     /* handlers do not change it: state at the fault
                                                         * 핸들러가 바꾸지 않으므로 폴트 당시 상태다. */
#if !KW_ARM_V6M
    /* Both, whichever the kernel uses: either one keeps the switch back that removes the thread.
     * 커널이 어느 것을 쓰든 둘 다 확인한다. 어느 쪽이든 스레드를 제거할 전환을 막는다. */
    __asm volatile("mrs %0, basepri" : "=r"(i));
    mask |= i;
#endif
    f.vector = (uint8_t)ipsr;
    f.core = (uint8_t)core;
    f.thread = t;
    f.exc_return = exc_return;
    f.from_thread = (exc_return & 8u) != 0;
#if KW_ARM_V6M
    f.frame_valid = (uint8_t)frame_in(frame, t, core, (exc_return & 4u) != 0);
#else
    f.cfsr = SCB_CFSR;
    f.hfsr = SCB_HFSR;
    f.mmfar = SCB_MMFAR;
    f.bfar = SCB_BFAR;
    f.frame_valid = !(f.cfsr & ((1u << 4) | (1u << 12)));   /* MSTKERR, STKERR: the push itself failed
                                                             * MSTKERR, STKERR는 push 자체가 실패한 경우다. */
#if KW_CFG_FPU
    if (!(exc_return & 0x10u))
        below = 104u;                   /* s0-s15, fpscr and a pad word above the 8 words
                                         * 8워드 위에 s0-s15, fpscr, 패딩 워드 하나가 있다. */
    if (!f.frame_valid)
        SCB_FPCCR &= ~1u;               /* LSPACT: no lazy save into a frame that is not there, whatever the hook does
                                         * LSPACT를 지워 훅이 무엇을 하든 존재하지 않는 프레임에 지연 저장하지 않게 한다. */
#endif
#endif
    f.sp = (uint32_t)(uintptr_t)frame + below;
    if (f.frame_valid) {
        for (i = 0; i < 8; i++)
            (&f.r0)[i] = frame[i];      /* r0 r1 r2 r3 r12 lr pc xpsr / 레지스터 순서는 r0 r1 r2 r3 r12 lr pc xpsr다. */
        f.sp += (frame[7] >> 9) & 1u ? 4u : 0u;     /* the pad word of an 8-byte aligned frame
                                                     * 8바이트 정렬 프레임의 패딩 워드다. */
    }
    if (entry) {                        /* what the switch needed: below the end of the stack
                                         * 문맥 전환에 필요한 공간이 스택 끝보다 아래에 있다. */
        f.sp = (uint32_t)(uintptr_t)frame - 32u;
#if KW_CFG_FPU
        f.sp -= exc_return & 0x10u ? 4u : 68u;
#endif
    }

    if (kw_fault_handle(&f, mask != 0 || ipsr < 3u) == KW_FAULT_KILL_THREAD) {
        /* The dead thread returns into parked() on a fresh frame at the top of its own stack. The
         * pended switch removes it at once, or after a few turns of the loop: the architecture
         * allows, but does not promise, that PendSV is chained before any thread instruction.
         * 종료된 스레드는 자기 스택 맨 위에 새 프레임을 만들고 parked()로 복귀한다. 대기 중인 전환이 즉시 또는 루프 몇 번 뒤에
         * 스레드를 제거한다. 아키텍처는 스레드 명령을 하나도 실행하기 전에 PendSV로 이어질 수 있게 하지만 이를 보장하지는
         * 않는다. */
        uint32_t *park = (uint32_t *)(((uintptr_t)t->stack_base + t->stack_size) & ~(uintptr_t)7u) - 8;
        for (i = 0; i < 6; i++)
            park[i] = 0;
        park[6] = (uint32_t)(uintptr_t)parked & ~1u;
        park[7] = 0x01000000u;          /* xpsr: Thumb / xpsr은 Thumb 상태다. */
        __asm volatile("msr psp, %0" : : "r"(park) : "memory");
#if !KW_ARM_V6M
        SCB_CFSR = f.cfsr;              /* write one to clear / 1을 써서 지운다. */
        SCB_HFSR = f.hfsr;
#endif
        (void)kw_thread_abort(t);       /* DEAD; pends the switch on this core / DEAD로 바꾸고 이 코어에 전환을 요청한다. */
        if (entry) {                    /* the switch handler starts again, with the fresh frame
                                         * 새 프레임으로 전환 핸들러를 다시 시작한다. */
            entry[5] = 0xFFFFFFFDu;
            entry[6] = (uint32_t)(uintptr_t)PendSV_Handler & ~1u;
            entry[7] &= ~0x0600FC00u;   /* not in the middle of an IT block or of a store of several registers
                                         * IT 블록이나 다중 레지스터 저장 도중이 아니다. */
            return entry_return;        /* an open lazy save is that of `entry` itself
                                         * 아직 끝나지 않은 지연 저장은 `entry` 자체의 것이다. */
        }
#if KW_CFG_FPU
        SCB_FPCCR &= ~1u;               /* LSPACT: no lazy save into the dead frame */
#endif
        return 0xFFFFFFFDu;             /* thread mode, PSP, frame without FP registers
                                         * 스레드 모드, PSP, FP 레지스터 없는 프레임 */
    }
    kw_fatal_hook(4, f.thread);
    for (;;) { }
}
