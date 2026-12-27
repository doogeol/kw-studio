/* kw-rtos: RAM disk behind the block device interface.
 *
 * A bad address would hit any memory of the program, so every request passes two checks that share nothing: ram_op() looks at
 * what the caller said, in blocks, against the geometry; ram_at() looks at the bytes that will be touched, against the sealed
 * size of the memory (kw/guard.h).
 * kw-rtos 블록 장치 인터페이스의 RAM 디스크. 주소가 틀리면 프로그램의 어느 메모리든 건드릴 수 있어 요청마다 독립된 두 검사를
 * 거친다. ram_op()는 호출자가 준 블록 단위 값을 장치 사양과 비교한다. ram_at()은 실제 접근할 바이트를 메모리의 고정된 크기와
 * 비교한다(kw/guard.h). */
#include <string.h>
#include <kw/blockdev.h>
#include <kw/guard.h>

enum { READ, PROG, ERASE };

/* Issue check, the last thing before memory is touched. *r = KW_OK and the address of the piece, or an error and NULL.
 * 메모리 접근 직전의 마지막 검사. *r에 KW_OK를 넣고 해당 조각의 주소를 반환하거나 오류를 넣고 NULL을 반환한다. */
static uint8_t *ram_at(const kw_ramdisk_t *rd, uint32_t block, uint32_t off, uint32_t size, int *r)
{
    uint32_t at, site = KW_GUARD_SITE_SEAL;
    int fits = kw_span_mul(block, rd->dev.block_size, &at);

    fits = kw_span_add(at, off, &at) && fits;
    if (KW_GUARD_CHECK(SEAL, kw_seal_ok(&rd->top))) {
        *r = KW_OK;
        if (KW_GUARD_CHECK(RAMDISK_L4, fits && kw_span_ok(at, size, rd->top.v)))
            return rd->mem + at;
        site = KW_GUARD_SITE_RAMDISK;
    }
    *r = kw_guard_trip(site, at, size);
    return NULL;
}

/* A request, and its entry check: the block exists, the piece lies inside it, and so does the buffer in memory.
 * 요청과 진입 검사. 블록이 존재하고 해당 조각이 블록 안에 있으며 버퍼도 메모리 범위 안에 있어야 한다. */
static int ram_op(const kw_ramdisk_t *rd, int op, uint32_t block, uint32_t off, void *buf, uint32_t size)
{
    uint8_t *at;
    int r;

    if (op != READ && !KW_GUARD_CHECK(LATCH, !kw_guard_latched()))
        return KW_EGUARD;
    if (!KW_GUARD_CHECK(MEM_M1, op == READ ? kw_guard_dest(buf, size) : kw_span_mem(buf, size)) ||
        !KW_GUARD_CHECK(RAMDISK_L2, block < rd->dev.block_count && kw_span_ok(off, size, rd->dev.block_size)))
        return KW_EINVAL;
    at = ram_at(rd, block, off, size, &r);
    if (at == NULL)
        return r;
    if (op == ERASE)
        memset(at, 0xFF, size);
    else
        memcpy(op == READ ? buf : at, op == READ ? at : buf, size);
    return KW_OK;
}

static int ram_read(void *ctx, uint32_t block, uint32_t off, void *buf, uint32_t size)
{
    return ram_op((const kw_ramdisk_t *)ctx, READ, block, off, buf, size);
}

static int ram_prog(void *ctx, uint32_t block, uint32_t off, const void *buf, uint32_t size)
{
    return ram_op((const kw_ramdisk_t *)ctx, PROG, block, off, (void *)(uintptr_t)buf, size);
}

static int ram_erase(void *ctx, uint32_t block)
{
    const kw_ramdisk_t *rd = (const kw_ramdisk_t *)ctx;

    return ram_op(rd, ERASE, block, 0u, rd->mem, rd->dev.block_size);
}

int kw_ramdisk_init(kw_ramdisk_t *rd, void *mem, uint32_t mem_bytes, uint32_t block_size, uint32_t block_count)
{
    uint32_t bytes;
    int fits = kw_span_mul(block_size, block_count, &bytes);

    if (!kw_span_mem(mem, mem_bytes) || block_size == 0u || block_count == 0u ||
        !KW_GUARD_CHECK(RAMDISK_L1, fits && bytes <= mem_bytes))
        return KW_EINVAL;
    rd->mem = (uint8_t *)mem;
    kw_seal_set(&rd->top, bytes < mem_bytes ? bytes : mem_bytes);
    rd->dev.read = ram_read;
    rd->dev.prog = ram_prog;
    rd->dev.erase = ram_erase;
    rd->dev.sync = NULL;
    rd->dev.ctx = rd;
    rd->dev.read_size = 1;
    rd->dev.prog_size = 1;
    rd->dev.block_size = block_size;
    rd->dev.block_count = block_count;
    return KW_OK;
}
