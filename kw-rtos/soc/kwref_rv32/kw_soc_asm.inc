/* TEMPORARY: macros of the placeholder SoC for assembly, included as <kw_soc_asm.inc>. */
/* \rd = number of the calling core. Changes \rd and \rtmp only; needs no stack. TEMPORARY: takes the hart id for the number,
 * but a chip may number its harts with gaps. */
    .macro kw_soc_core_id_asm rd, rtmp
    csrr  \rd, mhartid
    .endm
