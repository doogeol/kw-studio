/* Example driver module: insmod registers a device with the firmware, rmmod removes it.
 *
 * It uses every kind of data that a module can have, so that loading it at any address is a test: initialised and zeroed data,
 * tables of pointers to constants and to functions, an object of the kernel, helper code of the compiler. */
#include <kw/kw.h>
#include <kw/kw_module.h>
#include "modhost.h"

static const char *const names[] = { "zero", "one", "two" };  /* pointers in rodata */
static int counter = 100;                                     /* .data */
static int history[8];                                        /* .bss */
static uint32_t divisor = 7;
static kw_mutex_t lock;

static int op_add(int a)
{
    kw_mutex_lock(&lock, KW_FOREVER);       /* kernel object owned by the module */
    counter += a;
    history[counter & 7]++;
    kw_mutex_unlock(&lock);
    return counter;
}

static int op_name(int i)  { return names[i][0] * 256 + names[i][1]; }
static int op_hist(int i)  { return history[i]; }
static int op_ticks(int a) { return (int)kw_tick_get() + a; }
/* 64-bit division is a function of the compiler library: the one of the firmware if it exports it (group libgcc64), else a copy
 * in the module. */
static int op_div(int a)   { return (int)(((uint64_t)(uint32_t)a * 1000003u) / divisor); }

static int (*const table[])(int) = { op_add, op_name, op_hist, op_ticks, op_div };

static int dispatch(int op, int arg)
{
    if (op < 0 || op >= (int)(sizeof(table) / sizeof(table[0])))
        return -1;
    return table[op](arg);
}

static const demo_ops_t ops = { "hello", dispatch };

static int hello_init(void)
{
    int i;
    for (i = 0; i < 8; i++)
        if (history[i] != 0)
            return -100;                    /* .bss was not cleared */
    kw_mutex_init(&lock);
    return demo_dev_register(&ops);
}

static void hello_exit(void)
{
    demo_dev_unregister(&ops);
}

KW_MODULE("hello", 3, hello_init, hello_exit);
