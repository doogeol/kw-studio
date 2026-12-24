# Cortex-M: ARMv6-M, ARMv7-M, ARMv7E-M. Every file tests the CPU and the configuration itself. include/ is on the path of
# every set.
# arch: what needs no kernel: reset code, vector table, handler stacks, delay. The table names handlers of arch_kernel.
kw_component(arch SOURCES kw_arm_reset.S kw_arm_vectors.S kw_arm_boot.c)
# arch_kernel: the kernel port.
kw_component(arch_kernel
  SOURCES
    kw_arm_start.S kw_arm_v6m.S kw_arm_v7m.S
    kw_arm_port.c kw_arm_irq.c kw_arm_fault.c kw_arm_fault_text.c
  SOURCES_IF KW_CFG_MPU_STACK_GUARD kw_arm_mpu.c
  SOURCES_IF KW_CFG_ARM_CACHE       kw_arm_cache.c)
