# RV32, machine mode. Nobody has assembled this port yet, and no instruction of it has run on a CPU: the C files have
# passed the front end of a compiler, the assembly text an interpreter (tests/emu/test_riscv.py). include/ is on the path
# of every set.
message(WARNING "arch/riscv has never been assembled, linked or run on a CPU: expect errors, and do not ship an image of it.")
# arch: what needs no kernel: reset code, trap table, handler stacks, delay. The table names the entry in arch_kernel.
kw_component(arch SOURCES kw_rv_reset.S kw_rv_boot.c)
# arch_kernel: the kernel port.
kw_component(arch_kernel SOURCES kw_rv_trap.S kw_rv_port.c kw_rv_plic.c kw_rv_fault.c)
