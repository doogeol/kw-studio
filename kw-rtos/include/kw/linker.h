/* What the link does with functions, objects and sections: KW_THIN for functions that are one jump, the attributes that
 * place an object in a section of arch/common/image.ld.in, and the symbols that this script defines. The last two are for
 * architecture code, start code and an application that hands unused memory to an allocator or to the module loader. */
#ifndef KW_LINKER_H
#define KW_LINKER_H

#include <stdint.h>
#include <kw/kw_config.h>

/* Keep although no C code refers to it: a function that only assembly calls, an object that only
 * a test or a debugger reads. Without it link-time optimisation removes the object. Goes in front
 * of the definition. The linker may still drop the section of an object that nothing refers to; the build
 * (scripts/kwcheck.py) stops when that happens. */
#define KW_USED __attribute__((used))

/* KW_THIN: in front of a function that does nothing but one jump or a few instructions, such as the class functions that
 * jump through the table of the device (kw/drivers/<class>.h). Built-in code gets the body in place: no call, no frame. A
 * loadable module calls the real function, so that it compiles no table of the firmware into its code. The header has the prototype once for both views, and the body for built-in code:
 *
 *     KW_THIN int kw_x_go(const struct kw_device *dev);
 *     #ifndef KW_MODULE_BUILD
 *     KW_THIN int kw_x_go(const struct kw_device *dev) { return KW_API(dev, struct kw_x_ops)->go(dev); }
 *     #endif
 *
 * One source file of the firmware makes the real function out of the same text (C11 6.7.4p7), with
 *
 *     extern inline __typeof__(kw_x_go) kw_x_go;
 *
 * Without that line an image where somebody takes the address of the function does not link. */
#ifdef KW_MODULE_BUILD
#define KW_THIN
#else
#define KW_THIN inline __attribute__((always_inline))
#endif

#if KW_CFG_SIM_BUS                      /* host: the object format has its own section rules */
#define KW_NOINIT
#define KW_RETAINED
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

/* Like KW_NOINIT, for what the program wants to find again after a reset without loss of power, if the chip keeps its RAM
 * then. The linker keeps it out of the last KW_BOOT_LOADER_DATA_SIZE bytes of data RAM, which every start overwrites. The
 * object needs a check value of its own: after power-on it holds random bits, and another image may have had something
 * else at its address. */
#define KW_RETAINED          KW_NOBITS(".kw_noinit.retained")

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
#if !KW_CFG_SYS_HEAP                    /* else the system heap has it: kw_malloc() */
extern uint8_t  __kw_code_free_start[], __kw_code_free_end[]; /* rest of code RAM, area of the loader included */
extern uint8_t  __kw_data_free_start[], __kw_data_free_end[]; /* rest of data RAM, below the crash record if there is one */
/* With KW_CFG_CRASH_RECORD a second piece of free data RAM, the last KW_BOOT_LOADER_DATA_SIZE bytes; empty without it. Every
 * start overwrites it: not for anything that must survive a reset. Nothing uses it unless the application does, for example as
 * a heap of its own (kw_heap_init()) or as the memory of the module loader. */
extern uint8_t  __kw_data_top_start[], __kw_data_top_end[];
#ifdef KW_DT_SHARED_RAM_BASE
extern uint8_t  __kw_shared_free_start[], __kw_shared_free_end[]; /* rest of the uncached RAM, a region of its own */
#endif
#endif
extern uint8_t  __kw_boot_share[];                            /* boot share block: the base of data RAM */
#endif

#endif /* KW_LINKER_H */
