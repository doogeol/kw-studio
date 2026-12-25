/* kw-rtos: which functions and variables of a firmware a loadable module may use.
 *
 * Two parts. The export lines KW_EXPORT...() stand in the C sources beside what they export; they cost nothing. The
 * export table is made from the lines of one image by scripts/kwmod.py; a module finds an address in it by its key. */
#ifndef KW_EXPORT_H
#define KW_EXPORT_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- the table of an image ------------------------------------------------------------------------ */
/* One exported symbol. */
typedef struct kw_export {
    uint32_t key;           /* hash of the name and of its C declaration; bit 0 is always 1 */
    const void *addr;       /* as the linker gives it: bit 0 set for Thumb code */
} kw_export_t;

/* The table, in ascending order of the keys. An image without exports has one unused entry, because C
 * has no empty arrays: only kw_export_count says how many entries count. Read-only, any context. */
extern const kw_export_t kw_export_table[];

/* Number of exports in kw_export_table. */
extern const uint32_t kw_export_count;

/* Address of the export with this key, or 0 if the firmware does not export it.
 *   key    a key with bit 0 set
 * The address is truncated to 32 bits, which matters only on the host. Any context. */
uint32_t kw_export_find(uint32_t key);

/* ---- groups --------------------------------------------------------------------------------------- */
/* Every export belongs to a group; an image chooses groups with EXPORTS of kw_add_image(): ALL, or their names without
 * KW_XG_. A group is in an image exactly when the code of its lines is, so an option or a board that leaves the code out
 * leaves the group out.
 *
 * scripts/kwmod.py reads this enum: one group per line, and the comment is the owner that the reports print. A group
 * whose comment ends in "(by name)" costs so much that ALL does not contain it: an image names it. */
enum kw_export_group {
    KW_XG_kernel = 1,       /* arch-locks */
    KW_XG_ipc,              /* arch-locks */
    KW_XG_trig,             /* arch-locks */
    KW_XG_libc,             /* tree-build */
    KW_XG_libgcc,           /* tree-build */
    KW_XG_libgcc64,         /* tree-build (by name) */
    KW_XG_libgcc64s,        /* tree-build (by name) */
    KW_XG_device,           /* dt-driver-model */
    KW_XG_device_drv,       /* dt-driver-model */
    KW_XG_clock,            /* bus-class */
    KW_XG_clock_drv,        /* bus-class */
    KW_XG_timer,            /* bus-class */
    KW_XG_timer_drv,        /* bus-class */
    KW_XG_serial,           /* bus-class */
    KW_XG_serial_drv,       /* bus-class */
    KW_XG_i2c,              /* bus-class */
    KW_XG_i2c_drv,          /* bus-class */
    KW_XG_i2c_map,          /* bus-class */
    KW_XG_spi,              /* bus-class */
    KW_XG_spi_drv,          /* bus-class */
    KW_XG_spmi,             /* bus-class */
    KW_XG_spmi_drv,         /* bus-class */
    KW_XG_dma,              /* dma */
    KW_XG_dma_drv,          /* dma */
    KW_XG_mmc,              /* emmc */
    KW_XG_mmc_drv,          /* emmc */
    KW_XG_flash,            /* bus-class */
    KW_XG_flash_prot,       /* bus-class */
    KW_XG_flash_sec,        /* bus-class */
    KW_XG_flash_cmd,        /* bus-class */
    KW_XG_flash_drv,        /* bus-class */
    KW_XG_block,            /* bus-class */
    KW_XG_block_drv,        /* bus-class */
    KW_XG_watchdog,         /* bus-class */
    KW_XG_watchdog_drv,     /* bus-class */
    KW_XG_hwlock,           /* bus-class */
    KW_XG_hwlock_drv,       /* bus-class */
    KW_XG_storage,          /* bus-class */
    KW_XG_fs,               /* file system */
    KW_XG_text,             /* native-apps */
    KW_XG_shell,            /* shell */
    KW_XG_module,           /* modules-symbols */
    KW_XG_boot,             /* boot-firmware */
    KW_XG_diag,             /* systems */
    KW_XG_app               /* the application of the firmware */
};

/* ---- export lines --------------------------------------------------------------------------------- */
/* A line stands in a C source at file scope, inside the same #if as what it exports: directly behind the function, or in
 * the block of lines at the end of the file. Never in a header, and never in the source of a driver: a module calls the
 * functions of the class. Each line ends with a semicolon and is a declaration without code or data in every build.
 *
 *   KW_EXPORT(group, sym)                  a function under its own name
 *   KW_EXPORT_AS(group, name, sym)         the function `sym` under the name `name`: modules call `name`. Both are declared
 *                                          with the same prototype
 *   KW_EXPORT_ATTR(group, name, sym, attr) `attr`: a string with words from this list:
 *                                            data         a variable
 *                                            nodecl       no declaration is looked for: assembly, helpers of the compiler,
 *                                                         functions with a va_list. The key then sees the name only
 *                                            v=N          manual version, 0 if absent: raise it when the meaning changes and
 *                                                         the declaration does not
 *                                            uses=T,...   the key also covers these types (structure tag or typedef name), an
 *                                                         opaque one as well: for the function that sets up such an object
 *                                                         in memory of the module
 *   KW_EXPORT_THIN(group, sym)             a function that built-in code has inline (KW_THIN): makes this file hold the
 *                                          real function, too, and exports it
 *   KW_EXPORT_HEADER(group, file)          the header, a string, that declares exports of the group
 *   KW_EXPORT_RULE(group, text)            a string, one of
 *                                            const NAME...     integer constants that modules compile in: their values are
 *                                                              part of every key of the group. All in one file per group
 *                                            opaque TYPE...    modules do not see the layout of these types
 *                                            nofollow TYPE...  modules never follow a pointer to these types that another
 *                                                              structure holds (answers the note abi-link)
 *
 * The compiler refuses a group that does not exist and a name that is not declared. scripts/kwmod.py refuses the rest.
 *
 * A key sees declarations and no meaning: a flag, an error code or an option that a module compiles in is seen only where a
 * const line names it. So a group names every constant of its header that callers or drivers use, and KW_CFG_TICK_HZ if one of
 * its functions takes a time in ticks (tests/tools/test_export_rules.py). */

/* For the text of KW_EXPORT_RULE(group, "const " KW_EXPORT_CODES " ..."): the error codes that the functions of drivers, file
 * system, shell and loader return. A word more changes the key of every function of these groups: name a code that is new in
 * the group that returns it. */
#define KW_EXPORT_CODES \
    "KW_OK KW_ETIMEOUT KW_EAGAIN KW_EINVAL KW_EISR KW_EPERM KW_ENOMEM KW_EBUSY KW_EEXIST KW_ENOENT KW_ENOSPC KW_EIO KW_ENODEV " \
    "KW_ENOTSUP KW_EPROT KW_ERANGE KW_EGUARD"
#ifdef KW_EXPORT_SCAN                   /* set by the export step, which only preprocesses the sources of an image */
#define KW_EXPORT(group, sym)                   __kw_export__ __FILE__ __LINE__ #group " " #sym ;
#define KW_EXPORT_AS(group, name, sym)          __kw_export__ __FILE__ __LINE__ #group " " #name " = " #sym ;
#define KW_EXPORT_ATTR(group, name, sym, attr)  __kw_export__ __FILE__ __LINE__ #group " " #name " = " #sym " " attr ;
#define KW_EXPORT_THIN(group, sym)              __kw_export__ __FILE__ __LINE__ #group " " #sym ;
#define KW_EXPORT_HEADER(group, file)           __kw_export__ __FILE__ __LINE__ #group " include " file ;
#define KW_EXPORT_RULE(group, text)             __kw_export__ __FILE__ __LINE__ #group " " text ;
#else
#define KW_EXPORT(group, sym)                   _Static_assert(sizeof(&sym) != 0 && KW_XG_##group != 0, "export")
#define KW_EXPORT_AS(group, name, sym)          _Static_assert(sizeof(&sym) != 0 && KW_XG_##group != 0, "export")
#define KW_EXPORT_ATTR(group, name, sym, attr)  _Static_assert(KW_XG_##group != 0, "export")
#define KW_EXPORT_THIN(group, sym)              extern inline __typeof__(sym) sym; KW_EXPORT(group, sym)
#define KW_EXPORT_HEADER(group, file)           _Static_assert(KW_XG_##group != 0, "export")
#define KW_EXPORT_RULE(group, text)             _Static_assert(KW_XG_##group != 0, "export")
#endif

#ifdef __cplusplus
}
#endif
#endif /* KW_EXPORT_H */
