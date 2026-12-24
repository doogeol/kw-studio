# Arm's board V2M-MPS2 with a Cortex-M3 (application note AN385), which QEMU has as machine mps2-an385. No placeholder:
# the numbers of its chip are in Arm's documents (soc/mps2/soc.dtsi). One core.
set(KW_SOC          mps2_an385)
set(KW_CPU_DEFAULT  cortex-m3)
set(KW_CPU_CHOICES  )
set(KW_BOARD_CONFIG ${KW_PROFILE_SMALL}
    KW_CFG_BOOT_VERSION=1
    KW_CFG_NUM_CORES=1)
# modhost is built for ref_m3 and the boards derived from it only, until step F6 gives it the image format of the others.
set(KW_BOARD_SKIP_IMAGES modhost)
# Identity in the header of an image file (PLACEHOLDER); the version of a release comes with -DKW_CFG_BOOT_VERSION=N.
set(KW_BOARD_BOOT_BOARD_ID 0x0021)
# kw run: the first UART is the terminal, Ctrl-A X ends QEMU. Semihosting is for the test firmware (tests/target/test_host.h),
# which prints and ends with it.
set(KW_RUNNER_RUN "qemu-system-arm -M mps2-an385 -nographic -nic none -semihosting-config enable=on,target=native -kernel {elf}")
