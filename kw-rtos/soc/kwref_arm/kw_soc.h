/* TEMPORARY template SoC of the Arm reference boards. There is no chip behind it: every address and number is a
 * PLACEHOLDER. Included as <kw_soc.h>, from assembly too: numbers have no suffix. kw/kw_arch.h describes the hooks.
 *
 * Every hook is a macro, so that the kw_soc.h of a derived SoC, which starts with #include <kwref_arm/kw_soc.h>, can
 * #undef it and define its own.
 * Arm 참조 보드의 임시 SoC 템플릿이다. 실제 칩이 없어 모든 주소와 번호가 임시 값이다. 어셈블리에서도 <kw_soc.h>로 포함하므로
 * 숫자에 접미사를 붙이지 않는다. 훅 설명은 kw/kw_arch.h에 있다. 파생 SoC의 kw_soc.h는 #include <kwref_arm/kw_soc.h>로
 * 시작한다. 여기서 #undef로 지우고 다시 정의할 수 있도록 모든 훅을 매크로로 둔다. */
#ifndef KW_SOC_KWREF_ARM_H
#define KW_SOC_KWREF_ARM_H

/* The block of the devicetree node labelled "ipi": a derived chip that moves it changes its soc.dtsi only.
 * devicetree에서 "ipi" 레이블이 붙은 노드의 블록이다. 파생 칩이 위치를 바꾸면 해당 soc.dtsi만 수정한다. */
#ifdef KW_DT_IPI_REG_BASE
#define KW_SOC_CTRL_BASE          KW_DT_IPI_REG_BASE
#else
#define KW_SOC_CTRL_BASE          0x4000b000    /* sets without a devicetree, which are only compiled: any number
                                                 * devicetree 없이 컴파일만 하는 구성에는 아무 수나 쓴다. */
#endif
/* TEMPORARY, all six: invented registers.
 * 여섯 개 모두 임시로 만든 가상 레지스터다. */
#define KW_SOC_CORE_ID_ADDR       (KW_SOC_CTRL_BASE + 0x00)     /* number of the reading core / 읽는 코어의 번호 */
#define KW_SOC_IPI_SET_ADDR       (KW_SOC_CTRL_BASE + 0x04)     /* write 1 << core: raise its IPI line
                                                                 * 1 << core를 쓰면 해당 코어의 IPI 라인을 올린다. */
#define KW_SOC_IPI_CLR_ADDR       (KW_SOC_CTRL_BASE + 0x08)     /* write 1 << core: clear it
                                                                 * 1 << core를 쓰면 해당 라인을 지운다. */
#define KW_SOC_CORE_RUN_ADDR      (KW_SOC_CTRL_BASE + 0x0C)     /* write 1 << core: release it from reset
                                                                 * 1 << core를 쓰면 해당 코어의 리셋을 해제한다. */
#define KW_SOC_SYNCLOCK_ADDR      (KW_SOC_CTRL_BASE + 0x10)     /* lock IP: register and behaviour unknown
                                                                 * 잠금 IP의 레지스터와 동작은 아직 모른다. */
#define KW_SOC_REMAP_ADDR         (KW_SOC_CTRL_BASE + 0x14)     /* address of the table to show at address 0
                                                                 * 주소 0에 표시할 테이블의 주소 */

/* The core-number register is read only in the reset code (kw_soc_asm.inc). C code takes the number from the stack pointer;
 * a chip with a known register undefines this and defines kw_soc_core_id().
 * 코어 번호 레지스터는 리셋 코드(kw_soc_asm.inc)에서만 읽는다. C 코드는 스택 포인터에서 번호를 얻는다. 레지스터를 아는 칩은 이
 * 정의를 지우고 kw_soc_core_id()를 정의한다. */
#define KW_SOC_CORE_ID_FROM_MSP   1
/* KW_SOC_HAS_GLOBAL_MONITOR, KW_SOC_HAS_MPU, KW_SOC_HAS_SHARED_COUNTER: not defined, because it is not known.
 * 지원 여부를 몰라 KW_SOC_HAS_GLOBAL_MONITOR, KW_SOC_HAS_MPU, KW_SOC_HAS_SHARED_COUNTER를 정의하지 않는다. */

/* Errata: 0 here, 1 in the kw_soc.h of the silicon revision that has it, or an expression that reads a word set by
 * kw_soc_early_init() when one image serves several revisions. Tested with if (), never #if.
 * 칩 결함은 여기서는 0, 결함이 있는 실리콘 리비전의 kw_soc.h에서는 1로 둔다. 이미지 하나로 여러 리비전을 지원하면
 * kw_soc_early_init()이 설정한 워드를 읽는 식을 쓴다. 항상 if ()로 검사하고 #if는 쓰지 않는다. */
#define KW_SOC_ERRATUM_IPI_CLEAR  0     /* revisions: r1. Invented: one write does not always clear an IPI */

#ifndef __ASSEMBLER__
#include <stdint.h>
#define KWREF_ARM_REG(addr) (*(volatile uint32_t *)(addr))

#define kw_soc_ipi_send(core) ((void)(KWREF_ARM_REG(KW_SOC_IPI_SET_ADDR) = 1u << (core)))
#define kw_soc_ipi_ack() do { \
        KWREF_ARM_REG(KW_SOC_IPI_CLR_ADDR) = 1u << kw_arch_core_id(); \
        if (KW_SOC_ERRATUM_IPI_CLEAR) \
            KWREF_ARM_REG(KW_SOC_IPI_CLR_ADDR) = 1u << kw_arch_core_id(); \
    } while (0)

#if KW_CFG_ATOMIC_BACKEND == KW_ATOMIC_SYNCLOCK
#if !KW_CFG_SYNCLOCK_STUB
#error "kwref_arm: the registers of the lock IP are unknown; KW_CFG_SYNCLOCK_STUB=1 builds a placeholder"
#endif
/* STUB: assumes that a read claims the free cell (non-zero) or fails (0) and that a write frees it.
 * 스텁이다. 읽으면 빈 셀을 획득하거나(0이 아닌 값) 실패하고(0), 쓰면 셀이 해제된다고 가정한다. */
#define kw_soc_synclock_try(cell, core)     ((void)(cell), (void)(core), KWREF_ARM_REG(KW_SOC_SYNCLOCK_ADDR) != 0u)
#define kw_soc_synclock_release(cell, core) ((void)(cell), (void)(core), (void)(KWREF_ARM_REG(KW_SOC_SYNCLOCK_ADDR) = 0u))
#endif
#endif /* !__ASSEMBLER__ / __ASSEMBLER__가 아닌 경우 */
#endif /* KW_SOC_KWREF_ARM_H / KW_SOC_KWREF_ARM_H 헤더 가드 */
