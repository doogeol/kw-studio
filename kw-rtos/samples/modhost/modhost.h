/* What the firmware modhost offers to its modules: a place where a driver module registers a device of the demo, and a
 * number that a program reports. A module includes this header and calls the functions by their names; the SDK of the
 * firmware has a copy of it. */
#ifndef MODHOST_H
#define MODHOST_H

/* A device of the demo. */
typedef struct demo_ops {
    const char *name;
    /* An operation of the device; `op` and `arg` mean what the module says. */
    int (*call)(int op, int arg);
} demo_ops_t;

/* Register the device; there is one at a time. `ops` must stay valid until it is unregistered. KW_OK, or KW_EBUSY: there is
 * one already. Thread context. */
int demo_dev_register(const demo_ops_t *ops);
/* Remove the device `ops`. Nothing happens if another one is registered. Thread context. */
void demo_dev_unregister(const demo_ops_t *ops);
/* Keep `value`, for whoever looks at the firmware from outside. Any context. */
void demo_report(int value);

#endif /* MODHOST_H */
