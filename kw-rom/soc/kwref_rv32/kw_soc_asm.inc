/* SoC "kwref_rv32", PLACEHOLDER test chip: the two assembly macros of the SoC that arch/riscv/kw_rv_start.S uses. No stack exists
 * yet. DRAFT, never assembled. */

/* soc_core_id_asm reg, tmp: number of the running hart in \reg, 0 = the hart that boots; \tmp is scratch. mhartid may
 * have gaps on a real chip: the macro then maps it to 0, 1, 2 ...
 * soc_core_id_asm reg, tmp는 현재 hart 번호를 \reg에 넣는다. 0이 부트 hart이며 \tmp는 임시로 쓴다. 실제 칩의 mhartid에 빈
 * 번호가 있으면 매크로가 0, 1, 2 ...로 매핑한다. */
    .macro soc_core_id_asm reg, tmp
    csrr  \reg, mhartid
    .endm

/* soc_ram_guard_asm: for a chip whose data RAM must be written before it is read (ECC, parity). a0 = hart number
 * (kept), t0-t2 scratch. Empty: this RAM is taken to be readable as it is.
 * soc_ram_guard_asm은 데이터 RAM을 읽기 전에 써야 하는 칩(ECC, 패리티)용이다. a0의 hart 번호를 보존하고 t0-t2는 임시로 쓴다.
 * 여기서는 RAM을 그대로 읽을 수 있다고 보고 비워 둔다. */
    .macro soc_ram_guard_asm
    .endm
