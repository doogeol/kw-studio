# Cortex-M. include/ is on the path of every set.
# arch: what needs no kernel: reset code and vector table. ARMv7-M only until step F4.
kw_component(arch SOURCES kw_arm_start.c)
# arch_kernel: the kernel port, ARMv7-M (Cortex-M3; M4 and M7 without FPU context).
kw_component(arch_kernel SOURCES kw_arm_port.c KINDS firmware host)
