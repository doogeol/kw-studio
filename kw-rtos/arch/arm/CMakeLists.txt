# Cortex-M: ARMv6-M, ARMv7-M, ARMv7E-M. Every file tests the CPU and the configuration itself. include/ is on the path of
# every set.
# arch: what needs no kernel: reset code, vector table, handler stacks, delay. The table names handlers of arch_kernel.
# Cortex-M의 ARMv6-M, ARMv7-M, ARMv7E-M을 지원한다. 각 파일이 직접 CPU와 설정을 검사한다. 모든 빌드 세트의 검색 경로에 include/가
# 있다. arch는 커널 없이 쓰는 리셋 코드, 벡터 테이블, 핸들러 스택, 지연을 제공한다. 벡터 테이블은 arch_kernel의 핸들러를 지정한다.
kw_component(arch SOURCES kw_arm_reset.S kw_arm_vectors.S kw_arm_boot.c)
# arch_kernel: the kernel port.
# arch_kernel은 커널 포트다.
kw_component(arch_kernel
  SOURCES
    kw_arm_start.S kw_arm_v6m.S kw_arm_v7m.S
    kw_arm_port.c kw_arm_irq.c kw_arm_fault.c kw_arm_fault_text.c
  SOURCES_IF KW_CFG_MPU_STACK_GUARD kw_arm_mpu.c
  SOURCES_IF KW_CFG_ARM_CACHE       kw_arm_cache.c)
