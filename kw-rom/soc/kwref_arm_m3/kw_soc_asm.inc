/* SoC "kwref_arm_m3", PLACEHOLDER reference chip: the two assembly macros that arch/arm/kw_arm_start.S uses.
 * No stack exists yet. */

/* soc_core_id_asm reg, tmp: number of the running core in \reg, 0 = the core that boots; \tmp is scratch.
 * One read of the first register of the system block, which gives every core its own number. */
    .macro soc_core_id_asm reg, tmp
    ldr   \reg, =KW_DT_COREID_REG
    ldr   \reg, [\reg]
    .endm

/* soc_ram_guard_asm: for a chip whose data RAM must be written before it is read (ECC, parity). r0 = core number
 * (kept), r1-r3 scratch. Core 0 then writes the shared block after a power-on and the other cores wait for that.
 * Empty: this RAM is taken to be readable as it is. */
    .macro soc_ram_guard_asm
    .endm
