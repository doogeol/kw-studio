/* What the linker script gives to a firmware and a host program has not (arch/common/image.ld.in): the build id of
 * kw/ident.h, the counters of kw/counters.h and the area of the crash record (kw/crash.h). Linked into every program that has
 * the harness; the first two are declared in kw_test.h. */
#include "kw_test.h"

const uint8_t __kw_build_id[20] = {
    0x1d, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f, 0x10, 0x11, 0x12, 0x13
};

/* KW_CRASH_MAX bytes and the ledger behind them; zero is no record, like RAM after power-on. */
extern uint32_t kw_crash_host_area[257];
uint32_t kw_crash_host_area[257];

/* An array and a second symbol for its end. C cannot say that, and the end needs a word of its own: the linker of a Mac moves
 * what stands behind a symbol, unless that is marked as a second entry of the object before it. */
#define TEXT_(x) #x
#define TEXT(x) TEXT_(x)
#define SYMBOL(name) TEXT(__USER_LABEL_PREFIX__) #name
#ifdef __APPLE__
#define SAME_OBJECT(name) ".alt_entry " SYMBOL(name) "\n"
#else
#define SAME_OBJECT(name)
#endif
__asm__(".data\n.balign 4\n"
        ".globl " SYMBOL(__kw_cnt_start) "\n" SYMBOL(__kw_cnt_start) ":\n.space 4 * " TEXT(KW_TEST_COUNTERS) "\n"
        ".globl " SYMBOL(__kw_cnt_end) "\n" SAME_OBJECT(__kw_cnt_end) SYMBOL(__kw_cnt_end) ":\n.space 4\n"
        ".text\n");

/* The option KW_CFG_MODULES is on in every test, the loader only where the component module is linked: elsewhere everybody
 * is firmware. */
const void *kw_mod_base(const void *addr);
__attribute__((weak)) const void *kw_mod_base(const void *addr) { (void)addr; return NULL; }
