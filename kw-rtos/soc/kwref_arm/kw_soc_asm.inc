/* TEMPORARY: macros of the placeholder SoC for assembly, included as <kw_soc_asm.inc>. The only place where the
 * (invented) core-number register is read.
 * 임시 SoC의 어셈블리용 매크로다. <kw_soc_asm.inc>로 포함한다. 가상의 코어 번호 레지스터를 읽는 유일한 곳이다. */
/* \rd = number of the calling core. Changes \rd and \rtmp only, two low registers; needs no stack.
 * \rd에 호출 코어 번호를 넣는다. 하위 레지스터 두 개(\rd와 \rtmp)만 바꾸고 스택은 쓰지 않는다. */
    .macro kw_soc_core_id_asm rd, rtmp
    ldr   \rtmp, =KW_SOC_CORE_ID_ADDR
    ldr   \rd, [\rtmp, #0]
    .endm
