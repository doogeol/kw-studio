/* kw-rtos: DMA mapping on a CPU with a data cache. Empty in every other build: kw/dma_map.h has the inline form, and
 * on the host the simulated bus of arch/sim defines the functions.
 *
 * Whole cache lines only, hence the alignment rule of kw_dma_map(): a line that the buffer shares with other data would
 * lose their last writes when it is invalidated. */
#include "kw/dma_map.h"
#include "kw/kw_export.h"

#if KW_CFG_DMA_CACHE_LINE > 4 && !KW_CFG_SIM_BUS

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

int kw_dma_map(const void *buf, uint32_t len, enum kw_dma_dir dir, uint32_t *bus)
{
    if ((((uintptr_t)buf | len) & (KW_DMA_ALIGN - 1u)) != 0u || len == 0u)
        return KW_EINVAL;
    *bus = (uint32_t)(uintptr_t)buf;
    kw_dma_sync_for_device(*bus, len, dir);
    return KW_OK;
}
KW_EXPORT(device_drv, kw_dma_map);

void kw_dma_unmap(const void *buf, uint32_t len, enum kw_dma_dir dir, uint32_t bus)
{
    (void)buf;
    kw_dma_sync_for_cpu(bus, len, dir);
}
KW_EXPORT(device_drv, kw_dma_unmap);

#endif
