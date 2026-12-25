/* kw-rtos: buffers shared with a device that masters the bus (DMA controller, eMMC host ...).
 *
 * A driver never gives such a device a C pointer: it maps the buffer, programs the returned bus address, and unmaps the
 * buffer when the transfer is over. Between map and unmap the buffer belongs to the device: the CPU neither reads nor
 * writes it, except between kw_dma_sync_for_cpu() and the next kw_dma_sync_for_device().
 *
 * Order: write descriptors and data; kw_dma_map() or kw_dma_sync_for_device(); then the register write that starts the
 * transfer. All four calls are full memory barriers in every build and may be called in any context, also
 * before kw_kernel_init(). Unmap on every path, after the hardware has stopped: done, error, time-out. */
#ifndef KW_DMA_MAP_H
#define KW_DMA_MAP_H

#include <stdint.h>
#include <kw/kw_config.h>
#include <kw/kw_arch.h>         /* kw_barrier(), kw_arch_mb() */
#include <kw/kw_err.h>

/* Who reads and who writes the buffer while it is mapped. */
enum kw_dma_dir {
    KW_DMA_TO_DEVICE     = 1,   /* the device reads the buffer */
    KW_DMA_FROM_DEVICE   = 2,   /* the device writes the buffer */
    KW_DMA_BIDIRECTIONAL = 3    /* both (descriptor tables the device updates) */
};

/* Start and length of every mapped buffer are multiples of this many bytes, on the host by the rule of the target it
 * stands for: a driver takes the same decision (DMA or bounce buffer) in both. */
#define KW_DMA_ALIGN ((uint32_t)KW_CFG_DMA_CACHE_LINE)

/* A RAM that every bus master reaches. The table is generated from the memory nodes of the devicetree, without those with
 * kw,no-dma, and ends with a row of size 0. */
struct kw_dma_ram { uint32_t base, size; };
extern const struct kw_dma_ram kw_dt_ram[];

/* 1 if a device may read (KW_DMA_TO_DEVICE) or write (any other dir) the len bytes at bus address `bus`: they lie in one RAM of
 * kw_dt_ram[], and what is written is not the load image of the running firmware: its code runs from RAM, and one wrong transfer
 * would destroy it (KW_CFG_STORAGE_GUARD_BUF). len 0: 0. Asked twice, by code that shares nothing but this function: by
 * kw_dma_map(), and by whoever starts the transfer. The code of loadable modules is not known here. On the host the bytes have to
 * lie in one live mapping of that direction. Any context. */
int  kw_dma_ram_ok(uint32_t bus, uint32_t len, enum kw_dma_dir dir);

/* Gives `len` bytes at `buf` to the device; *bus = address for its registers and descriptors. KW_OK; KW_EINVAL (buf or
 * len not a multiple of KW_DMA_ALIGN, len 0, or memory that kw_dma_ram_ok() refuses, a ROM for example): nothing is mapped, the
 * driver uses its own aligned bounce buffer or no DMA. Host only: KW_ENOMEM (16 live mappings). */
int  kw_dma_map(const void *buf, uint32_t len, enum kw_dma_dir dir, uint32_t *bus);
#if KW_CFG_SIM_BUS || KW_CFG_DMA_CACHE_LINE > 4
/* Takes the buffer back, before the CPU reads what the device has written. The same buf, len and dir as in the call of
 * kw_dma_map(), and the bus address it returned. */
void kw_dma_unmap(const void *buf, uint32_t len, enum kw_dma_dir dir, uint32_t bus);
/* For a buffer that stays mapped: the CPU has finished writing, the device may use this part again. `bus`, `len`: any part
 * of the mapping, multiples of KW_DMA_ALIGN; dir as mapped. */
void kw_dma_sync_for_device(uint32_t bus, uint32_t len, enum kw_dma_dir dir);
/* For a buffer that stays mapped: before the CPU reads or changes this part. Arguments as above. */
void kw_dma_sync_for_cpu(uint32_t bus, uint32_t len, enum kw_dma_dir dir);
#else
/* Without a data cache: these calls inline. A bus address is the address, and what is left are the barriers. */
static inline void kw_dma_sync_for_device(uint32_t bus, uint32_t len, enum kw_dma_dir dir)
{
    (void)bus; (void)len; (void)dir;
    kw_barrier();
    kw_arch_mb();
}
static inline void kw_dma_sync_for_cpu(uint32_t bus, uint32_t len, enum kw_dma_dir dir)
{
    kw_dma_sync_for_device(bus, len, dir);
}
static inline void kw_dma_unmap(const void *buf, uint32_t len, enum kw_dma_dir dir, uint32_t bus)
{
    (void)buf;
    kw_dma_sync_for_cpu(bus, len, dir);
}
#endif

/* `size` bytes, rounded up to a length that can be mapped. */
#define KW_DMA_SIZE(size)       (((size) + KW_DMA_ALIGN - 1u) & ~(KW_DMA_ALIGN - 1u))
/* Defines a buffer that can be mapped, aligned and padded: static KW_DMA_BUF(name, 512); or as a member of the data of
 * a device. */
#define KW_DMA_BUF(name, size)  uint8_t name[KW_DMA_SIZE(size)] __attribute__((aligned(KW_CFG_DMA_CACHE_LINE)))

#endif /* KW_DMA_MAP_H */
