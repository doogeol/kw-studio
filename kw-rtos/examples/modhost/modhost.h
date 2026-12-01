/* Services the modhost firmware offers to loadable modules: a tiny device
 * registry (the kind of thing a driver module plugs into) and a report
 * channel for apps. Modules include this header and call these directly;
 * the addresses come from the firmware image they are linked against. */
#ifndef MODHOST_H
#define MODHOST_H

typedef struct demo_ops {
    const char *name;
    int (*call)(int op, int arg);
} demo_ops_t;

int demo_dev_register(const demo_ops_t *ops);
void demo_dev_unregister(const demo_ops_t *ops);
void demo_report(int value);

#endif /* MODHOST_H */
