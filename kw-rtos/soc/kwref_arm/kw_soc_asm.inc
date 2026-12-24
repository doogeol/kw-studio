/* TEMPORARY: macros of the placeholder SoC for assembly, included as <kw_soc_asm.inc>. The only place where the
 * (invented) core-number register is read. */
/* \rd = number of the calling core. Changes \rd and \rtmp only, two low registers; needs no stack. */
    .macro kw_soc_core_id_asm rd, rtmp
    ldr   \rtmp, =KW_SOC_CORE_ID_ADDR
    ldr   \rd, [\rtmp, #0]
    .endm
