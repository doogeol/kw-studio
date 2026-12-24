# Chip "kwc1", PLACEHOLDER reference chip: what the build must know before it compiles anything. The rest is in chip.h.
set(KW_ARCH arm)            # directory of the start code and the linker script: arm, riscv
set(KW_CPU cortex-m0)       # -mcpu of the compiler
set(KW_EMMC_HOST dw)        # driver of the eMMC host: dw = Synopsys DW MSHC, sdhci = Synopsys DWC_mshc
set(KW_CHIP_BASE "")        # the chip this one is derived from, empty = none
