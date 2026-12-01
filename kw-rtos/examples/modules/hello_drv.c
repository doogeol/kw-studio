/* Example resident module ("device driver"): insmod registers a device with
 * the firmware, rmmod removes it. It deliberately uses every kind of data a
 * module can have, so that loading at any address is exercised:
 * initialized data, zeroed data, constant tables of pointers, a table of
 * function pointers, kernel calls and compiler helper code. */
#include "kw/kw.h"
#include "kw/kw_module.h"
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
/* 64-bit division: pulls a libgcc helper into the module image. */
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
