# Host simulation. include/ is on the path of every set.
# arch: what needs no kernel: the simulated register bus, which is also interrupt controller, delay timer and DMA memory.
# 호스트 시뮬레이션이다. 모든 빌드 세트의 검색 경로에 include/가 있다. arch는 커널 없이 쓸 수 있는 모의 레지스터 버스이며 인터럽트
# 컨트롤러, 지연 타이머, DMA 메모리 역할도 한다.
kw_component(arch SOURCES kw_sim_bus.c)
# arch_kernel: the kernel port. Every simulated core and thread is a pthread. A fault record is that of an ARMv7-M, and so is
# its text.
# arch_kernel은 커널 포트다. 모의 코어와 스레드 하나마다 pthread 하나를 쓴다. 폴트 기록과 그 텍스트는 ARMv7-M 형식이다.
kw_component(arch_kernel SOURCES kw_arch_sim.c ../arm/kw_arm_fault_text.c INCLUDES .)
