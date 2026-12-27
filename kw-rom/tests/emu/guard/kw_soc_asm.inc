/* kw-rom, test only: stands before the SoC's directory on the include path and gives whatever chip is under test a RAM
 * guard that leaves a mark, because the reference chips have an empty one. It does what a real one may do: it uses r1 to r3
 * and keeps r0. The mark is a write of the core number to an invented register, 0x40050000 + 4 x core: test_guard.py.
 * kw-rom 테스트 전용이다. 참조 칩의 RAM 가드는 비어 있으므로 포함 경로에서 SoC 디렉터리 앞에 두어 시험하는 모든 칩에 표시를
 * 남기는 가드를 제공한다. 실제 가드가 쓸 수 있는 r1부터 r3까지 쓰고 r0은 유지한다. 가상 레지스터 0x40050000 + 4 x core에 코어
 * 번호를 써서 표시한다(test_guard.py). */
#define soc_ram_guard_asm guard_of_the_chip
#include_next <kw_soc_asm.inc>
#undef soc_ram_guard_asm

    .macro soc_ram_guard_asm
    guard_of_the_chip
    ldr   r1, =0x40050000
    lsls  r2, r0, #2
    str   r0, [r1, r2]
    mvns  r1, r1
    mvns  r2, r2
    mvns  r3, r1
    .endm
