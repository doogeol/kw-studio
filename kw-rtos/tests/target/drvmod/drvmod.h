/* What the test firmware drvmod offers to the program pair.c: what its two threads shall do, and a place for their results.
 * 테스트 펌웨어 drvmod가 프로그램 pair.c에 두 스레드가 할 일과 결과를 저장할 곳을 제공한다. */
#ifndef DRVMOD_H
#define DRVMOD_H

#include <stdint.h>

/* A later order lets more threads end, so an order that a thread has missed does no harm.
 * 뒤에 오는 지시일수록 더 많은 스레드를 종료하므로 중간 지시를 놓쳐도 문제없다. */
enum {
    DRVMOD_USE,                 /* both threads take a reference and use the device all the time
                                 * 두 스레드가 각각 참조를 얻고 장치를 계속 사용한다 */
    DRVMOD_HOLD,                /* both keep their reference and leave the device alone
                                 * 둘 다 참조는 유지하되 장치는 건드리지 않는다 */
    DRVMOD_ONE_LEAVES,          /* thread 0 gives its reference back and ends, thread 1 uses the device
                                 * 스레드 0은 참조를 반환하고 종료하며 스레드 1은 장치를 사용한다 */
    DRVMOD_END                  /* thread 1 ends, too / 스레드 1도 종료한다 */
};

/* The order that holds now. Any context.
 * 현재 적용되는 지시다. 모든 문맥에서 호출할 수 있다. */
int drvmod_order(void);
/* Thread `who` (0 or 1) has done something with the device, with this result (KW_OK or an error of kw/kw_err.h). Thread.
 * 스레드 `who`(0 또는 1)가 장치 작업을 한 결과(KW_OK 또는 kw/kw_err.h의 오류)를 전달한다. 스레드에서 호출한다. */
void drvmod_count(uint32_t who, int result);

#endif /* DRVMOD_H / DRVMOD_H 끝 */
