# RV32, machine mode. See tests/emu/test_riscv.py for the reset and trap interpreter.
# RV32 머신 모드다. 리셋과 트랩 코드 해석기는 tests/emu/test_riscv.py에 있다.
message(WARNING "Experimental RISC-V port. The reference board has not been validated on hardware.")
# arch: what needs no kernel: reset code, trap table, handler stacks, delay. The table names the entry in arch_kernel.
# arch는 커널 없이 쓰는 리셋 코드, 트랩 테이블, 핸들러 스택, 지연을 제공한다. 테이블은 arch_kernel의 진입점을 지정한다.
kw_component(arch SOURCES kw_rv_reset.S kw_rv_boot.c)
# arch_kernel: the kernel port.
# arch_kernel은 커널 포트다.
kw_component(arch_kernel SOURCES kw_rv_trap.S kw_rv_port.c kw_rv_plic.c kw_rv_fault.c)
