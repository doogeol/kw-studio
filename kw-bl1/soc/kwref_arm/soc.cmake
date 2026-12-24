# PLACEHOLDER reference chip: what the build has to know before it compiles anything. The numbers are in soc.dtsi.
set(KW_ARCH arm)                        # arch/<arch>/
set(KW_CPU cortex-m0)                   # -mcpu of the compiler; the cpu node of soc.dtsi has to name the same one
set(KW_SOC_SOURCES fixups.c)            # sources of this directory
