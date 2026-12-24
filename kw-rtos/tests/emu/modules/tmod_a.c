/* A driver module in two files that uses every kind of reference to its firmware (fw.c). The test calls dispatch(). */
#include <kw/kw.h>
#include <kw/kw_module.h>
#include "tmod.h"

static const char *const names[] = { "zero", "one", "two" };   /* pointers in rodata */
static int counter = 100;                                      /* .data */
static int zeroed[4];                                          /* .bss */
static int *volatile ptrs[] = { &fw_var, &fw_arr[5], &counter };  /* imports with addend + internal */
static void *(*const self_fn)(void) = fw_self;                 /* function address in rodata */
static uint32_t dma[8] __attribute__((aligned(32)));           /* over-aligned object */
KW_IMPORT_DATA(int, fw_var2);

static int tail(int x) { return fw_tail(x + 1); }

/* A branch to an import, as hand-written assembly has it: the packer puts a veneer in between. */
static int by_branch(int x)
{
    register int r0 __asm__("r0") = x;

    __asm__ volatile("bl fw_present" : "+r"(r0) : : "r1", "r2", "r3", "ip", "lr", "cc", "memory");
    return r0;
}

static uint32_t dispatch(uint32_t what, uint32_t arg)
{
    switch (what) {
    case 0:  return (uint32_t)fw_six(1, 2, 3, 4, 5, (int)arg);
    case 1:  { uint64_t w = fw_wide(arg, 5); return (uint32_t)(w >> 32) + (uint32_t)w; }
    case 2:  return (void *)fw_self == fw_self() && self_fn() == (void *)self_fn && KW_IMPORT_ADDR(fw_self)() == (void *)fw_self;
    case 3:  return (uint32_t)(fw_var + fw_arr[3] + *ptrs[0] + *ptrs[1] + *ptrs[2]);
    case 4:  fw_var = (int)arg; fw_arr[3] = (int)arg + 1; return 0;
    case 5:  return fw_absent ? (uint32_t)fw_absent((int)arg) : 0xAB5E17u;
    case 6:  return fw_present_weak ? (uint32_t)fw_present_weak((int)arg) : 0xAB5E17u;
    case 7:  return tmod_switch(arg);
    case 8:  return (uint32_t)(kw_tick_get() / (arg + 3));      /* 64-bit division */
    case 9:  return (uint32_t)(++counter + zeroed[arg & 3]++);
    case 10: return (uint32_t)names[arg % 3][0] + (uint32_t)names[arg % 3][1];
    case 11: return (uint32_t)tail((int)arg);
    case 12: return arg / 7 + arg % 5;                          /* 32-bit division */
    case 13: return (uint32_t)fw_present((int)arg);
    case 14: return (uint32_t)(KW_IMPORTED(fw_absent) | KW_IMPORTED(fw_present_weak) << 1 | KW_IMPORTED(fw_only_tested) << 2);
    case 15: KW_DATA(fw_var2) += (int)arg; return (uint32_t)KW_DATA(fw_var2);
    case 16: return ((uint32_t)(uintptr_t)dma & 31u) == 0 && dma[arg & 7] == 0;
    case 17: { struct tmod_big b = tmod_make(arg); return tmod_sum(&b); }   /* struct copy: memcpy / memset */
    case 18: return KW_IMPORTED(nowhere_fn) ? 1u : nowhere_fn ? 2u : 3u;    /* in no key file */
    case 19: return (uint32_t)(uintptr_t)fw_self;
    case 20: return (uint32_t)by_branch((int)arg);
    case 21: return (uint32_t)fw_present((int)arg) + (uint32_t)by_branch((int)arg) * 256u;  /* literal and veneer of one import */
    default: return 0xBAD0BAD0u;
    }
}

static int mod_init(void)
{
    __asm__ volatile("" : : "r"(dma) : "memory");           /* a device would write it */
    fw_register(dispatch);
    fw_report(0x1111);
    return 0;
}

static void mod_exit(void)
{
    fw_register(0);
    fw_report(0x2222);
}

KW_MODULE("tmod", 7, mod_init, mod_exit);
