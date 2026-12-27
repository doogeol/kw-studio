# TEMPORARY template SoC of the ARM reference boards. There is no chip behind it: every address and
# interrupt number in this directory is a placeholder. The chip whose ROM code and BL1 start this firmware is kwref_arm_m3, derived
# from this one; kwref_arm_m0 has the identity of their Cortex-M0 chip and nothing else of it. The template and the examples
# kwref_arm_b, _r1 and _s have test numbers and are not the chips that the ROM code and the BL1 call by these names.
# Software lock: whether the bus has a global exclusive monitor (needed for LDREX/STREX) is unknown.
# ARM 참조 보드의 임시 SoC 템플릿이다. 실제 칩이 없어 이 디렉터리의 모든 주소와 인터럽트 번호는 임시 값이다. ROM 코드와 BL1이 이
# 펌웨어를 시작하는 칩은 여기서 파생한 kwref_arm_m3다. kwref_arm_m0는 두 프로젝트의 Cortex-M0 칩과 식별자만 같다. 템플릿과 예제
# kwref_arm_b, _r1, _s에는 테스트 번호를 쓴다. ROM 코드와 BL1에서 같은 이름으로 부르는 칩과 다르다. 버스에 LDREX/STREX에 필요한
# 전역 배타 모니터가 있는지 몰라 소프트웨어 잠금을 쓴다.
set(KW_SOC_CONFIG KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_SWLOCK)
# Identity in the header of an image file. PLACEHOLDER: 0x4B70..0x4B7F are numbers for tests, never for a part.
# 이미지 파일 헤더의 임시 식별자다. 0x4B70..0x4B7F는 테스트 전용 번호로 실제 부품에 쓰지 않는다.
set(KW_BOARD_BOOT_CHIP_ID 0x4B70)
