/* TEMPORARY template SoC of board ref_rv32. There is no chip behind it: a CLINT and a PLIC with their usual register
 * layout at invented places. Included as <kw_soc.h>, from assembly too: numbers have no suffix.
 * arch/riscv/include/kw_arch_cpu.h describes the hooks.
 *
 * Every hook is a macro, so that the kw_soc.h of a derived SoC, which starts with #include <kwref_rv32/kw_soc.h>, can
 * #undef it and define its own.
 * ref_rv32 보드의 임시 SoC 템플릿이다. 실제 칩이 없어 일반적인 레지스터 배치의 CLINT와 PLIC를 임의의 위치에 뒀다.
 * 어셈블리에서도 <kw_soc.h>로 포함하므로 숫자에 접미사를 붙이지 않는다. 훅 설명은 arch/riscv/include/kw_arch_cpu.h에 있다.
 * 파생 SoC의 kw_soc.h는 #include <kwref_rv32/kw_soc.h>로 시작한다. 여기서 #undef로 지우고 다시 정의할 수 있도록 모든 훅을
 * 매크로로 둔다. */
#ifndef KW_SOC_KWREF_RV32_H
#define KW_SOC_KWREF_RV32_H

/* The block of the devicetree node labelled "clint": a derived chip that moves it changes its soc.dtsi only.
 * devicetree에서 "clint" 레이블이 붙은 노드의 블록이다. 파생 칩이 위치를 바꾸면 해당 soc.dtsi만 수정한다. */
#ifdef KW_DT_CLINT_REG_BASE
#define KW_SOC_CLINT_BASE           KW_DT_CLINT_REG_BASE
#else
#define KW_SOC_CLINT_BASE           0x02000000  /* sets without a devicetree, which are only compiled: any number
                                                 * devicetree 없이 컴파일만 하는 구성에는 아무 수나 쓴다. */
#endif
#define KW_SOC_CLINT_MSIP_BASE      (KW_SOC_CLINT_BASE + 0x0000)
#define KW_SOC_CLINT_MTIMECMP_BASE  (KW_SOC_CLINT_BASE + 0x4000)
#define KW_SOC_CLINT_MTIME_ADDR     (KW_SOC_CLINT_BASE + 0xBFF8)
#define KW_SOC_MTIME_PER_TICK       1024        /* TEMPORARY: the counter would run at 1024 * KW_CFG_TICK_HZ
                                                 * 임시로 카운터가 1024 * KW_CFG_TICK_HZ에서 동작한다고 가정한다. */
#define KW_SOC_MTIME_TICK_SHIFT     10
#define KW_SOC_PLIC_BASE            0x0C000000  /* TEMPORARY: as the node "plic" of soc.dtsi
                                                 * soc.dtsi의 "plic" 노드와 같은 임시 설정이다. */
#define KW_SOC_MTVEC_ALIGN          64          /* TEMPORARY: a core that always indexes the table may need 256
                                                 * 항상 테이블을 인덱스로 조회하는 코어는 256이 필요할 수 있다. 임시 값이다. */
#define kw_soc_hart_index(core)     (core)      /* TEMPORARY / 임시 값 */
#define kw_soc_plic_context(core)   (core)      /* TEMPORARY / 임시 값 */

/* KW_SOC_HAS_GLOBAL_MONITOR: not defined, because RV32IMC has no atomic instructions.
 * RV32IMC에는 원자적 명령이 없어 KW_SOC_HAS_GLOBAL_MONITOR를 정의하지 않는다. */
#endif /* KW_SOC_KWREF_RV32_H / KW_SOC_KWREF_RV32_H 헤더 가드 */
