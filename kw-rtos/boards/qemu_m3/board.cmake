# Arm's board V2M-MPS2 with a Cortex-M3 (application note AN385), which QEMU has as machine mps2-an385. No placeholder:
# the numbers of its chip are in Arm's documents (soc/mps2/soc.dtsi). One core.
# Cortex-M3가 하나인 Arm V2M-MPS2 보드다(애플리케이션 노트 AN385). QEMU에서는 mps2-an385 머신이다. 칩 수치는 Arm 문서에서
# 가져왔다(soc/mps2/soc.dtsi).
set(KW_SOC          mps2_an385)
set(KW_CPU_DEFAULT  cortex-m3)
set(KW_CPU_CHOICES  )
set(KW_BOARD_CONFIG ${KW_PROFILE_SMALL}
    KW_CFG_BOOT_VERSION=1
    KW_CFG_NUM_CORES=1)
# Identity in the header of an image file (PLACEHOLDER); the version of a release comes with -DKW_CFG_BOOT_VERSION=N.
# 이미지 파일 헤더의 식별 정보(PLACEHOLDER)다. 릴리스 버전은 -DKW_CFG_BOOT_VERSION=N으로 지정한다.
set(KW_BOARD_BOOT_BOARD_ID 0x0021)
# kw run: the first UART is the terminal, Ctrl-C ends QEMU. Not -nographic: it takes the byte 0x01 (Ctrl-A) out of the input,
# and a module file for insmod has such bytes. Semihosting is for the test firmware (tests/target/test_host.h),
# which prints and ends with it.
# kw run은 첫 UART를 터미널로 쓰고 Ctrl-C로 QEMU를 끝낸다. -nographic은 입력에서 0x01(Ctrl-A)을 빼는데 insmod용 모듈 파일에도 이
# 바이트가 있어 쓰지 않는다. 세미호스팅은 테스트 펌웨어(tests/target/test_host.h)가 출력하고 종료할 때 쓴다.
set(KW_RUNNER_RUN "qemu-system-arm -M mps2-an385 -display none -monitor none -serial stdio -nic none -semihosting-config enable=on,target=native -kernel {elf}")
