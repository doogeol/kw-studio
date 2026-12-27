/* The other controller of the bus for the deterministic tests of the target role: one host thread, virtual time. While the
 * clock is held the test is asked what happens now, so every hold ends in the way that the test has chosen.
 * 타깃 역할을 매번 같은 조건으로 시험하기 위한 버스의 상대 컨트롤러다. 호스트 스레드 하나와 가상 시간을 쓴다. 클록을 잡고 있는
 * 동안 다음 동작을 테스트에 물으므로 매번 테스트가 정한 방식으로 클록 유지가 끝난다. */
#ifndef TARGET_BENCH_H
#define TARGET_BENCH_H

#include "i2c_world.h"
#include "kw_stub_kernel.h"

/* A failed check ends the program: in a long random run the first one is the one that says something.
 * 긴 무작위 실행에서는 첫 실패가 가장 유용하므로 검사에 실패하면 프로그램을 끝낸다. */
#undef CHECK
#define CHECK(c) do { checks++; if (!(c)) { failures++; bench_stop(__FILE__, __LINE__, #c); } } while (0)
void bench_stop(const char *file, int line, const char *what);

#define DATA (i2c0_data())
/* The clock is held for the driver: called until it is not. NULL: nobody expects a hold.
 * 드라이버를 위해 클록을 잡고 있는 동안 풀릴 때까지 호출한다. NULL이면 클록 유지를 예상하지 않는다. */
extern void (*bench_on_hold)(void);
extern int bench_broken;                            /* the exchange was ended by bench_error() inside a hold
                                                     * 클록을 잡고 있는 동안 bench_error()가 교환을 끝냈다. */

/* Power-on state, the devices are up. prefetch, auto_ack: as in struct xi2c_model.
 * 전원을 켜 장치들이 가동된 상태다. prefetch와 auto_ack는 struct xi2c_model과 같다. */
void bench_reset(int prefetch, int auto_ack);
/* The commands of the other controller; each returns when it is done and the driver has served its interrupts.
 * 상대 컨트롤러의 명령이다. 각 명령이 끝나고 드라이버가 관련 인터럽트를 처리한 뒤 반환한다. */
int  bench_start(uint32_t addr, int read);          /* 1 = acknowledged / 1이면 ACK를 받았다. */
int  bench_write(uint32_t byte);                    /* 1 = acknowledged / 1이면 ACK를 받았다. */
int  bench_read(int ack);                           /* the byte / 해당 바이트 */
void bench_stop_condition(void);
void bench_error(void);                             /* START or STOP inside a byte; also from bench_on_hold
                                                     * 바이트 도중의 START 또는 STOP이다. bench_on_hold에서도 호출할 수 있다. */
void bench_pass_ms(uint32_t ms);                    /* lets time pass / 시간을 진행시킨다. */
uint32_t rnd(void);

/* A write and a read as whole exchanges, for the directed cases. buf: the bytes; returns how many were acknowledged, for
 * bench_get() 0 if the address was refused, else n. stop: STOP at the end, else the next START is a repeated one.
 * 정해진 케이스를 위해 쓰기와 읽기를 각각 완전한 교환으로 실행한다. buf는 전송할 바이트다. ACK를 받은 바이트 수를 반환한다.
 * bench_get()은 주소가 거부되면 0, 아니면 n을 반환한다. stop이면 끝에 STOP을 보내고 아니면 다음 START가 반복 START가 된다. */
int bench_put(uint32_t addr, const void *buf, int n, int stop);
int bench_get(uint32_t addr, uint8_t *buf, int n);

#endif /* TARGET_BENCH_H / TARGET_BENCH_H 헤더 가드 끝 */
