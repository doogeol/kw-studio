/* What the link does with objects and sections: the attributes that place an object in a section of
 * arch/common/image.ld.in, and the symbols that this script defines. For architecture code, start code and an
 * application that hands unused memory to an allocator or to the module loader. */
#ifndef KW_LINKER_H
#define KW_LINKER_H

#include <stdint.h>
#include "kw/kw_config.h"

/* Keep although no C code refers to it: a function that only assembly calls, an object that only
 * a test or a debugger reads. Without it link-time optimisation removes the object. Goes in front
 * of the definition. The linker may still drop the section of an object that nothing refers to; the build
 * (scripts/kwcheck.py) stops when that happens. */
#define KW_USED __attribute__((used))

#if KW_CFG_SIM_BUS                      /* host: the object format has its own section rules */
#define KW_NOINIT
#define KW_ARCH_SHARED_DATA
#else

/* A section without contents. The compiler would mark it as one with contents, and the linker would drop an initial
 * value without a word. The text ends the .section directive of the compiler early, with the type "nobits", and turns
 * the rest of the line into a comment: now the assembler refuses a value other than 0. */
#if defined(__riscv)
#define KW_NOBITS(name)      __attribute__((section(name ",\"aw\",@nobits#")))
#else
#define KW_NOBITS(name)      __attribute__((section(name ",\"aw\",%nobits@")))
#endif

/* Start code neither loads nor clears the object: stacks, module arena, bounce buffers. Its first
 * contents are whatever the RAM holds. Goes in front of a definition without an initial value; with one the
 * assembler stops ("attempt to store non-zero value"). */
#define KW_NOINIT            KW_NOBITS(".kw_noinit")

/* Architecture code only: words that all cores see uncached. Zeroed by core 0 before another
 * core runs. Goes in front of a definition without an initial value; the assembler refuses one other than 0. */
#define KW_ARCH_SHARED_DATA  KW_NOBITS(".kw_shared")

/* Only the ADDRESSES of these symbols mean something; none may be read as a variable. An end is the first
 * address behind the range. They are fixed by the link, so they may be used in any context. */
extern const uint8_t  __kw_image_start[], __kw_image_end[];   /* raw load image */
extern const uint32_t __kw_data_load[];                       /* initial values of .data in the load image */
extern uint32_t __kw_data_start[], __kw_data_end[];           /* .data at run time */
extern uint32_t __kw_bss_start[], __kw_bss_end[];             /* cleared by core 0 at start */
extern uint32_t __kw_shared_start[], __kw_shared_end[];       /* KW_ARCH_SHARED_DATA, cleared by core 0 at start */
extern uint8_t  __kw_hstack_start[], __kw_hstack_end[];       /* handler stacks of all cores, core 0 first */
extern uint8_t  __kw_code_free_start[], __kw_code_free_end[]; /* firmware: rest of code RAM incl. the BL1 area; else empty */
extern uint8_t  __kw_data_free_start[], __kw_data_free_end[]; /* rest of data RAM */
extern uint8_t  __kw_boot_share[];                            /* block that all images share: the base of data RAM */
#endif

#endif /* KW_LINKER_H */
