/* kw-rom: the test image that the simulator tests let the ROM load: a small position independent program for a
 * Cortex-M0, used both as "BL1" and as "firmware". It plays the part of the next stage: it takes over exceptions,
 * releases the parked cores, or writes a request into RAM and resets, exactly as the boot contract tells an image to.
 * mkimg.py puts the start address into word 1 of the vector table and chooses what the program does:
 *
 *   word 2  what to do   0 nothing, 1 release the parked cores, 2 take exceptions through the relay word,
 *                        3 write the request `arg` and ask for a system reset
 *   word 3  arg          2: interrupt line to pend; 3: the request word (contract 5.3)
 *
 * Results go to data RAM behind the shared block: D + 0x100 + 4 x n is written here as RESULT n.
 * kw-rom의 시뮬레이터 테스트에서 ROM이 로드하는 시험 이미지다. Cortex-M0용 소형 위치 독립 프로그램이며 "BL1"과 "firmware"
 * 양쪽에 쓴다. 부팅 규약에 따라 다음 단계 역할을 맡아 예외를 넘겨받고 대기 중인 코어를 풀어 주거나 RAM에 요청을 쓴 뒤
 * 리셋한다. mkimg.py가 벡터 테이블 워드 1에 시작 주소를 쓰고 프로그램 동작을 고른다. 워드 2는 동작이다. 0이면 아무것도 하지
 * 않고 1이면 대기 코어를 풀며 2이면 전달 워드로 예외를 받고 3이면 요청 `arg`를 쓰고 시스템 리셋을 요청한다. 워드 3은 arg다.
 * 동작 2에서는 대기 상태로 만들 인터럽트 라인이고 3에서는 요청 워드다(규약 5.3). 결과는 공유 블록 뒤의 데이터 RAM에 쓴다.
 * 여기서는 D + 0x100 + 4 x n을 RESULT n으로 표기한다. */
#define RESULT   0x100
#define TABLE    0x200                  /* place of the handler table that mode 2 builds / 모드 2가 만드는 핸들러 테이블의 위치 */
#define GATES    48
#define STOP     0x53544F50
#define SEEN     0x5345454E
#define GO       0x474F4F4F
    .syntax unified
    .cpu cortex-m0
    .thumb
    .text
vectors:
    .word 0                             @ initial stack pointer and start address: mkimg.py
                                        @ mkimg.py에서 설정하는 초기 스택 포인터와 시작 주소
    .word 0
    .word 0                             @ what to do
                                        @ 실행할 동작
    .word 0                             @ arg
                                        @ 인자 arg
    .word program - vectors             @ for mkimg.py: where the program starts
                                        @ mkimg.py에서 참조할 프로그램 시작 위치

    .balign 4
program:                                @ r0 = D, the base of data RAM: contract 7
                                        @ r0 = D이며 데이터 RAM의 시작 주소다(규약 7)
    mov   r6, r0
    ldr   r7, =RESULT
    adds  r7, r7, r6
    adr   r4, vectors_near
    ldr   r5, [r4, #0]
    adds  r4, r4, r5                    @ address of vectors
                                        @ 벡터 주소
    ldr   r5, [r4, #12]                 @ arg
                                        @ 인자 arg
    ldr   r4, [r4, #8]
    cmp   r4, #1
    beq   gates
    cmp   r4, #2
    beq   relay
    cmp   r4, #3
    beq   request
sleep:                                  @ interrupts are masked: sleeps for ever, the simulator skips the time
                                        @ 인터럽트가 막혀 있어 영원히 잠든다. 시뮬레이터는 이 시간을 건너뛴다.
    wfi
    b     sleep
    .balign 4
vectors_near:
    .word vectors - vectors_near

/* Contract 5.4, core 0: for every core below `cores` of the information block.
 * 규약 5.4에 따라 코어 0이 정보 블록의 `cores`보다 번호가 작은 각 코어에 대해 실행한다. */
gates:
    movs  r5, #GATES
    adds  r5, r5, r6                    @ gate of core 1
                                        @ 코어 1의 게이트
    movs  r4, #1
1:  ldrb  r0, [r6, #14]
    cmp   r4, r0
    bhs   sleep
    movs  r0, #0
    str   r0, [r5, #4]
    dmb
    ldr   r0, =STOP
    str   r0, [r5, #0]
    dmb
    ldr   r1, =SEEN
    movs  r2, #200                      @ bounded: a core that never answers stays where it is
                                        @ 대기 시간이 제한돼 끝내 응답하지 않는 코어는 그 자리에 남는다
2:  ldr   r0, [r5, #4]
    cmp   r0, r1
    beq   3f
    subs  r2, r2, #1
    bne   2b
    b     4f
3:  adr   r0, other_core
    adds  r0, r0, #1
    str   r0, [r5, #8]
    dmb
    ldr   r0, =GO
    str   r0, [r5, #0]
    dmb
4:  adds  r4, r4, #1
    adds  r5, r5, #12
    b     1b

    .balign 4
    .thumb_func
other_core:                             @ r0 = its number; no stack. RESULT 2n = r0, RESULT 2n + 1 = PRIMASK
                                        @ r0은 자신의 번호다. 스택은 없다. RESULT 2n = r0, RESULT 2n + 1 = PRIMASK다.
    ldr   r7, =0x20000000 + RESULT      @ mkimg.py checks that the data RAM of the chip starts there
                                        @ mkimg.py가 칩의 데이터 RAM이 여기서 시작하는지 확인한다
    lsls  r1, r0, #3
    adds  r1, r1, r7
    str   r0, [r1, #0]
    mrs   r2, primask
    str   r2, [r1, #4]
5:  wfi
    b     5b

/* Contract 5.5: a table in RAM, the relay word, SVC, one interrupt line; then the relay word back to 0 and one more SVC,
 * which the ROM must answer with a system reset. RESULT 2n, 2n + 1 = number and LR of arrival n; RESULT 13 = 1 if the ROM
 * took another entry of the table than that of the exception; RESULT 15 = 1 just before the last SVC.
 * 규약 5.5에 따라 RAM 테이블, 전달 워드, SVC, 인터럽트 라인 하나를 시험한다. 이어서 전달 워드를 0으로 되돌리고 SVC를 한 번 더
 * 실행하면 ROM은 시스템 리셋으로 응답해야 한다. RESULT 2n과 2n + 1은 n번째 도착한 예외의 번호와 LR이다. ROM이 해당 예외와 다른
 * 테이블 항목을 사용하면 RESULT 13 = 1이다. 마지막 SVC 직전에는 RESULT 15 = 1이다. */
relay:
    ldr   r0, =TABLE
    adds  r0, r0, r6
    movs  r2, #0
    str   r2, [r7, #4 * 13]
    adr   r1, wrong_entry
    adds  r1, r1, #1
1:  str   r1, [r0, r2]
    adds  r2, r2, #4
    cmp   r2, #48 * 4
    bne   1b
    adr   r1, handler
    adds  r1, r1, #1
    lsls  r2, r5, #2
    adds  r2, r2, #4 * 16
    str   r1, [r0, r2]                  @ the line; the entry of SVCall follows when the line has arrived
                                        @ 인터럽트 라인용이다. 라인이 도착하면 SVCall 항목이 뒤따른다
    str   r0, [r6, #0]                  @ the relay word
                                        @ 예외 전달 워드
    dsb
    ldr   r0, =0xE000E100               @ enable the line, make it pending
                                        @ 라인을 켜고 대기 상태로 만든다
    movs  r1, #1
    lsls  r1, r1, r5
    str   r1, [r0]
    movs  r2, #1
    lsls  r2, r2, #8
    str   r1, [r0, r2]
    movs  r4, #0                        @ r4 = arrivals
                                        @ r4는 도착 횟수다
    cpsie i                             @ the line arrives here
                                        @ 여기서 라인 인터럽트가 들어온다
    nop
    ldr   r0, [r6, #0]
    lsls  r2, r5, #2
    adds  r2, r2, #4 * 16
    adr   r1, wrong_entry
    adds  r1, r1, #1
    str   r1, [r0, r2]
    adr   r1, handler
    adds  r1, r1, #1
    str   r1, [r0, #4 * 11]             @ SVCall
                                        @ SVCall 예외
    movs  r0, #0x5A                     @ r0-r3 must survive: the frame is stacked and nobody touches it
                                        @ 프레임이 스택에 있고 아무도 건드리지 않으므로 r0-r3 값이 유지돼야 한다
    movs  r1, #0xA5
    svc   #0
    subs  r0, r0, #0x5A
    subs  r1, r1, #0xA5
    orrs  r0, r1
    str   r0, [r7, #4 * 14]             @ RESULT 14 = 0: the interrupted registers came back
                                        @ RESULT 14 = 0이면 인터럽트 직전 레지스터가 복원됐다
    cpsid i
    movs  r0, #0
    str   r0, [r6, #0]
    dsb
    movs  r0, #1
    str   r0, [r7, #4 * 15]
    cpsie i
    svc   #0
    b     sleep

    .balign 4
    .thumb_func
handler:
    lsls  r1, r4, #3
    adds  r1, r1, r7
    mrs   r0, ipsr
    str   r0, [r1, #0]                  @ RESULT 2n = exception number
                                        @ RESULT 2n은 예외 번호다
    mov   r0, lr
    str   r0, [r1, #4]                  @ RESULT 2n + 1 = LR: must still be EXC_RETURN
                                        @ RESULT 2n + 1은 LR이다. 여전히 EXC_RETURN이어야 한다.
    adds  r4, r4, #1
    bx    lr

    .balign 4
    .thumb_func
wrong_entry:
    movs  r0, #1
    str   r0, [r7, #4 * 13]
    bx    lr

/* Contract 5.3: the request, then AIRCR.SYSRESETREQ.
 * 규약 5.3에 따라 요청을 쓴 뒤 AIRCR.SYSRESETREQ를 설정한다. */
request:
    ldr   r0, =0x3151524B
    str   r0, [r6, #36]
    str   r5, [r6, #40]
    mvns  r5, r5
    str   r5, [r6, #44]
    dsb
    ldr   r0, =0xE000ED0C
    ldr   r1, =0x05FA0004
    str   r1, [r0]
    b     sleep
    .ltorg
