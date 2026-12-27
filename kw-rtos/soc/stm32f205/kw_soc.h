/* ST STM32F205: one Cortex-M3. Included as <kw_soc.h>, from assembly too: numbers have no suffix. kw/kw_arch.h describes the
 * hooks; a chip with one core needs almost none. The registers are in soc.dtsi. */
#ifndef KW_SOC_STM32F205_H
#define KW_SOC_STM32F205_H

/* ST PM0056, 4.2: 8 regions. The stack guard checks at the start that there is one (kw_arm_mpu_init()). */
#define KW_SOC_HAS_MPU 1

#ifndef KW_DT_NUM_CPUS
/* A set without a devicetree is compiled only, and one of tests/build has 32 cores: hooks that this chip does not have. */
#define kw_soc_core_id()        0u
#define kw_soc_ipi_send(core)   ((void)(core))
#define kw_soc_ipi_ack()        ((void)0)
#endif

#endif /* KW_SOC_STM32F205_H */
