/* kw-rtos: which memory a bus master may touch, and DMA mapping; the cache work only on a CPU with a data cache, else
 * kw/dma_map.h has it inline. Empty on the host, where the simulated bus of arch/sim defines the functions.
 *
 * Whole cache lines only, hence the alignment rule of kw_dma_map(): a line that the buffer shares with other data would
 * lose their last writes when it is invalidated. */
#include <kw/dma_map.h>
#include <kw/kw_export.h>
#include <kw/linker.h>
#include <kw/span.h>

#if !KW_CFG_SIM_BUS

int kw_dma_ram_ok(uint32_t bus, uint32_t len, enum kw_dma_dir dir)
{
    const struct kw_dma_ram *m = kw_dt_ram;

    /* The offset of an address below the RAM wraps around, to one that is beyond every size. */
    while (m->size != 0u && !kw_span_ok(bus - m->base, len, m->size))
        m++;
    if (m->size == 0u || len == 0u)
        return 0;
#if KW_CFG_STORAGE_GUARD_BUF
    /* The bytes lie in one RAM, so the sum does not wrap, or it is 0 for a RAM that ends the address space. */
    if ((dir & KW_DMA_FROM_DEVICE) != 0 && bus < (uint32_t)(uintptr_t)__kw_image_end &&
        bus + (len - 1u) >= (uint32_t)(uintptr_t)__kw_image_start)
        return 0;
#else
    (void)dir;
#endif
    return 1;
}
KW_EXPORT(device_drv, kw_dma_ram_ok);

#if KW_CFG_DMA_CACHE_LINE > 4
void kw_dma_sync_for_device(uint32_t bus, uint32_t len, enum kw_dma_dir dir)
{
    kw_barrier();
    if (dir & KW_DMA_TO_DEVICE)
        kw_arch_dcache_clean((const void *)(uintptr_t)bus, len);    /* the device reads what the CPU wrote */
    if (dir & KW_DMA_FROM_DEVICE)
        kw_arch_dcache_invalidate((void *)(uintptr_t)bus, len);     /* no dirty line may be written back over its data */
    kw_arch_mb();
}
KW_EXPORT(device_drv, kw_dma_sync_for_device);

void kw_dma_sync_for_cpu(uint32_t bus, uint32_t len, enum kw_dma_dir dir)
{
    kw_arch_mb();
    if (dir & KW_DMA_FROM_DEVICE)
        kw_arch_dcache_invalidate((void *)(uintptr_t)bus, len);     /* the CPU reads memory, not a stale copy */
    kw_barrier();
}
KW_EXPORT(device_drv, kw_dma_sync_for_cpu);

void kw_dma_unmap(const void *buf, uint32_t len, enum kw_dma_dir dir, uint32_t bus)
{
    (void)buf;
    kw_dma_sync_for_cpu(bus, len, dir);
}
KW_EXPORT(device_drv, kw_dma_unmap);
#endif

int kw_dma_map(const void *buf, uint32_t len, enum kw_dma_dir dir, uint32_t *bus)
{
    if ((((uintptr_t)buf | len) & (KW_DMA_ALIGN - 1u)) != 0u ||
        !kw_span_mem(buf, len) || !kw_dma_ram_ok((uint32_t)(uintptr_t)buf, len, dir))
        return KW_EINVAL;
    *bus = (uint32_t)(uintptr_t)buf;
    kw_dma_sync_for_device(*bus, len, dir);
    return KW_OK;
}
KW_EXPORT(device_drv, kw_dma_map);

#endif
