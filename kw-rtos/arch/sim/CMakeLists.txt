# Host simulation. include/ is on the path of every set.
# arch: what needs no kernel: the simulated register bus, which is also interrupt controller, delay timer and DMA memory.
kw_component(arch SOURCES kw_sim_bus.c)
# arch_kernel: the kernel port. Every simulated core and thread is a pthread. A fault record is that of an ARMv7-M, and so is
# its text.
kw_component(arch_kernel SOURCES kw_arch_sim.c ../arm/kw_arm_fault_text.c INCLUDES .)
