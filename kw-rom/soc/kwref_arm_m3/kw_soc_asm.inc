/* SoC "kwref_arm_m3", PLACEHOLDER reference chip: the two assembly macros that arch/arm/kw_arm_start.S uses.
 * No stack exists yet. */

/* soc_core_id_asm reg, tmp: number of the running core in \reg, 0 = the core that boots; \tmp is scratch.
 * One read of the first register of the system block, which gives every core its own number.
 * soc_core_id_asm reg, tmp는 실행 중인 코어 번호를 \reg에 넣는다. 0이 부트 코어이며 \tmp는 임시로 쓴다. 각 코어에 자신의
 * 번호를 알려 주는 시스템 블록의 첫 레지스터를 한 번 읽는다. */
    .macro soc_core_id_asm reg, tmp
    ldr   \reg, =KW_DT_COREID_REG
    ldr   \reg, [\reg]
    .endm

/* soc_ram_guard_asm: for a chip whose data RAM must be written before it is read (ECC, parity). r0 = core number
 * (kept), r1-r3 scratch. Core 0 then writes the shared block after a power-on and the other cores wait for that.
 * Empty: this RAM is taken to be readable as it is.
 * soc_ram_guard_asm은 데이터 RAM을 읽기 전에 써야 하는 칩(ECC, 패리티)용이다. r0의 코어 번호를 보존하고 r1-r3는 임시로 쓴다.
 * 그런 칩에서는 전원 투입 후 코어 0이 공유 블록을 쓰고 다른 코어가 기다린다. 여기서는 RAM을 그대로 읽을 수 있다고 보고 비워
 * 둔다. */
    .macro soc_ram_guard_asm
    .endm
