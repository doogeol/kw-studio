# RV32, machine mode. Nobody has assembled this port yet, and no instruction of it has run on a CPU: the C files have
# passed the front end of a compiler, the assembly text an interpreter (tests/emu/test_riscv.py). include/ is on the path
# of every set.
# RV32 머신 모드다. 아직 이 포트를 어셈블한 적도 CPU에서 명령을 실행한 적도 없다. C 파일은 컴파일러 프런트엔드 검사를, 어셈블리
# 텍스트는 인터프리터 검사(tests/emu/test_riscv.py)를 통과했다. 모든 빌드 세트의 검색 경로에 include/가 있다.
message(WARNING "arch/riscv has never been assembled, linked or run on a CPU: expect errors, and do not ship an image of it.")
# arch: what needs no kernel: reset code, trap table, handler stacks, delay. The table names the entry in arch_kernel.
# arch는 커널 없이 쓰는 리셋 코드, 트랩 테이블, 핸들러 스택, 지연을 제공한다. 테이블은 arch_kernel의 진입점을 지정한다.
kw_component(arch SOURCES kw_rv_reset.S kw_rv_boot.c)
# arch_kernel: the kernel port.
# arch_kernel은 커널 포트다.
kw_component(arch_kernel SOURCES kw_rv_trap.S kw_rv_port.c kw_rv_plic.c kw_rv_fault.c)
