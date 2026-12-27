/* Arm V2M-MPS2 with one Cortex-M core. Included as <kw_soc.h>, from assembly too: numbers have no suffix. kw/kw_arch.h
 * describes the hooks; a chip with one core needs almost none. The registers are in soc.dtsi.
 * Cortex-M 코어 하나를 쓰는 Arm V2M-MPS2다. 어셈블리에서도 <kw_soc.h>로 포함하므로 숫자에 접미사를 붙이지 않는다. 훅 설명은
 * kw/kw_arch.h에 있다. 코어가 하나면 훅이 거의 필요 없다. 레지스터는 soc.dtsi에 있다. */
#ifndef KW_SOC_MPS2_H
#define KW_SOC_MPS2_H

/* AN500 8: the Cortex-M7 has an MPU with 16 regions. AN385 and AN386 do not mention theirs; the stack guard checks at the
 * start that there is one (kw_arm_mpu_init()). QEMU has 8 regions on the Cortex-M3 and M4.
 * AN500 8절에 따르면 Cortex-M7의 MPU에는 영역이 16개다. AN385와 AN386에는 MPU 설명이 없어 시작할 때 스택 가드가 MPU 유무를
 * 확인한다(kw_arm_mpu_init()). QEMU의 Cortex-M3와 M4에는 영역이 8개다. */
#define KW_SOC_HAS_MPU 1

#ifndef KW_DT_NUM_CPUS
/* A set without a devicetree is compiled only, and one of tests/build has 32 cores: hooks that this chip does not have.
 * devicetree가 없는 구성은 컴파일만 한다. tests/build 중 하나는 코어가 32개여서 이 칩에 없는 훅이 필요하다. */
#define kw_soc_core_id()        0u
#define kw_soc_ipi_send(core)   ((void)(core))
#define kw_soc_ipi_ack()        ((void)0)
#endif

#endif /* KW_SOC_MPS2_H / KW_SOC_MPS2_H 헤더 가드 */
