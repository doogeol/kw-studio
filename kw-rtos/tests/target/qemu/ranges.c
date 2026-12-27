/* The guards of kw/span.h, the RAM disk and kw/spinor.h as 32-bit code: size_t, uintptr_t and the promotions are others than on
 * the host, where the same sweeps have more judges (tests/harness/kw_sweep.h). Without a kernel, from main().
 * kw/span.h와 RAM 디스크, kw/spinor.h의 보호 검사를 32비트 코드로 시험한다. size_t, uintptr_t와 정수 승격이 호스트와 다르다.
 * 호스트에서는 같은 순회에 더 많은 판정 기준을 쓴다(tests/harness/kw_sweep.h). 커널 없이 main()에서 실행한다. */
#include <stddef.h>
#include <string.h>
#include "../../harness/kw_sweep.h"
#include "../kernel/test_image.h"
#include <kw/blockdev.h>
#include <kw/guard.h>
#include <kw/linker.h>
#include <kw/spinor.h>
#include "spi_nor_model.h"

/* The runner reads these.
 * 실행기가 이 값들을 읽는다. */
KW_USED volatile uint32_t failed_at, spans, refused, done;

FATAL_ENDS_THE_RUN

static void bad(uint32_t line)
{
    failed_at = line;
    finish(line);
}
#define MUST(c) do { if (!(c)) bad(__LINE__); } while (0)

static void check_spans(void)
{
    static struct kw_sweep_set b;
    uint32_t i, j, k, out;

    kw_sweep_edges(&b, 0x100000u, 512);
    kw_sweep_wraps(&b, 512);
    for (i = 0; i < b.n; i++)
        for (j = 0; j < b.n; j++) {
            const uint64_t sum = (uint64_t)b.v[i] + b.v[j], product = (uint64_t)b.v[i] * b.v[j];

            MUST(kw_span_add(b.v[i], b.v[j], &out) == (sum >> 32 == 0u) && out == (uint32_t)sum);
            MUST(kw_span_mul(b.v[i], b.v[j], &out) == (product >> 32 == 0u) && out == (uint32_t)product);
            for (k = 0; k < b.n; k++, spans++)
                MUST(kw_span_ok(b.v[i], b.v[j], b.v[k]) == kw_sweep_in(b.v[i], b.v[j], b.v[k]));
        }
    /* Here a pointer has as many bits as a length.
     * 여기서는 포인터와 길이의 비트 수가 같다. */
    MUST(kw_span_mem((const void *)0xFFFFFFF0u, 15) && !kw_span_mem((const void *)0xFFFFFFF0u, 16));
    MUST(!kw_span_mem((const void *)0x20000000u, 0xFFFFFFFFu) && !kw_span_mem(NULL, 0));
}

/* The program runs from RAM: no read may put anything there.
 * 프로그램이 RAM에서 실행되므로 어떤 읽기 작업도 이 영역에 데이터를 쓰면 안 된다. */
static void check_dest(void)
{
    static uint8_t buf[16];
    const uintptr_t start = (uintptr_t)__kw_image_start, end = (uintptr_t)__kw_image_end;

    MUST(kw_guard_dest(buf, sizeof buf) && !kw_guard_dest(NULL, 1) && !kw_guard_dest(buf, 0xFFFFFFFFu));
    MUST(!kw_guard_dest((void *)(start + 4u), 4) && !kw_guard_dest((void *)((uintptr_t)check_dest & ~(uintptr_t)3), 1));
    MUST(!kw_guard_dest((void *)(end - 1u), 1) && !kw_guard_dest((void *)(end - 1u), 4096) && kw_guard_dest((void *)end, 4096));
}

/* All requests to a device of n blocks of bs bytes: right ones do what they say, the others nothing.
 * bs바이트 블록 n개로 이루어진 장치에 대한 모든 요청을 시험한다. 올바른 요청은 지정한 동작만 하고 나머지는 아무것도 하지
 * 않는다. */
#define LONGEST 4096u
static uint8_t data[LONGEST], back[LONGEST];
static void check_device(const kw_blockdev_t *d, const uint8_t *holds)
{
    static struct kw_sweep_set blocks, offs;
    const uint32_t bs = d->block_size, n = d->block_count;
    uint32_t i, j, k;

    kw_sweep_edges(&blocks, n, 1);
    kw_sweep_wraps(&blocks, bs);
    kw_sweep_edges(&offs, bs, 16);
    kw_sweep_wraps(&offs, bs);
    for (i = 0; i < blocks.n; i++) {
        const uint32_t block = blocks.v[i];

        if (block >= n) {
            MUST(d->erase(d->ctx, block) == KW_EINVAL);
            refused++;
        }
        for (j = 0; j < offs.n; j++)
            for (k = 0; k < offs.n; k++) {
                const uint32_t off = offs.v[j], len = offs.v[k];

                if (block < n && kw_sweep_in(off, len, bs)) {
                    MUST(d->read(d->ctx, block, off, back, len) == KW_OK);
                    MUST(memcmp(back, holds + block * bs + off, len) == 0);
                } else {
                    MUST(d->read(d->ctx, block, off, back, len) == KW_EINVAL);
                    MUST(d->prog(d->ctx, block, off, data, len) == KW_EINVAL);
                    refused++;
                }
            }
    }
    MUST(d->erase(d->ctx, n - 1u) == KW_OK && d->prog(d->ctx, n - 1u, bs - 8u, data, 8) == KW_OK);
    MUST(memcmp(holds + n * bs - 8u, data, 8) == 0 && holds[(n - 1u) * bs] == 0xFFu);
}

#define FIELD 1024u
static uint8_t arena[FIELD + 3u * 4096u + FIELD];

static int whole(uint32_t from, uint32_t to)        /* the pattern of the arena is where it was
                                                     * 메모리 영역의 패턴이 원래 위치에 남아 있다 */
{
    uint32_t i;

    for (i = from; i < to; i++)
        if (arena[i] != (uint8_t)(i * 7u))
            return 0;
    return 1;
}

static void check_ramdisk(void)
{
    static const uint16_t sizes[] = { 16, 512, 4096 };
    static kw_ramdisk_t rd;
    uint32_t i, j;

    MUST(kw_ramdisk_init(&rd, arena, sizeof arena, 0x10000u, 0x10000u) == KW_EINVAL);
    MUST(kw_ramdisk_init(&rd, arena, 1000, 512, 2) == KW_EINVAL);
    for (i = 0; i < 3u; i++) {
        const uint32_t bytes = 3u * sizes[i];

        for (j = 0; j < sizeof arena; j++)
            arena[j] = (uint8_t)(j * 7u);
        MUST(kw_ramdisk_init(&rd, arena + FIELD, bytes, sizes[i], 3) == KW_OK);
        check_device(&rd.dev, arena + FIELD);
        MUST(whole(0, FIELD) && whole(FIELD + bytes, sizeof arena));
    }
}

static struct norsim nor;
static void check_spinor(void)
{
    static kw_spinor_t chip = { .select = norsim_select, .xfer = norsim_xfer, .ctx = &nor };
    struct kw_guard_trip t;
    uint32_t i, erases;

    norsim_reset(&nor);
    for (i = 0; i < sizeof nor.mem; i++)
        nor.mem[i] = (uint8_t)(i * 7u + (i >> 8));
    MUST(kw_spinor_init(&chip, NOR_SIZE * 2u) == KW_EINVAL && kw_spinor_init(&chip, 0) == KW_OK);
    check_device(&chip.dev, nor.mem);
    MUST(nor.violations == 0u && nor.erases == 1u && nor.programs == 1u);
    /* The last check: the plain limit is gone, and block 2^20 is block 0 in 32 bits.
     * 마지막 검사다. 단순한 한도 검사를 뺐으며 32비트에서는 블록 2^20이 블록 0이 된다. */
    kw_guard_get(&t);
    MUST(t.trips == 0u);
    chip.dev.block_count = 0xFFFFFFFFu;
    erases = nor.erases;
    MUST(chip.dev.erase(chip.dev.ctx, 1u << 20) == KW_EGUARD && nor.erases == erases);
    kw_guard_get(&t);
    MUST(t.trips == 1u && t.site == KW_GUARD_SITE_SPINOR && t.latched == 1u);
    MUST(chip.dev.erase(chip.dev.ctx, 0) == KW_EGUARD && nor.erases == erases && nor.violations == 0u);
    MUST(chip.dev.read(chip.dev.ctx, 0, 0, back, 16) == KW_OK && memcmp(back, nor.mem, 16) == 0);
}

int main(void)
{
    uint32_t i;

    for (i = 0; i < sizeof data; i++)
        data[i] = (uint8_t)(i * 31u + 5u);
    check_spans();
    check_dest();
    check_ramdisk();
    check_spinor();
    done = 1;
    if (done)                                   /* always; the compiler does not know it / 항상 그렇지만 컴파일러는 모른다 */
        finish(0);
    kw_kernel_start();                          /* not reached: refers to the kernel / 도달하지 않는 코드로 커널을 참조한다 */
    return 0;
}
