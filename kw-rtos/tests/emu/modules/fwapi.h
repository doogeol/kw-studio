/* What the test firmware (fw.c) offers to modules. FW_X: the firmware whose keys the modules are built with; it exports more
 * than the others. FW_C: an incompatible later version of the same firmware. */
#ifndef FWAPI_H
#define FWAPI_H
#include <stdint.h>

typedef uint32_t (*tmod_fn)(uint32_t what, uint32_t arg);

struct fw_obj {
    uint32_t a;
#ifdef FW_C
    uint32_t added;
#endif
    uint16_t b, c;
};

extern int fw_arr[8];
extern int fw_var;
extern int fw_var2;
#ifdef FW_C
int fw_six(int a, int b, int c, int d, int e, int f, int g);
#else
int fw_six(int a, int b, int c, int d, int e, int f);
#endif
uint64_t fw_wide(uint32_t hi, uint32_t lo);
void *fw_self(void);
void fw_register(tmod_fn fn);
void fw_report(uint32_t v);
int fw_present(int x);
int fw_tail(int x);
uint32_t fw_obj_sum(const struct fw_obj *o);
int fw_present_weak(int x) __attribute__((weak));   /* another name of fw_present() */

/* Only firmware X exports these. A module is refused without the first two and loads without the others. */
int fw_missing(int x);
int fw_missing_too(int x);
#ifdef FW_X
int fw_absent(int x);
int fw_only_tested(int x);
#else
int fw_absent(int x) __attribute__((weak));
int fw_only_tested(int x) __attribute__((weak));
#endif
#endif /* FWAPI_H */
