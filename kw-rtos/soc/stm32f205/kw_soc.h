/* ST STM32F205: one Cortex-M3. Included as <kw_soc.h>, from assembly too: numbers have no suffix. kw/kw_arch.h describes the
 * hooks; a chip with one core needs almost none. The registers are in soc.dtsi.
 * ST STM32F205에는 Cortex-M3가 하나 있다. 어셈블리에서도 <kw_soc.h>로 포함하므로 숫자에 접미사를 붙이지 않는다. 훅은
 * kw/kw_arch.h에 설명돼 있다. 코어가 하나인 칩에는 훅이 거의 필요 없다. 레지스터는 soc.dtsi에 있다. */
#ifndef KW_SOC_STM32F205_H
#define KW_SOC_STM32F205_H

/* ST PM0056, 4.2: 8 regions. The stack guard checks at the start that there is one (kw_arm_mpu_init()).
 * ST PM0056 4.2절에 따르면 MPU 영역은 8개다. 스택 가드는 시작할 때 MPU가 있는지 확인한다(kw_arm_mpu_init()). */
#define KW_SOC_HAS_MPU 1

#ifndef KW_DT_NUM_CPUS
/* A set without a devicetree is compiled only, and one of tests/build has 32 cores: hooks that this chip does not have.
 * devicetree가 없는 구성은 컴파일만 한다. tests/build 중 하나는 코어가 32개여서 이 칩에 없는 훅이 필요하다. */
#define kw_soc_core_id()        0u
#define kw_soc_ipi_send(core)   ((void)(core))
#define kw_soc_ipi_ack()        ((void)0)
#endif

#endif /* KW_SOC_STM32F205_H */
