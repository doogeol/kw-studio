# PLACEHOLDER reference chip: what the build has to know before it compiles anything. The numbers are in soc.dtsi.
# 가상 참조 칩을 컴파일하기 전에 빌드에 필요한 정보다. 수치는 soc.dtsi에 있다.
set(KW_ARCH arm)                        # arch/<arch>/
                                        # arch/<arch>/ 경로
set(KW_CPU cortex-m0)                   # -mcpu of the compiler; the cpu node of soc.dtsi has to name the same one
                                        # 컴파일러의 -mcpu 값이다. soc.dtsi의 cpu 노드도 같은 CPU를 지정해야 한다.
set(KW_SOC_SOURCES fixups.c)            # sources of this directory
                                        # 이 디렉터리의 소스
