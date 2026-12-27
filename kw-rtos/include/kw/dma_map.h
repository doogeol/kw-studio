/**
 * @file
 * \~english @brief kw-rtos: buffers shared with a device that masters the bus (DMA controller, eMMC host ...).
 *
 *           A driver never gives such a device a C pointer: it maps the buffer, programs the returned bus address, and unmaps the
 *           buffer when the transfer is over. Between map and unmap the buffer belongs to the device: the CPU neither reads nor
 *           writes it, except between kw_dma_sync_for_cpu() and the next kw_dma_sync_for_device().
 *
 *           Order: write descriptors and data; kw_dma_map() or kw_dma_sync_for_device(); then the register write that starts the
 *           transfer. All four calls are full memory barriers in every build and may be called in any context, also before
 *           kw_kernel_init(). Unmap on every path, after the hardware has stopped: done, error, time-out.
 * \~korean  @brief kw-rtos에서 버스 마스터 장치(DMA 컨트롤러, eMMC 호스트 등)와 공유하는 버퍼다.
 *           드라이버는 장치에 C 포인터를 직접 넘기지 않는다. 버퍼를 매핑하고 반환된 버스 주소를 설정한 뒤 전송이 끝나면 매핑을
 *           해제한다. 매핑 중에는 장치가 버퍼를 소유한다. kw_dma_sync_for_cpu()와 다음 kw_dma_sync_for_device() 사이를 제외하고
 *           CPU는 버퍼를 읽거나 쓰지 않는다. 디스크립터와 데이터를 쓴 다음 kw_dma_map() 또는 kw_dma_sync_for_device()를 호출하고
 *           전송을 시작하는 레지스터에 쓴다. 네 함수는 모든 빌드에서 완전한 메모리 배리어이며 kw_kernel_init() 전을 포함해 어떤
 *           문맥에서도 호출할 수 있다. 완료, 오류, 시간 초과 등 모든 경로에서 하드웨어가 멈춘 뒤 매핑을 해제한다.
 */
#ifndef KW_DMA_MAP_H
#define KW_DMA_MAP_H

#include <stdint.h>
#include <kw/kw_config.h>
#include <kw/kw_arch.h>         /* kw_barrier(), kw_arch_mb() / kw_barrier()와 kw_arch_mb()용이다. */
#include <kw/kw_err.h>

/**
 * \~english @brief Who reads and who writes the buffer while it is mapped.
 * \~korean  @brief 매핑 중 누가 버퍼를 읽고 쓰는지 나타낸다.
 */
enum kw_dma_dir {
    KW_DMA_TO_DEVICE     = 1,   /**<
         * \~english @brief the device reads the buffer
         * \~korean  @brief 장치가 버퍼를 읽는다.
         */
    KW_DMA_FROM_DEVICE   = 2,   /**<
         * \~english @brief the device writes the buffer
         * \~korean  @brief 장치가 버퍼에 쓴다.
         */
    KW_DMA_BIDIRECTIONAL = 3    /**<
         * \~english @brief both (descriptor tables the device updates)
         * \~korean  @brief 둘 다 한다.
         *           장치가 갱신하는 디스크립터 테이블 등이다.
         */
};

/**
 * \~english @brief Start and length of every mapped buffer are multiples of this many bytes, on the host by the rule of the
 *           target it stands for: a driver takes the same decision (DMA or bounce buffer) in both.
 * \~korean  @brief 모든 매핑 버퍼의 시작 주소와 길이는 이 바이트 수의 배수다.
 *           호스트도 모사하는 타깃의 규칙을 따르므로 드라이버가 양쪽에서 같은 선택(DMA 또는 바운스 버퍼)을 한다.
 */
#define KW_DMA_ALIGN ((uint32_t)KW_CFG_DMA_CACHE_LINE)

/**
 * \~english @brief A RAM that every bus master reaches.
 *           The table is generated from the memory nodes of the devicetree, without those with kw,no-dma, and ends with a row of
 *           size 0.
 * \~korean  @brief 모든 버스 마스터가 접근할 수 있는 RAM이다.
 *           devicetree의 메모리 노드에서 kw,no-dma가 붙은 노드를 빼고 테이블을 생성하며 크기가 0인 행으로 끝난다.
 */
struct kw_dma_ram { uint32_t base, size; };
extern const struct kw_dma_ram kw_dt_ram[];

/**
 * \~english @brief 1 if a device may read (KW_DMA_TO_DEVICE) or write (any other dir) the len bytes at bus address `bus`: they
 *           lie in one RAM of kw_dt_ram[], and what is written is not the load image of the running firmware: its code
 *           runs from RAM, and one wrong transfer would destroy it (KW_CFG_STORAGE_GUARD_BUF).
 *           len 0: 0. Asked twice, by code that shares nothing but this function: by kw_dma_map(), and by whoever starts the
 *           transfer. The code of loadable modules is not known here. On the host the bytes have to lie in one live mapping of
 *           that direction. Any context.
 * \~korean  @brief 장치가 버스 주소 `bus`부터 len바이트를 읽거나(KW_DMA_TO_DEVICE) 쓸 수 있으면(그 밖의 dir) 1이다.
 *           범위 전체가 kw_dt_ram[]의 한 RAM 안에 있고 쓰는 부분은 실행 중인 펌웨어의 로드 이미지와 겹치면 안 된다. 코드가
 *           RAM에서 실행되므로 한 번의 잘못된 전송으로 손상될 수 있다(KW_CFG_STORAGE_GUARD_BUF). len이 0이면 0이다. 이 함수
 *           외에는 공유하는 코드가 없는 두 곳인 kw_dma_map()과 전송을 시작하는 쪽에서 각각 검사한다. 동적 로드 모듈의 코드 위치는
 *           여기서 알 수 없다. 호스트에서는 전체 범위가 해당 방향으로 현재 유효한 매핑 하나 안에 있어야 한다. 어떤 실행
 *           문맥에서도 호출할 수 있다.
 */
int  kw_dma_ram_ok(uint32_t bus, uint32_t len, enum kw_dma_dir dir);

/**
 * \~english @brief Gives `len` bytes at `buf` to the device; *bus = address for its registers and descriptors.
 *           KW_OK; KW_EINVAL (buf or len not a multiple of KW_DMA_ALIGN, len 0, or memory that kw_dma_ram_ok() refuses, a ROM for
 *           example): nothing is mapped, the driver uses its own aligned bounce buffer or no DMA. Host only: KW_ENOMEM (16 live
 *           mappings).
 * \~korean  @brief `buf`부터 `len`바이트를 장치에 넘기고 *bus에 레지스터와 디스크립터에 쓸 주소를 넣는다.
 *           성공하면 KW_OK다. buf나 len이 KW_DMA_ALIGN의 배수가 아니거나 len이 0이거나 ROM처럼 kw_dma_ram_ok()가 거부한 메모리면
 *           KW_EINVAL이다. 이때 아무것도 매핑하지 않으며 드라이버가 자체 정렬된 바운스 버퍼를 쓰거나 DMA를 쓰지 않는다.
 *           호스트에서만 유효한 매핑이 16개면 KW_ENOMEM이다.
 */
int  kw_dma_map(const void *buf, uint32_t len, enum kw_dma_dir dir, uint32_t *bus);
#if KW_CFG_SIM_BUS || KW_CFG_DMA_CACHE_LINE > 4
/**
 * \~english @brief Takes the buffer back, before the CPU reads what the device has written.
 *           The same buf, len and dir as in the call of kw_dma_map(), and the bus address it returned.
 * \~korean  @brief 장치가 쓴 내용을 CPU가 읽기 전에 버퍼를 돌려받는다.
 *           kw_dma_map()에 넘긴 것과 같은 buf, len, dir과 그 호출이 반환한 버스 주소를 쓴다.
 */
void kw_dma_unmap(const void *buf, uint32_t len, enum kw_dma_dir dir, uint32_t bus);
/**
 * \~english @brief For a buffer that stays mapped: the CPU has finished writing, the device may use this part again.
 *           `bus`, `len`: any part of the mapping, multiples of KW_DMA_ALIGN; dir as mapped.
 * \~korean  @brief 매핑을 유지하는 버퍼에서 CPU가 쓰기를 끝내 장치가 이 부분을 다시 사용할 수 있게 한다.
 *           `bus`와 `len`은 매핑 안의 임의 구간을 지정하며 KW_DMA_ALIGN의 배수다. dir은 매핑할 때와 같다.
 */
void kw_dma_sync_for_device(uint32_t bus, uint32_t len, enum kw_dma_dir dir);
/**
 * \~english @brief For a buffer that stays mapped: before the CPU reads or changes this part.
 *           Arguments as above.
 * \~korean  @brief 매핑을 유지하는 버퍼에서 CPU가 이 부분을 읽거나 바꾸기 전에 호출한다.
 *           인자는 위와 같다.
 */
void kw_dma_sync_for_cpu(uint32_t bus, uint32_t len, enum kw_dma_dir dir);
#else
/**
 * \~english @brief Without a data cache: these calls inline.
 *           A bus address is the address, and what is left are the barriers.
 * \~korean  @brief 데이터 캐시가 없으면 이 함수들은 인라인 처리된다.
 *           주소 자체가 버스 주소이며 배리어만 남는다.
 */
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

/**
 * \~english @brief `size` bytes, rounded up to a length that can be mapped.
 * \~korean  @brief `size`바이트를 매핑 가능한 길이로 올림한다.
 */
#define KW_DMA_SIZE(size)       (((size) + KW_DMA_ALIGN - 1u) & ~(KW_DMA_ALIGN - 1u))
/**
 * \~english @brief Defines a buffer that can be mapped, aligned and padded: static KW_DMA_BUF(name, 512); or as a member of the
 *           data of a device.
 * \~korean  @brief 정렬과 패딩을 적용해 매핑 가능한 버퍼를 정의한다.
 *           static KW_DMA_BUF(name, 512);처럼 쓰거나 장치 데이터의 멤버로 둔다.
 */
#define KW_DMA_BUF(name, size)  uint8_t name[KW_DMA_SIZE(size)] __attribute__((aligned(KW_CFG_DMA_CACHE_LINE)))

#endif /* KW_DMA_MAP_H / KW_DMA_MAP_H 헤더 가드 끝. */
