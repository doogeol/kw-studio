/* What this board offers the items of the conformance run: tests/port/drv/port_fix.h lists the names. */
#define PORT_FIX_ABSENT_SERIAL 1        /* the only serial device of the simulator is the console: there is no second one to wire */
#define PORT_FIX_ABSENT_CLOCK  1        /* simulated time: no clock outside could tell whether KW_CFG_CPU_HZ is right */
