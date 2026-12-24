/* Chip "kwcv", PLACEHOLDER test chip: the two assembly macros of the chip that src/riscv/start.S uses. No stack exists
 * yet. DRAFT, never assembled. */

/* chip_core_id_asm reg, tmp: number of the running hart in \reg, 0 = the hart that boots; \tmp is scratch. mhartid may
 * have gaps on a real chip: the macro then maps it to 0, 1, 2 ... */
    .macro chip_core_id_asm reg, tmp
    csrr  \reg, mhartid
    .endm

/* chip_ram_guard_asm: for a chip whose data RAM must be written before it is read (ECC, parity). a0 = hart number
 * (kept), t0-t2 scratch. Empty: this RAM is taken to be readable as it is. */
    .macro chip_ram_guard_asm
    .endm
