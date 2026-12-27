# The board Netduino 2 with an STM32F205, as QEMU has it: machine netduino2. No placeholder: the numbers are those of ST's
# documents (soc/stm32f205/soc.dtsi). Never tried on the board itself: board_clock.c and doc/qemu.md say what QEMU cannot show.
# STM32F205를 탑재한 Netduino 2 보드로, QEMU의 netduino2 머신에 해당한다. 임시 값 없이 ST 문서의 수치를
# 썼다(soc/stm32f205/soc.dtsi). 실제 보드에서는 시험해 본 적이 없다. QEMU에서 확인할 수 없는 내용은 board_clock.c와 doc/qemu.md에
# 설명돼 있다.
set(KW_SOC          stm32f205)
set(KW_CPU_DEFAULT  cortex-m3)
set(KW_CPU_CHOICES  )
set(KW_BOARD_CONFIG ${KW_PROFILE_SMALL}
    KW_CFG_BOOT_VERSION=1
    KW_CFG_NUM_CORES=1
    KW_CFG_BOARD_CLOCK_INIT=1)
# Identity in the header of an image file (PLACEHOLDER); the version of a release comes with -DKW_CFG_BOOT_VERSION=N.
# 이미지 파일 헤더의 식별 정보(PLACEHOLDER)다. 릴리스 버전은 -DKW_CFG_BOOT_VERSION=N으로 지정한다.
set(KW_BOARD_BOOT_BOARD_ID 0x0024)
# Left out. The loader puts modules behind the firmware in code RAM, and here that is flash: every firmware that loads one. And
# test programs that do not fit into 128 KB of RAM: budgets.conf.
# 로더는 code RAM에서 펌웨어 뒤에 모듈을 배치한다. 여기서는 code RAM이 플래시이므로 모듈을 로드하는 펌웨어를 모두 제외한다. RAM
# 128 KB에 들어가지 않는 테스트 프로그램도 제외한다(budgets.conf).
set(KW_BOARD_SKIP_IMAGES modhost native_mod kern_malloc_list kern_malloc_tlsf
    kern_suite_kernel kern_suite_ipc kern_suite_sched kern_heap_list kern_heap_tlsf kern_ranges)
# kw run: the first USART is the terminal, Ctrl-C ends QEMU. Why not -nographic, and what semihosting is for: boards/qemu_m3.
# kw run은 첫 번째 USART를 터미널로 쓰고 Ctrl-C로 QEMU를 종료한다. -nographic을 쓰지 않는 이유와 세미호스팅의 용도는
# boards/qemu_m3에 설명돼 있다.
set(KW_RUNNER_RUN "qemu-system-arm -M netduino2 -display none -monitor none -serial stdio -nic none -semihosting-config enable=on,target=native -kernel {elf}")
