/* For the tests of a handler that comes late: a driver that is compiled behind this header calls late_entry() in front of
 * every kw_drv_spin_lock(), so that a test can hold its handler there.
 * 늦게 오는 핸들러를 시험한다. 이 헤더 뒤에서 컴파일되는 드라이버는 kw_drv_spin_lock() 전에 매번 late_entry()를 호출하므로
 * 테스트가 이곳에서 핸들러를 멈춰 둘 수 있다. */
#ifndef LATE_ENTRY_H
#define LATE_ENTRY_H

#include <kw/drv_os.h>

/* Brought by the test. Any context, no lock held.
 * 테스트가 제공한다. 모든 실행 문맥에서 잠금 없이 호출한다. */
void late_entry(void);
#define kw_drv_spin_lock(lock) (late_entry(), kw_drv_spin_lock(lock))

#endif
