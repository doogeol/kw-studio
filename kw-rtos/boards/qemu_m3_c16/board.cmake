# The 16 Cortex-M3 cores of emu_m3_c16 on QEMU instead of scripts/kwemu: machine kw-emu-m3, which a patch adds to QEMU
# (third_party/qemu-kw-emu-m3, doc/qemu-smp.md). The board selects the runner and IRQ routing.
# emu_m3_c16의 Cortex-M3 코어 16개를 scripts/kwemu 대신 QEMU에서 실행한다. 머신 kw-emu-m3은 패치로 QEMU에 추가한다
# (third_party/qemu-kw-emu-m3, doc/qemu-smp.md). 보드에서 실행기와 IRQ 배정을 선택한다.
set(KW_BOARD_BASE   emu_m3_c16)
# Every core is a thread of the host, and its first instruction comes when the host has time for it: core 0 waits longer for
# an answer than on a chip. The count is of looks, not of time; a core that answers costs nothing more.
# 코어마다 호스트 스레드 하나이고 호스트가 시간을 내줘야 첫 명령을 실행한다. 그래서 코어 0은 실제 칩보다 오래 응답을 기다린다.
# 값은 시간이 아니라 확인 횟수다. 응답하는 코어에는 추가 비용이 없다.
set(KW_BOARD_CONFIG KW_CFG_SMP_START_POLLS=100000000 KW_CFG_IRQ_AFFINITY=1)
set(KW_BOARD_BOOT_BOARD_ID 0x0025)
# kw run: the console is the terminal, Ctrl-C ends QEMU; an exit code of the firmware becomes the exit status.
# kw run은 콘솔을 터미널에 연결하고 Ctrl-C로 QEMU를 끝낸다. 펌웨어의 종료 코드가 종료 상태가 된다.
set(KW_RUNNER_RUN "{python} -B {root}/tests/emu/qemu/run_qemu_smp.py {elf}")
