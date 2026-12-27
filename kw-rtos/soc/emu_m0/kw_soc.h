/* The chip that scripts/kwemu simulates: Cortex-M0 cores with an NVIC and the devices of scripts/kwemu/devices.py. Included
 * as <kw_soc.h>, from assembly too: numbers have no suffix. kw/kw_arch.h describes the hooks.
 *
 * Every hook is a macro, so that the kw_soc.h of a derived chip, which starts with #include <emu_m0/kw_soc.h>, can
 * #undef it and define its own.
 * scripts/kwemu가 시뮬레이션하는 칩이다. NVIC가 있는 Cortex-M0 코어와 scripts/kwemu/devices.py의 장치들로 구성한다.
 * 어셈블리에서도 <kw_soc.h>로 포함하므로 숫자에 접미사를 붙이지 않는다. 훅은 kw/kw_arch.h에 설명했다. 파생 칩의 kw_soc.h는
 * #include <emu_m0/kw_soc.h>로 시작한다. 여기서 #undef로 지우고 다시 정의할 수 있도록 모든 훅을 매크로로 둔다. */
#ifndef KW_SOC_EMU_M0_H
#define KW_SOC_EMU_M0_H

#define KW_SOC_CONSOLE_ADDR    0x40000000   /* +0 write a character, +4 write the exit code; more: drivers/serial/kw_emu_console.h
                                             * +0에 문자를 쓰고 +4에 종료 코드를 쓴다. 자세한 내용은
                                             * drivers/serial/kw_emu_console.h를 본다. */
/* The block of the devicetree node labelled "ipi". Sets without a devicetree have no such fact.
 * devicetree에서 "ipi" 레이블이 붙은 노드의 블록이다. devicetree가 없는 구성에는 이 정보가 없다. */
#ifdef KW_DT_IPI_REG_BASE
#define KW_SOC_SMP_BASE        KW_DT_IPI_REG_BASE
#else
#define KW_SOC_SMP_BASE        0x40001000
#endif
#define KW_SOC_CORE_ID_ADDR    (KW_SOC_SMP_BASE + 0x00)     /* number of the reading core / 읽는 코어의 번호 */
#define KW_SOC_NUM_CORES_ADDR  (KW_SOC_SMP_BASE + 0x04)     /* cores of the machine / 머신의 코어 수 */
#define KW_SOC_IPI_SET_ADDR    (KW_SOC_SMP_BASE + 0x08)     /* write 1 << core: pend the line of the node there
                                                             * 1 << core를 쓰면 해당 코어에서 이 노드의 인터럽트 라인을 대기
                                                             * 상태로 만든다. */
#define KW_SOC_IPI_ACK_ADDR    (KW_SOC_SMP_BASE + 0x0C)     /* write 1 << core: takes the request back; see below
                                                             * 1 << core를 쓰면 요청을 취소한다. 아래를 본다. */
#define KW_SOC_SYNCLOCK_ADDR   0x40002000   /* lock cell: a read claims it (1) or fails (0), a write frees it. Only the
                                             * runners of tests/emu/kernel attach it
                                             * 잠금 셀은 읽어서 획득하거나(1) 실패하고(0), 쓰면 해제된다. tests/emu/kernel
                                             * 실행기만 연결한다. */

/* The clock that all cores share, for the tickless mode, or the tick for KW_CFG_TICK_FROM_SYSTIMER: timer0 of soc.dtsi. An
 * image that uses it needs /chosen/kw,system-timer.
 * 모든 코어가 공유하는 soc.dtsi의 timer0이다. 틱리스 모드의 시계로 쓰거나 KW_CFG_TICK_FROM_SYSTIMER의 틱을 제공한다. 사용하는
 * 이미지에는 /chosen/kw,system-timer가 필요하다. */
#define KW_SOC_HAS_SHARED_COUNTER 1

#ifndef __ASSEMBLER__
#include <stdint.h>
#include <kw/systimer.h>
#define kw_soc_clock_start()                kw_systimer_start()
#define kw_soc_clock_ticks()                kw_systimer_ticks()
#define kw_soc_alarm_set(tick)              kw_systimer_alarm_set(tick)

#define EMU_M0_REG(addr) (*(volatile uint32_t *)(addr))

#define kw_soc_core_id()                    EMU_M0_REG(KW_SOC_CORE_ID_ADDR)
#define kw_soc_ipi_send(core)               ((void)(EMU_M0_REG(KW_SOC_IPI_SET_ADDR) = 1u << (core)))
#ifdef KW_SOC_EMU_IPI_ACK       /* only for test images: a chip that keeps the request until the handler takes it back
                                 * 테스트 이미지 전용이다. 핸들러가 해제할 때까지 칩이 요청을 유지한다. */
#define kw_soc_ipi_ack()                    ((void)(EMU_M0_REG(KW_SOC_IPI_ACK_ADDR) = 1u << kw_soc_core_id()))
#else
#define kw_soc_ipi_ack()                    ((void)0)       /* the pending bit of the NVIC clears itself
                                                             * NVIC의 대기 비트는 자동으로 지워진다. */
#endif
#define kw_soc_synclock_try(cell, core)     ((void)(cell), (void)(core), EMU_M0_REG(KW_SOC_SYNCLOCK_ADDR) != 0u)
#define kw_soc_synclock_release(cell, core) ((void)(cell), (void)(core), (void)(EMU_M0_REG(KW_SOC_SYNCLOCK_ADDR) = 0u))
#endif
#endif /* KW_SOC_EMU_M0_H / KW_SOC_EMU_M0_H 헤더 가드 */
