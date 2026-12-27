/* kw-rtos: which memory a bus master may touch, and DMA mapping; the cache work only on a CPU with a data cache, else
 * kw/dma_map.h has it inline. Empty on the host, where the simulated bus of arch/sim defines the functions.
 *
 * Whole cache lines only, hence the alignment rule of kw_dma_map(): a line that the buffer shares with other data would
 * lose their last writes when it is invalidated.
 * kw-rtos에서 버스 마스터가 접근할 수 있는 메모리와 DMA 매핑을 처리한다. 데이터 캐시가 있는 CPU만 여기서 캐시를 처리하며
 * 없으면 kw/dma_map.h에서 인라인으로 처리한다. 호스트에서는 arch/sim의 모의 버스가 함수를 정의하므로 여기는 비어 있다. 버퍼가
 * 다른 데이터와 캐시 라인을 공유하면 무효화할 때 다른 데이터의 최신 쓰기도 사라진다. 그래서 캐시 라인 전체만 다루도록
 * kw_dma_map()의 정렬 규칙을 둔다. */
#include <kw/dma_map.h>
#include <kw/kw_export.h>
#include <kw/linker.h>
#include <kw/span.h>

#if !KW_CFG_SIM_BUS

int kw_dma_ram_ok(uint32_t bus, uint32_t len, enum kw_dma_dir dir)
{
    const struct kw_dma_ram *m = kw_dt_ram;

    /* The offset of an address below the RAM wraps around, to one that is beyond every size.
     * RAM보다 낮은 주소의 오프셋은 정수 범위를 돌아 어떤 크기보다도 큰 값이 된다. */
    while (m->size != 0u && !kw_span_ok(bus - m->base, len, m->size))
        m++;
    if (m->size == 0u || len == 0u)
        return 0;
#if KW_CFG_STORAGE_GUARD_BUF
    /* The bytes lie in one RAM, so the sum does not wrap, or it is 0 for a RAM that ends the address space.
     * 바이트가 모두 같은 RAM에 있으므로 합이 넘치지 않는다. RAM이 주소 공간 끝까지 차면 합은 0이다. */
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
        kw_arch_dcache_clean((const void *)(uintptr_t)bus, len);    /* the device reads what the CPU wrote
             * 장치가 CPU에서 쓴 값을 읽는다. */
    if (dir & KW_DMA_FROM_DEVICE)
        kw_arch_dcache_invalidate((void *)(uintptr_t)bus, len);     /* no dirty line may be written back over its data
             * 수정된 캐시 라인이 장치의 데이터 위에 다시 기록되면 안 된다. */
    kw_arch_mb();
}
KW_EXPORT(device_drv, kw_dma_sync_for_device);

void kw_dma_sync_for_cpu(uint32_t bus, uint32_t len, enum kw_dma_dir dir)
{
    kw_arch_mb();
    if (dir & KW_DMA_FROM_DEVICE)
        kw_arch_dcache_invalidate((void *)(uintptr_t)bus, len);     /* the CPU reads memory, not a stale copy
             * CPU가 오래된 사본 대신 메모리를 읽는다. */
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
