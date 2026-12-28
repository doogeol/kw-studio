/* What a test needs from the code that runs before a firmware, and nothing more: a program at address 0 of the simulated
 * chip that behaves as the boot contract says (kw/boot_share.h has the numbers).
 *
 *   - core 0 clears the relay word, takes the bits 7:0 out of a valid request and drops any other one, writes a valid
 *     information block and enters the image at the base of code RAM with interrupts masked;
 *   - every other core waits at its gate, in registers only, until the firmware releases it;
 *   - every exception goes to the handler that the relay word leads to. Without a table the run ends with exit code 0xB0E.
 *
 * It loads nothing, checks nothing and starts no image twice: the runner has put the firmware into code RAM. Built once,
 * without a board: the addresses are those of scripts/kwemu/devices.py and of the memory map of tests/emu/kernel.
 * 펌웨어 이전 코드에서 테스트에 필요한 기능만 구현한다. 모의 칩의 주소 0에 있는 이 프로그램은 부트 규약을 따른다(수치는
 * kw/boot_share.h 참조). 코어 0은 릴레이 워드를 지우고 유효한 요청에서 비트 7:0을 꺼내며 나머지 요청은 버린다. 유효한 정보
 * 블록을 쓴 뒤 인터럽트를 마스킹한 채 코드 RAM 시작 주소의 이미지로 진입한다. 다른 코어들은 펌웨어가 풀어 줄 때까지 레지스터만
 * 쓰며 각 게이트에서 기다린다. 모든 예외는 릴레이 워드가 가리키는 핸들러로 간다. 표가 없으면 종료 코드 0xB0E로 실행을 끝낸다.
 * 실행기가 펌웨어를 코드 RAM에 넣었으므로 여기서는 적재와 검사를 하지 않고 같은 이미지를 두 번 시동하지도 않는다. 보드 없이 한
 * 번만 빌드한다. 주소는 scripts/kwemu/devices.py와 tests/emu/kernel의 메모리 맵을 따른다. */
    .syntax unified
    .cpu cortex-m0
    .thumb

    .equ DATA_RAM,   0x20000000         @ the shared block is its first bytes
                                        @ 첫 바이트들이 공유 블록이다
    .equ CODE_RAM,   0x10000000
    .equ CONSOLE,    0x40000000         @ +4: exit code
                                        @ +4는 종료 코드다
    .equ SMP,        0x40001000         @ +0: number of the reading core, +4: number of cores
                                        @ +0은 읽는 코어 번호, +4는 코어 수다
    .equ STOP,       0x53544F50
    .equ SEEN,       0x5345454E
    .equ GO,         0x474F4F4F
    .equ REQUEST,    0x3151524B

    .macro next_core                    @ tests/emu/qemu/run_qemu_smp.py defines ONE_THREAD: where one thread runs all cores,
    .ifdef ONE_THREAD                   @ a core that waits lets the next one go on. scripts/kwemu needs nothing here
                                        @ tests/emu/qemu/run_qemu_smp.py가 ONE_THREAD를 정의한다. 스레드 하나가 모든 코어를
                                        @ 실행하면 기다리는 코어가 다음 코어에 차례를 넘긴다. scripts/kwemu에는 필요 없다.
    yield
    .endif
    .endm

    .section .text, "ax", %progbits
    .word DATA_RAM + 0x2000             @ no push before the image sets its own stack; any RAM would do
                                        @ 이미지가 자체 스택을 설정하기 전에는 push가 없어 어느 RAM이든 된다
    .word reset
    .rept 14 + 32                       @ every line that an ARMv6-M controller can have
                                        @ ARMv6-M 컨트롤러가 지원할 수 있는 모든 라인
    .word forward
    .endr

    .thumb_func
reset:
    cpsid i
    ldr   r7, =SMP
    ldr   r0, [r7, #0]
    cmp   r0, #0
    bne   park
    ldr   r6, =DATA_RAM
    movs  r0, #0
    str   r0, [r6, #0]                  @ relay word: exceptions stay here
                                        @ 릴레이 워드를 설정해 예외를 여기서 처리한다
    ldr   r1, [r6, #36]
    ldr   r2, =REQUEST
    cmp   r1, r2
    bne   1f
    ldr   r1, [r6, #40]
    ldr   r2, [r6, #44]
    mvns  r3, r1
    cmp   r2, r3
    bne   1f
    movs  r2, #0xFF
    bics  r1, r2                        @ these bits act in one start only
                                        @ 이 비트들은 한 번의 시동에만 적용된다
    str   r1, [r6, #40]
    mvns  r1, r1
    str   r1, [r6, #44]
    b     2f
1:  str   r0, [r6, #36]                 @ no request
                                        @ 요청 없음
2:
    movs  r1, #1
    str   r1, [r6, #4]                  @ version
                                        @ 버전
    ldr   r1, =0x4B7F0001
    str   r1, [r6, #8]                  @ a test chip, ROM version 1
                                        @ 테스트 칩, ROM 버전 1
    ldr   r1, [r7, #4]
    lsls  r1, r1, #16
    ldr   r2, =0x00000104               @ medium 4: by stream; reset 1: power-on; flags 0
                                        @ 매체 4는 스트림, 리셋 1은 전원 켜기, 플래그는 0이다
    orrs  r1, r2
    str   r1, [r6, #12]                 @ byte 2: cores
                                        @ 바이트 2는 코어 수다
    ldr   r1, =0x04000000               @ no loader; firmware by stream, how 4
                                        @ 로더가 없고 스트림으로 펌웨어를 받으며 how는 4다
    str   r1, [r6, #16]
    str   r0, [r6, #20]                 @ no slot was rejected
                                        @ 거부된 slot이 없다
    str   r0, [r6, #24]
    str   r0, [r6, #28]                 @ CPU clock unknown
                                        @ CPU 클록을 알 수 없다
    mvns  r0, r0                        @ CRC-32 of the 28 bytes from offset 4
                                        @ 오프셋 4부터 28바이트의 CRC-32
    ldr   r5, =0xEDB88320
    adds  r1, r6, #4
    movs  r2, #28
1:  ldrb  r3, [r1]
    adds  r1, r1, #1
    eors  r0, r3
    movs  r4, #8
2:  lsrs  r0, r0, #1
    bcc   3f
    eors  r0, r5
3:  subs  r4, r4, #1
    bne   2b
    subs  r2, r2, #1
    bne   1b
    mvns  r0, r0
    str   r0, [r6, #32]
    ldr   r3, =CODE_RAM                 @ the vector table of the image
                                        @ 이미지의 벡터 표
    ldr   r2, [r3, #0]
    mov   sp, r2
    ldr   r2, [r3, #4]
    mov   r0, r6                        @ r0, r1: what the contract promises an image
                                        @ r0과 r1은 규약이 이미지에 보장하는 값이다
    ldr   r1, =0x4342574B
    bx    r2

park:                                   @ r0 = number of this core
                                        @ r0은 이 코어의 번호다.
    ldr   r1, =DATA_RAM + 48
    subs  r2, r0, #1
    movs  r3, #12
    muls  r2, r3, r2
    adds  r1, r1, r2
    ldr   r3, =STOP
1:  next_core
    ldr   r2, [r1, #0]
    cmp   r2, r3
    bne   1b
    ldr   r3, =GO
    ldr   r4, =SEEN
2:  str   r4, [r1, #4]
    next_core
    ldr   r2, [r1, #0]
    cmp   r2, r3
    bne   2b
    dmb
    ldr   r2, [r1, #8]
    bx    r2                            @ entry(core)
                                        @ entry(core) 호출

    .thumb_func
forward:                                @ lr and the stacked frame stay untouched
                                        @ lr과 스택에 저장된 프레임은 그대로 둔다
    mrs   r0, ipsr
    lsls  r0, r0, #2
    ldr   r1, =DATA_RAM
    ldr   r1, [r1, #0]
    cmp   r1, #0
    beq   1f
    ldr   r0, [r1, r0]
    bx    r0
1:  ldr   r1, =CONSOLE
    ldr   r0, =0xB0E
    str   r0, [r1, #4]
    b     .
    .ltorg
