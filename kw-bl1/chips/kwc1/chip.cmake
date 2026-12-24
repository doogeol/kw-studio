# PLACEHOLDER reference chip: what the build has to know. The numbers are in chip.h.
set(KW_ARCH arm)                        # src/<arch>/start.S and bl1.ld
set(KW_CPU cortex-m0)                   # -mcpu of the compiler; belongs to KW_CHIP_CPU_KIND in chip.h
set(KW_EMMC_HOST dw)                    # src/emmc_<host>.c: dw or sdhci
set(KW_SPI ph)                          # src/<name>_spi.c, or "chip": one of KW_CHIP_SOURCES is the driver
set(KW_UART ph)                         # src/<name>_uart.c, or "chip"
set(KW_CHIP_SOURCES fixups.c clock.c)   # sources of this directory
