/* Arm V2M-MPS2 with one Cortex-M core. Included as <kw_soc.h>, from assembly too: numbers have no suffix. kw/kw_arch.h
 * describes the hooks; a chip with one core needs almost none. The registers are in soc.dtsi. */
#ifndef KW_SOC_MPS2_H
#define KW_SOC_MPS2_H

/* AN500 8: the Cortex-M7 has an MPU with 16 regions. AN385 and AN386 do not mention theirs; the stack guard checks at the
 * start that there is one (kw_arm_mpu_init()). QEMU has 8 regions on the Cortex-M3 and M4. */
#define KW_SOC_HAS_MPU 1

#ifndef KW_DT_NUM_CPUS
/* A set without a devicetree is compiled only, and one of tests/build has 32 cores: hooks that this chip does not have. */
#define kw_soc_core_id()        0u
#define kw_soc_ipi_send(core)   ((void)(core))
#define kw_soc_ipi_ack()        ((void)0)
#endif

#endif /* KW_SOC_MPS2_H */
