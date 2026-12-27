/* TEMPORARY: macros of the placeholder SoC for assembly, included as <kw_soc_asm.inc>.
 * 임시 SoC의 어셈블리용 매크로다. <kw_soc_asm.inc>로 포함한다. */
/* \rd = number of the calling core. Changes \rd and \rtmp only; needs no stack. TEMPORARY: takes the hart id for the number,
 * but a chip may number its harts with gaps.
 * \rd에 호출 코어 번호를 넣는다. \rd와 \rtmp만 바꾸고 스택은 쓰지 않는다. 임시로 hart ID를 번호로 쓴다. 칩에 따라 hart 번호가
 * 연속되지 않을 수 있다. */
    .macro kw_soc_core_id_asm rd, rtmp
    csrr  \rd, mhartid
    .endm
