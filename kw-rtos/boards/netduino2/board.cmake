# The board Netduino 2 with an STM32F205, as QEMU has it: machine netduino2. No placeholder: the numbers are those of ST's
# documents (soc/stm32f205/soc.dtsi). Never tried on the board itself: board_clock.c and doc/qemu.md say what QEMU cannot show.
set(KW_SOC          stm32f205)
set(KW_CPU_DEFAULT  cortex-m3)
set(KW_CPU_CHOICES  )
set(KW_BOARD_CONFIG ${KW_PROFILE_SMALL}
    KW_CFG_BOOT_VERSION=1
    KW_CFG_NUM_CORES=1
    KW_CFG_BOARD_CLOCK_INIT=1)
# Identity in the header of an image file (PLACEHOLDER); the version of a release comes with -DKW_CFG_BOOT_VERSION=N.
set(KW_BOARD_BOOT_BOARD_ID 0x0024)
# Left out. The loader puts modules behind the firmware in code RAM, and here that is flash: every firmware that loads one. And
# test programs that do not fit into 128 KB of RAM: budgets.conf.
set(KW_BOARD_SKIP_IMAGES modhost native_mod kern_malloc_list kern_malloc_tlsf
    kern_suite_kernel kern_suite_ipc kern_suite_sched kern_heap_list kern_heap_tlsf kern_ranges)
# kw run: the first USART is the terminal, Ctrl-C ends QEMU. Why not -nographic, and what semihosting is for: boards/qemu_m3.
set(KW_RUNNER_RUN "qemu-system-arm -M netduino2 -display none -monitor none -serial stdio -nic none -semihosting-config enable=on,target=native -kernel {elf}")
