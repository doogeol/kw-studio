/* What this board offers the items of the conformance run: tests/port/drv/port_fix.h lists the names.
 * 이 보드가 적합성 검사의 각 항목에 제공하는 기능이다. 이름은 tests/port/drv/port_fix.h에 있다. */
#define PORT_FIX_ABSENT_SERIAL 1        /* the only serial device of the simulator is the console: there is no second one to wire
                                         * 시뮬레이터의 직렬 장치는 콘솔 하나뿐이라 연결할 두 번째 장치가 없다. */
#define PORT_FIX_ABSENT_CLOCK  1        /* simulated time: no clock outside could tell whether KW_CFG_CPU_HZ is right
                                         * 모의 시간이므로 KW_CFG_CPU_HZ가 맞는지 확인할 외부 클록이 없다. */
