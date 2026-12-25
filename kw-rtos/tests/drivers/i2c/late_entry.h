/* For the tests of a handler that comes late: a driver that is compiled behind this header calls late_entry() in front of
 * every kw_drv_spin_lock(), so that a test can hold its handler there. */
#ifndef LATE_ENTRY_H
#define LATE_ENTRY_H

#include <kw/drv_os.h>

/* Brought by the test. Any context, no lock held. */
void late_entry(void);
#define kw_drv_spin_lock(lock) (late_entry(), kw_drv_spin_lock(lock))

#endif
