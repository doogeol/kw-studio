# SoC "kwref_arm", PLACEHOLDER reference chip: what the build must know before it compiles anything. The rest is in soc.dtsi.
set(KW_ARCH arm)            # directory below arch/ with the start code and the linker script
set(KW_CPU cortex-m0)       # -mcpu of the compiler; soc.dtsi names the same CPU
