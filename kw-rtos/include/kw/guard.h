/* kw-rtos storage guard: what happens when the LAST check before an address leaves for a storage device refuses it.
 *
 * Storage code checks a request several times, in different places and against different copies of the limit (kw/span.h):
 *
 *   L1  attach   the capacity, from two sources; it is stored plain and sealed        the device is refused
 *   L2  entry    first lines of a driver function, in the units of its caller         KW_EINVAL
 *   L3  window   partition, slot, file system: inside their own piece                 KW_EINVAL
 *   L4  issue    directly before the command, memcpy() or DMA start: what the device  KW_EGUARD
 *                will see, against the sealed limit and that of the command format
 *
 * The memory side of a transfer has three checks of its own:
 *
 *   M1  entry    the buffer of a read, kw_guard_dest()                                KW_EINVAL
 *   M2  map      kw_dma_map(): RAM that the device reaches, not the running code      KW_EINVAL: bounce buffer or PIO
 *   M3  issue    before the start of the bus master: the bytes that it was given      KW_EGUARD
 *
 * L4 or M3 meets a bad request only when a layer above it is broken or memory is corrupt. That is no mistake of a caller: it is a
 * trip. The first one is kept, all are counted, and from then on every write and erase of all storage is refused until the
 * next reset (KW_CFG_STORAGE_GUARD_LATCH); reads go on, so that the system can still report and be repaired.
 *
 * Component guard. A set with storage code gets it by itself (cmake/kw_image.cmake). Needs no driver model and no kernel. */
#ifndef KW_GUARD_H
#define KW_GUARD_H

#include <stdint.h>
#include <kw/kw_config.h>
#include <kw/kw_err.h>
#include <kw/span.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Which check has tripped. The numbers stay: they may be read from a record of an older image. */
#define KW_GUARD_SITE_NONE      0u
#define KW_GUARD_SITE_SEAL      1u  /* a sealed limit is broken; start, count: the request. Reads are refused, too */
#define KW_GUARD_SITE_NOR       2u  /* drivers/flash/spi_nor.c; bytes */
#define KW_GUARD_SITE_SPINOR    3u  /* drivers/flash/spinor_cb.c; bytes */
#define KW_GUARD_SITE_EMMC      4u  /* subsys/emmc; blocks */
#define KW_GUARD_SITE_EMMC_CARD 5u  /* the card itself called an accepted address out of range; blocks */
#define KW_GUARD_SITE_MMC_HOST  6u  /* drivers/mmc: the descriptors are not those of the request; bytes */
#define KW_GUARD_SITE_RAMDEV    7u  /* drivers/block/ramdev.c; bytes */
#define KW_GUARD_SITE_RAMDISK   8u  /* drivers/block/ramdisk.c; bytes */
#define KW_GUARD_SITE_DMA       9u  /* a bus master and memory; address, bytes */

struct kw_guard_trip {              /* 16 bytes, one in the image */
    uint32_t trips;                 /* since the start; stops at 0xFFFFFFFF */
    uint32_t start, count;          /* of the first trip, in the units of the site */
    uint16_t site;                  /* of the first trip, KW_GUARD_SITE_* */
    uint8_t  latched;               /* 1: writes and erases of all storage are refused until the next reset */
    uint8_t  reserved;
};

/* An issue check has failed: records the first trip, counts all, latches, calls kw_guard_hook(). Returns KW_EGUARD, for the
 * caller to return. With KW_CFG_STORAGE_GUARD=1 it does nothing but that. Any context in which a driver runs. */
int kw_guard_trip(uint32_t site, uint32_t start, uint32_t count);

/* 1 if a storage read may put len bytes at buf: they do not reach around the end of the address space, and none of them lies in
 * the load image of the running firmware (KW_CFG_STORAGE_GUARD_BUF): it runs from RAM, and nobody reads a medium into it on
 * purpose. The entry check of every storage read. Any context. */
#if KW_CFG_STORAGE_GUARD_BUF
int kw_guard_dest(const void *buf, uint32_t len);
#if KW_CFG_SIM_BUS
extern uintptr_t kw_guard_code[2];  /* host: a test says where the code lies, first and behind the last byte; 0, 0: nowhere */
#endif
#else
static inline int kw_guard_dest(const void *buf, uint32_t len) { return kw_span_mem(buf, len); }
#endif

/* A copy of the record; all 0: no trip so far, or KW_CFG_STORAGE_GUARD=1. While a first trip is being recorded on another
 * core its site may still read as 0. Any context. */
void kw_guard_get(struct kw_guard_trip *out);

/* Called at every trip with the record, after it was written. Weak, does nothing: an application may define its own, to log or
 * to stop the system with kw_fatal_hook(). Runs in the context of the request with the locks of its driver held: it calls
 * no storage function. */
void kw_guard_hook(const struct kw_guard_trip *t);

/* 1 after a trip: the entry of every write and erase then returns KW_EGUARD. Always 0 without KW_CFG_STORAGE_GUARD_LATCH. Any
 * context. */
#if KW_CFG_STORAGE_GUARD_LATCH
extern struct kw_guard_trip kw_guard_record;        /* private: kw_guard_get() */
static inline int kw_guard_latched(void) { return *(volatile const uint8_t *)&kw_guard_record.latched != 0u; }
#else
static inline int kw_guard_latched(void) { return 0; }
#endif

/* ---- for storage code: a check that belongs to a layer ----------------------------------------------------------------
 *
 *     if (!KW_GUARD_CHECK(RAMDISK_L2, kw_span_ok(off, size, block_size)))
 *         return KW_EINVAL;
 *
 * In a firmware this is the condition and nothing else. On the host it also counts the refusals of the layer, and a test build
 * can take out one layer (KW_GUARD_MUT) to show that another one still stops the request and that a test notices the loss.
 * A package that adds a layer adds its name here, in front of KW_GUARD_LAYERS. */
#if KW_CFG_SIM_BUS
enum kw_guard_layer {
    KW_GUARD_LATCH,                                                     /* the refusal of writes after a trip */
    KW_GUARD_SEAL,                                                      /* kw_seal_ok() of every issue check */
    KW_GUARD_SPINOR_L1, KW_GUARD_SPINOR_L2, KW_GUARD_SPINOR_L4,         /* spinor_cb.c */
    KW_GUARD_RAMDISK_L1, KW_GUARD_RAMDISK_L2, KW_GUARD_RAMDISK_L4,      /* ramdisk.c */
    KW_GUARD_FS_L1, KW_GUARD_FS_L3,                                     /* kw_fs.c: superblock, block device below littlefs */
    KW_GUARD_NOR_L1, KW_GUARD_NOR_L2, KW_GUARD_NOR_L4,                  /* spi_nor.c */
    KW_GUARD_NOR_SEC,                                                   /* spi_nor.c: a security register that nobody has opened */
    KW_GUARD_EMMC_L1, KW_GUARD_EMMC_READ2,                              /* subsys/emmc: SEC_COUNT against CSD, EXT_CSD read twice */
    KW_GUARD_EMMC_BUF, KW_GUARD_EMMC_L2, KW_GUARD_EMMC_L4,              /* buffer, entry, issue */
    KW_GUARD_EMMC_CARD,                                                 /* the device refuses an address that both have accepted */
    KW_GUARD_MEM_M1,                                                    /* kw_guard_dest() at the entry of a storage read */
    KW_GUARD_DMA_M2,                                                    /* kw_dma_map(), here that of arch/sim */
    KW_GUARD_DMA_M3, KW_GUARD_SPI_DMA_M3, KW_GUARD_MMC_M3,              /* dma_core.c, spi_dma.c, the hosts of drivers/mmc */
    KW_GUARD_LAYERS
};
#define KW_GUARD_BIT(layer) (1ull << KW_GUARD_##layer)
#ifndef KW_GUARD_MUT                                /* the layers that are missing, KW_GUARD_BIT() of each */
#define KW_GUARD_MUT 0ull
#endif
extern uint32_t kw_guard_seen[KW_GUARD_LAYERS];     /* refusals by layer since the start; a test may clear them */
void kw_guard_refusal(enum kw_guard_layer layer);
static inline int kw_guard_check(enum kw_guard_layer layer, int ok)
{
    if (ok || ((KW_GUARD_MUT) >> layer & 1u) != 0u)
        return 1;
    kw_guard_refusal(layer);
    return 0;
}
#define KW_GUARD_CHECK(layer, ok) kw_guard_check(KW_GUARD_##layer, (ok))
#else
#ifdef KW_GUARD_MUT
#error "KW_GUARD_MUT takes a storage guard out: it is for host tests only"
#endif
#define KW_GUARD_CHECK(layer, ok) (ok)
#endif

#ifdef __cplusplus
}
#endif

#endif /* KW_GUARD_H */
