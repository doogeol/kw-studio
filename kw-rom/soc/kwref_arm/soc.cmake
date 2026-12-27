# SoC "kwref_arm", PLACEHOLDER reference chip: what the build must know before it compiles anything. The rest is in soc.dtsi.
set(KW_ARCH arm)            # directory below arch/ with the start code and the linker script
                            # 시작 코드와 링커 스크립트가 있는 arch/ 아래 디렉터리
set(KW_CPU cortex-m0)       # -mcpu of the compiler; soc.dtsi names the same CPU
                            # 컴파일러의 -mcpu 값이다. soc.dtsi도 같은 CPU를 지정한다.
