/**
 * @file
 * \~english @brief kw-rtos block device: storage as the file system wants it, and the RAM disk.
 *           Needs no kernel and no littlefs.
 * \~korean  @brief kw-rtos 블록 장치는 파일 시스템에 필요한 저장 장치 인터페이스와 RAM 디스크를 제공한다.
 *           커널과 littlefs는 필요 없다.
 */
#ifndef KW_BLOCKDEV_H
#define KW_BLOCKDEV_H

#include <stdint.h>
#include <kw/kw_err.h>
#include <kw/span.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * \~english @brief Storage driver, supplied by the caller of kw_fs_mount(), which calls the functions in thread context, one at a
 *           time per file system.
 *           They return 0 on success. Offsets and sizes passed in are multiples of read_size / prog_size. A block must be erased
 *           before it is programmed; erased bytes read as 0xFF. Anybody may call the functions, so a driver refuses a block from
 *           block_count on and a piece that leaves its block, before it computes an address: KW_EINVAL.
 * \~korean  @brief kw_fs_mount() 호출자가 제공하는 저장 장치 드라이버다.
 *           kw_fs_mount()는 스레드 문맥에서 파일 시스템마다 한 번에 한 함수씩 호출한다. 성공하면 0을 반환한다. 오프셋과 크기는
 *           read_size 또는 prog_size의 배수다. 블록은 프로그램하기 전에 지워야 하며 지운 바이트는 0xFF로 읽힌다. 누구나 호출할 수
 *           있으므로 드라이버는 주소를 계산하기 전에 블록 번호가 block_count 이상이거나 조각이 블록을 벗어나면 KW_EINVAL로
 *           거부한다.
 */
typedef struct kw_blockdev {
    int (*read)(void *ctx, uint32_t block, uint32_t off, void *buf, uint32_t size);
    int (*prog)(void *ctx, uint32_t block, uint32_t off, const void *buf, uint32_t size);
    int (*erase)(void *ctx, uint32_t block);
    int (*sync)(void *ctx);         /**<
         * \~english @brief what was programmed is on the medium; may be NULL
         * \~korean  @brief 프로그램한 내용이 매체에 반영됐다.
         *           NULL이어도 된다.
         */
    void *ctx;                      /**<
         * \~english @brief first argument of the functions
         * \~korean  @brief 함수의 첫 번째 인자
         */
    uint32_t read_size, prog_size;  /**<
         * \~english @brief smallest read and program, bytes
         * \~korean  @brief 최소 읽기 및 프로그램 크기(바이트)
         */
    uint32_t block_size;            /**<
         * \~english @brief what one erase clears, bytes
         * \~korean  @brief 한 번에 지우는 크기(바이트)
         */
    uint32_t block_count;
} kw_blockdev_t;

/**
 * \~english @brief Storage in RAM: tests, scratch files.
 * \~korean  @brief 테스트와 임시 파일에 쓰는 RAM 저장 공간
 */
typedef struct kw_ramdisk {
    uint8_t *mem;
    kw_blockdev_t dev;              /**<
         * \~english @brief pass &dev to kw_fs_mount()
         * \~korean  @brief kw_fs_mount()에 &dev를 넘긴다.
         */
    struct kw_seal top;             /**<
         * \~english @brief private: bytes of the disk, for the last check before memory is touched
         * \~korean  @brief 내부용 디스크 바이트 수다.
         *           메모리에 접근하기 직전에 마지막으로 검사한다.
         */
} kw_ramdisk_t;

/**
 * \~english @brief Fills in `rd`, which must stay valid while its device is in use.
 *           The contents of `mem` are kept: unless they hold a file system, format it.
 *             mem_bytes                 how large `mem` really is: sizeof
 *             block_size, block_count   the disk; a rest of `mem` behind it stays unused
 *           KW_OK; KW_EINVAL, and `rd` is not touched: mem is NULL, a size is 0, block_size * block_count does not fit in
 *           mem_bytes or in 32 bits. Any context.
 *
 *           The functions of rd->dev return 0; KW_EINVAL: a block or a piece outside the disk, buf NULL, a read into the running
 *           firmware; KW_EGUARD: see kw/guard.h.
 * \~korean  @brief `rd`를 채운다.
 *           장치를 쓰는 동안 `rd`가 유효해야 한다. `mem`의 내용은 그대로 두므로 파일 시스템이 없으면 포맷한다. mem_bytes는
 *           sizeof로 구한 `mem`의 실제 크기다. block_size와 block_count로 디스크를 정하고 그 뒤의 남는 `mem`은 쓰지 않는다.
 *           성공하면 KW_OK다. mem이 NULL이거나 크기가 0이거나 block_size * block_count가 mem_bytes 또는 32비트 범위를 넘으면
 *           `rd`를 건드리지 않고 KW_EINVAL을 반환한다. 모든 문맥에서 쓸 수 있다. rd->dev 함수는 성공 시 0을 반환한다. 블록이나
 *           조각이 디스크를 벗어나거나 buf가 NULL이거나 실행 중인 펌웨어 영역으로 읽으면 KW_EINVAL이다. KW_EGUARD는 kw/guard.h를
 *           참조한다.
 */
int kw_ramdisk_init(kw_ramdisk_t *rd, void *mem, uint32_t mem_bytes, uint32_t block_size, uint32_t block_count);

#ifdef __cplusplus
}
#endif
#endif /* KW_BLOCKDEV_H / KW_BLOCKDEV_H 끝 */
