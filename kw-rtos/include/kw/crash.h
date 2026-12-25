/* kw-rtos crash record: cause, registers and a piece of the stack of a crash, at a place in data RAM that every image of a chip
 * finds after a warm reset, and a count of the abnormal starts in a row (KW_CFG_CRASH_RECORD, needs KW_CFG_IMAGE_INFO).
 *
 * The area ends 4096 bytes below the end of data RAM, at KW_CRASH_TOP. The record is a struct kw_crash_head, registers, stack
 * words and a struct kw_crash_tail, whose last byte is the one below KW_CRASH_TOP. */
#ifndef KW_CRASH_H
#define KW_CRASH_H

#include <stddef.h>
#include <stdint.h>
#include <kw/kw_config.h>
#include <kw/kw_err.h>
#if KW_CFG_CRASH_RECORD
#include <kw/kw_fault.h>
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* Causes; `code` of the record says more. */
#define KW_CRASH_FAULT        1u    /* CPU fault in a thread of the firmware; code = vector */
#define KW_CRASH_FAULT_MODULE 2u    /* CPU fault in code of a loaded module; code = vector */
#define KW_CRASH_FAULT_FATAL  3u    /* CPU fault that cannot be survived (handler, kernel, no frame); code = vector */
#define KW_CRASH_FATAL        4u    /* kw_fatal_hook(); code = its code (kw/kw.h and the lists of the areas) */
#define KW_CRASH_SUPERVISION  5u    /* a supervised client did not check in; code = client id, name = its name */
#define KW_CRASH_PANIC        6u    /* kw_recovery_panic(); name = reason, aux[0] = value */
/* Bits of `flags`. */
#define KW_CRASH_F_FRAME      0x01u /* registers are valid */
#define KW_CRASH_F_THREAD     0x02u /* thread code, not a handler */
#define KW_CRASH_F_OVERFLOW   0x04u /* the thread ran out of stack (no stack excerpt is taken) */
#define KW_CRASH_F_RECOVER    0x08u /* ending the thread was possible */
#define KW_CRASH_F_TRIAL      0x10u /* a stage of the start ran on trial (fw_how or bl1_how is 2) */
#define KW_CRASH_F_LATER      0x20u /* not the first crash of its run: it replaced the record of a survived one */
/* `magic` of the tail; anything else: no record. */
#define KW_CRASH_NEW          0x5243574Bu   /* "KWCR": a record that nobody has stored yet */
#define KW_CRASH_SAVED        0xADBCA8B4u   /* ~KW_CRASH_NEW, every bit differs: copied to the partition "crash" */
/* Limits of `size`. */
#define KW_CRASH_MIN          64u
#define KW_CRASH_MAX          1024u

/* The first 52 bytes of a record. */
struct kw_crash_head {
    uint8_t  build_id[8];           /*  0  first 8 bytes of kw_build_id() */
    uint32_t kw_version;            /*  8  KW_VERSION_NUMBER */
    uint32_t image_version;         /* 12  KW_CFG_BOOT_VERSION */
    uint32_t time;                  /* 16  kw_arch_time_us() >> 10: units of 1.024 ms since the start */
    uint32_t thread;                /* 20  address of the thread object, 0 none */
    char     name[12];              /* 24  thread name, client name or panic reason; cut, filled up with NUL */
    uint8_t  cause;                 /* 36  KW_CRASH_* */
    uint8_t  code;                  /* 37  see the causes */
    uint8_t  core;                  /* 38 */
    uint8_t  flags;                 /* 39  KW_CRASH_F_* */
    uint8_t  action;                /* 40  KW_RECOVER_* that was taken (kw/recovery.h), 0xFF not recorded */
    uint8_t  nregs;                 /* 41  32-bit words of registers behind this head */
    uint8_t  nstack;                /* 42  32-bit words of stack behind the registers */
    uint8_t  resets;                /* 43  abnormal starts in a row before this one */
    uint32_t aux[2];                /* 44  belongs to the cause */
};
/* The 16 bytes below KW_CRASH_TOP: at the same place in every image of a chip. */
struct kw_crash_tail {
    uint16_t size;                  /* -16 bytes of the record, from its head to the magic: 64..1024, a multiple of 4 */
    uint8_t  format;                /* -14 1 */
    uint8_t  arch;                  /* -13 1 Arm (registers as in kw_fault_info_t), 2 RISC-V, 127 host */
    uint32_t crc;                   /* -12 kw_crc32() of the size - 8 bytes before this word */
    uint32_t magic;                 /*  -8 KW_CRASH_NEW or KW_CRASH_SAVED */
    uint32_t ledger;                /*  -4 0x4B << 24 | counted << 23 | age << 16 | n << 8 | check. n: abnormal starts in a row.
                                     *     age: starts since the record was sealed: 0 this run, 1 the run before, 127 older or
                                     *     unknown. check: makes the low three bytes add up to 0xFF modulo 256. No part of the
                                     *     record */
};

#if KW_CFG_CRASH_RECORD
/* The first address behind the area. */
#if KW_CFG_SIM_BUS                  /* host: an array that every test program has, for the largest record */
extern uint32_t kw_crash_host_area[KW_CRASH_MAX / 4u + 1u];
#define KW_CRASH_TOP ((uintptr_t)kw_crash_host_area + sizeof(kw_crash_host_area))
#else
#define KW_CRASH_TOP ((uintptr_t)(KW_DT_DATA_RAM_BASE + KW_DT_DATA_RAM_SIZE - 4096u))
#endif
/* The record in RAM, or NULL if there is none (magic, size or CRC wrong). *size, which may be NULL, gets its bytes. The
 * record of ANY image of this chip is found, whatever its KW_CFG_CRASH_SIZE. Any context. */
const struct kw_crash_head *kw_crash_get(uint32_t *size);
/* Forgets the record in RAM and, with KW_CFG_CRASH_SAVE, the one in the partition. KW_OK, or the result of the partition
 * call: the record in RAM is gone in every case, the copy may still be there. Thread; with KW_CFG_CRASH_SAVE it blocks for
 * an erase. */
int kw_crash_clear(void);
/* Writes the record of a CPU fault: the 14 words of *info before its member `thread`, then stack words from info->sp upwards
 * as far as they fit and lie in data RAM. Returns at once while a record of this run that ends the run stands, or while
 * another core is writing. Takes no lock, uses no atomic operation, reads no device. Fault handler only: kw_fault_handle()
 * calls it before kw_fault_hook(). */
void kw_crash_capture_fault(const kw_fault_info_t *info);
/* Writes a record without registers; the same rule for a record that stands.
 *   cause, code  KW_CRASH_* and what belongs to it
 *   thread       may be NULL
 *   name         NULL: the name of the thread
 *   aux0, aux1   the words aux[] of the record
 * Any context, fault handlers included, also with the kernel lock held and before kw_diag_init(). Called by the kernel's
 * weak kw_fatal_hook(), by supervision and by kw_recovery_panic(); an application with a kw_fatal_hook() of its own calls it
 * itself. */
void kw_crash_capture(uint32_t cause, uint32_t code, const kw_thread_t *thread, const char *name,
                      uint32_t aux0, uint32_t aux1);
/* Notes the action (KW_RECOVER_*) in the record of this run and renews its CRC. KW_RECOVER_KILL and KW_RECOVER_UNLOAD mark the
 * crash as survived: a later one may then replace the record. Without a record of this run, or on a core that did not write it
 * while another core owns the area, nothing is noted; an action that ends the run (KW_RECOVER_RESET, KW_RECOVER_HALT) then
 * counts the run as an abnormal start, once. With KW_RECOVER_RESET and KW_RECOVER_HALT it also waits, for a limited time, until
 * no other core is in the middle of a record: a reset would leave none. Contexts as kw_crash_capture(). */
void kw_crash_set_action(uint32_t action);
/* The start of a run: brings the ledger up to date. abnormal_reset: the reset reason is watchdog or lock-up. A crash that was
 * counted when it was captured is not counted twice; an abnormal reset without a record counts one; any other start sets the
 * count to 0. A record that is found becomes one run older. Returns the count, 0..255. Boot, core 0, before another core
 * runs; once, by kw_diag_init(). */
uint32_t kw_crash_boot(uint32_t abnormal_reset);
/* Abnormal starts in a row as of now, 0..255. Any context. */
uint32_t kw_crash_resets(void);
/* The system works: the count becomes 0. The application calls it where it calls kw_update_confirm(). Any context. */
void kw_crash_healthy(void);
#if KW_CFG_CRASH_SAVE               /* needs a partition labelled "crash" and KW_CFG_STORAGE */
/* Once the storage devices are ready: a record in RAM that is KW_CRASH_NEW is written to the partition and becomes
 * KW_CRASH_SAVED when the copy is complete, so a reset during the write loses nothing. If RAM holds none, because power was
 * lost, the saved one is read back, by way of KW_CFG_CRASH_SIZE bytes of the caller's stack; a crash meanwhile keeps its own
 * record. The magic inside the copy says nothing.
 * There is one copy. A loss of power between the start of the erase and the end of the write leaves no record at all: the new one
 * was in RAM, the old one was to be replaced. An eMMC with KW_CFG_CRASH_SIZE=512 and KW_CFG_EMMC_RELIABLE=1 keeps the old or
 * gets the new.
 * KW_OK, also when there was nothing to do; KW_EINVAL: KW_CFG_CRASH_SIZE is no multiple of the partition's unit; KW_ENOSPC: the record in RAM comes from an image with
 * a larger KW_CFG_CRASH_SIZE, it stays there and the partition as it is; else the result of the partition call. Thread; blocks
 * for an erase and a write. */
int kw_crash_sync(void);
#endif

#else   /* only what an application calls in its normal course; whoever writes records has decided to have the option */
static inline const struct kw_crash_head *kw_crash_get(uint32_t *size) { (void)size; return NULL; }
static inline int kw_crash_clear(void) { return KW_OK; }
static inline uint32_t kw_crash_resets(void) { return 0u; }
static inline void kw_crash_healthy(void) { }
#endif

#ifdef __cplusplus
}
#endif

#endif /* KW_CRASH_H */
