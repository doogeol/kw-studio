# Heap: TLSF engine, regions as a chain, system heap (`kw_malloc`)

Binding: `decisions/shared.md` entry 19:50, points 3 to 6. [M] = measured in `tmp-tlsf/` (`out/*.txt`): GCC 13.3 `-Os`,
QEMU `mps2-an385`, every instruction logged. Cycles are an ESTIMATE from the tables of the CPU manuals.

## 1. Measured [M]

| | list (today) | TLSF (lists 17/3, section 3) |
|---|---|---|
| code M3 (M0): add+alloc+free | 328 (324) B | 1,168 (1,332) B |
| with aligned and realloc (0 B when not called) | 648 (632) B | 1,864 (2,040) B |
| per block; smallest block; per region; lists | 8 B; 16 B (8 usable); 16 B; 0 | 4 B; 16 B (12 usable); 16 B; 488 B |
| M3 allocate, instructions (cycles) | 38 (67) + 9 (13) per free block passed | mean 177, max 217 (372) |
| M3 free | 32 (62) + 6 (11) per free block below it | mean 172, max 315 (570), 8 regions |
| M0 allocate / free | 39 (71) + 11 (15) / 38 (75) + 7 (12) | max 376 (645) / max 439 (786) |

- TLSF is bounded, not faster: the list equals TLSF's worst at about 20 free blocks in front (free: 45); random use of
  36 KB with 256 blocks: list mean 118 / 101, max 434 / 297. The list's worst is a step per 32 B of heap: 64 KB = 27,000
  cycles with interrupts masked; TLSF 570 (12 us at 48 MHz). `-O2` for the one file: max 175 / 238, +140 B.
- What a piece holds (bytes asked for that are live at the first refusal, per 1,000 B of the piece, lists inside; sizes
  8..128, list / TLSF): 1 KB 744 / 639; 4 KB 770 / 756; 16 KB 796 / 825; 64 KB 813 / 857. Sizes 16..1024: 517 / 293;
  784 / 732; 856 / 858; 896 / 914. From 16 KB on TLSF holds MORE (4 B less per block). S = 3 is best at 16 KB.

## 2. `third_party/tlsf`

Byte for byte (CRLF kept): `tlsf.h` (its head is the BSD licence), `README.md`; `COMMIT` 046e3031. `tlsf.c` has ONE edit,
`KW-EDIT 1` (`tmp-tlsf/kw-tlsf.patch`): `SL_INDEX_COUNT_LOG2` and the 32-bit `FL_INDEX_MAX` take `TLSF_SL_INDEX_COUNT_LOG2`
/ `TLSF_FL_INDEX_MAX`, default upstream's 5 / 30. Reason: `enum` constants, no macro reaches them; upstream's lists cost
3,188 B. `KW-CHANGES.md`: the edit and the SHA-256 of the untouched file; a host test reverses the patch and compares.
New version: copy, apply the patch, run section 8.

All else is done AROUND it. `kernel/kw_heap_tlsf.h` defines `tlsf_assert(x)` and `printf(...)` as nothing (a test build
stops at an assert) and includes `tlsf.c` INTO itself: the wrapper calls its `static` functions. Three empty headers
`third_party/tlsf/libc/{assert,stdio,stdlib}.h` are on the include path of `kernel/kw_heap.c` only; one pragma
(`-Wunused-parameter`).

Two faults of the engine with few lists, avoided in the wrapper [M]:
1. `tlsf_add_pool()` accepts a pool whose free block has exactly `1 << FL_INDEX_MAX` bytes and writes behind the lists
   (CPU fault at 12; upstream needs a 1 GB pool). So a region is at most `1 << MAX` bytes; a larger one is cut.
2. A wholly free heap refuses its largest block: the search starts one class above the request (7 of 7). After a failed
   search the wrapper looks at the first 4 blocks of the request's OWN class; a refusal although a block fits remains
   only where that class holds 5 or more. 120,000 random operations: refused by TLSF alone 1,980, by the list alone 1,964.

## 3. Arithmetic (32-bit CPU)

- Header 4 B: size, bit 0 free, bit 1 block before is free. A free block also holds two links and a back pointer.
- **8 bytes without an edit** (the engine aligns to 4): every block has `8k + 4` bytes and every region's first block starts
  at a multiple of 8, so all starts stay multiples of 8 through split and join. Wrapper: `bytes = max(12, ((size + 11)
  & ~7) - 4)`; region descriptor 12 B. Also true for `tlsf_memalign()`, `tlsf_realloc()` [M: six list settings x 120,000
  operations, M3 and M0 code, asserts on: 0 errors]. A 64-bit host (8 B header) cannot see the rule.
- A request costs 4 B + up to 7 B padding (+ 8 B where the rest is too small for a block); list: 8 + 7 (+ 8). Blocks are
  cut to the request; classes (1/8 of the size wide at S = 3) only steer the search.
- Lists: `F = MAX - S - 1` rows of `2^S`: `20 + 4F(1 + 2^S)` bytes at the start of the FIRST region. S = 3: 236 (largest
  block 1 KB, MAX 10), 308 (4 KB), 380 (16 KB), 452 (64 KB), 488 (128 KB, MAX 17). S = 2: 160 to 300; S = 4: 360 to 836;
  S = 5: 548 to 1,472.
- Find-first-set: M3 `clz`, `rbit` inline. M0: libgcc `__clzsi2` (60 B) and `__ctzsi2` (64 B) are called; no edit.

## 4. `include/kw/kw.h` (replaces lines 645 to 663)

```c
/* Blocks of any size, aligned to 8 bytes, out of one or more separate regions; a block lies in one region.
 * KW_CFG_HEAP_TLSF 0: list (8 bytes per block, time grows with the free blocks); 1: TLSF (4 bytes, bounded
 * time, lists in the first region). */
struct kw_heap_region { /* first 12 bytes of every region (list: 16), written by the heap */
    struct kw_heap_region *next;
    uint32_t size; /* bytes from here */
    uint32_t least_free; /* first region, KW_CFG_MEM_STATS: lowest free_bytes of the heap */
};
typedef struct kw_heap {
    kw_list_t waitq;
    void *engine; /* list: first free block; TLSF: its lists */
    uint32_t free_bytes; /* free now, administration included */
    uint32_t nwait; /* threads waiting for memory */
    kw_spinlock_t lock; /* own lock for blocks and chain */
    struct kw_heap_region *regions;
} kw_heap_t;
#define KW_HEAP_REGION_MIN 64u /* least bytes of a region */
/* Bytes of the first region that hold no block: 16, TLSF 16 + lists (504). A module calls the function. */
#define KW_HEAP_OVERHEAD /* section 3 */
uint32_t kw_heap_overhead(void);
/* mem: first region, or NULL and 0. KW_OK; KW_EINVAL under KW_HEAP_OVERHEAD + KW_HEAP_REGION_MIN bytes. */
int kw_heap_init(kw_heap_t *h, void *mem, uint32_t size);
/* One more region, any address, also while the heap is used; waiting threads try again. Never taken out again.
 * Cut to multiples of 8; regions that touch stay separate; TLSF cuts one above 1 << KW_CFG_HEAP_TLSF_MAX_LOG2
 * bytes. KW_OK; KW_EINVAL: under KW_HEAP_REGION_MIN, overlaps a region of this heap, or too small for the
 * lists. Thread, or before the kernel runs. */
int kw_heap_add(kw_heap_t *h, void *mem, uint32_t size);
/* Blocks while memory is short. NULL on failure and for size 0. Thread; interrupt with KW_NO_WAIT. */
void *kw_heap_alloc(kw_heap_t *h, uint32_t size, uint32_t timeout);
/* NULL does nothing. Not a block in use of this heap: kw_fatal_hook(3), nothing changed. Any context. */
void kw_heap_free(kw_heap_t *h, void *ptr);
/* The next two never block; any context. align: a power of two. realloc: NULL allocates, size 0 frees; on
 * failure NULL and the block stays; a copy runs outside the lock. */
void *kw_heap_alloc_aligned(kw_heap_t *h, uint32_t align, uint32_t size);
void *kw_heap_realloc(kw_heap_t *h, void *ptr, uint32_t size);
struct kw_heap_info { /* of one region, or of all (KW_HEAP_ALL: base of the first) */
    uintptr_t base;
    uint32_t size, free_bytes, largest; /* largest request that succeeds now */
    uint32_t used_blocks, free_blocks;
    uint32_t least_free; /* KW_HEAP_ALL with KW_CFG_MEM_STATS; else free_bytes */
};
#define KW_HEAP_ALL 0xFFFFFFFFu
/* region: 0.. as registered. Walks a region under the lock: for sizing, not for a timed path. KW_OK;
 * KW_EINVAL: no such region. Thread. */
int kw_heap_info(kw_heap_t *h, uint32_t region, struct kw_heap_info *out);

#if KW_CFG_SYS_HEAP
extern kw_heap_t kw_sys_heap; /* section 6; to wait for memory: kw_heap_alloc() on it */
/* NULL for size 0 or when nothing fits. None blocks. Any context. kw_free(): as kw_heap_free(). */
void *kw_malloc(uint32_t size);
void kw_free(void *ptr);
void *kw_calloc(uint32_t n, uint32_t size); /* zeroed; NULL also when n * size overflows */
void *kw_realloc(void *ptr, uint32_t size);
void *kw_malloc_aligned(uint32_t align, uint32_t size);
struct kw_heap_piece { /* generated: <build>/images/<image>/kw_heap_pieces.c */
    uint8_t *start, *end;
    uint16_t flags; /* 0: in the system heap */
    uint8_t core, node; /* for ONE_CORE; memory node */
};
#define KW_HEAP_PIECE_OFF 1u /* kw,heap = "off" */
#define KW_HEAP_PIECE_NO_DMA 2u
#define KW_HEAP_PIECE_ONE_CORE 4u
#define KW_HEAP_PIECE_SLEEP 8u /* lost in sleep */
extern const struct kw_heap_piece kw_heap_pieces[];
extern const uint32_t kw_heap_npieces;
#endif
```

## 5. Around the engine

`kernel/kw_heap.c` keeps waiting, time-out, waking and locks as today and includes ONE of `kw_heap_list.h` /
`kw_heap_tlsf.h` (`static kw_eng_add(), _alloc(), _free(), _aligned(), _resize(), _size()`); no function pointer. Both take
regions. `kw_heap_t` is the same in both: the key of the heap exports does not name the engine, a module runs on either
(the key changes once, now: `regions` is new). `kernel/kw_sys_heap.c`: `kw_sys_heap`, its start, the five calls.

Bad free. List: the tag, as today. TLSF has no tag: `ptr` must be a multiple of 8 inside a region of THIS heap (walk of
the chain), its header "in use" with `8k + 4` bytes that end inside the region, the next header "block before in use".
Seen: double free, a block of another heap, a pointer outside. Weaker than the tag for a pointer into a block.

Interrupts masked: TLSF has no loop but the 4 blocks of section 2 and, in free, the chain: 7 instructions (12 cycles)
per region in front. Order of use: list = lowest address first; TLSF = smallest class that fits, last freed first, no
order of regions.

## 6. System heap: every left-over piece (`KW_CFG_SYS_HEAP`)

Nothing is written down. Each memory node of the devicetree gives one piece, what the link leaves of it:
`/chosen kw,data-ram`: behind `.kw_noinit` to the end, with the loader data area (`__kw_data_free_*`, exists);
`kw,code-ram`: behind the image to the end, with the area of the BL1 (`__kw_code_free_*`, exists); `kw,shared-ram` if a
region of its own: behind `.kw_shared` (new `__kw_shared_free_*`); every other RAM node: all of it.

- BL1: boot contract 6, "Once started, the firmware owns everything but the shared block": both loader areas are in from
  the start. Parked cores wait in ROM code (`shared.md` 10.1), core 0 runs on `kw_arch_hstack`: nothing lives there.
- Not gathered: gaps between sections (alignment only, under 64 B); boot-only code and data (no section for it,
  nothing proves that it is not called later); stacks. Free later: its owner calls `kw_heap_add()`.
- New optional properties of a memory node: `kw,heap = "off"` (nothing of it) or `"on"`; `kw,heap-keep-out = <offset size
  ...>`; limits `kw,no-dma`, `kw,one-core = <n>`, `kw,lost-in-sleep`. A node with a limit stays OUT unless `"on"` (a block
  of `kw_malloc()` must serve every core, DMA and sleep); its row has the flag, the application makes its own heap of it
  (again after sleep). A derived board changes a node or a property, nothing else.
- Start: `kw_kernel_init()`, core 0, before drivers and other cores: largest piece first (it holds the lists), then
  table order; pieces under 64 B are skipped.
- Checks. Generator: nodes and keep-outs do not overlap. Link: `ASSERT(start <= end)` per piece; stacks, boot share and
  `.kw_shared` lie in front of the free symbols (`shared.md` 9). The option hides `__kw_*_free_*` in `kw/linker.h`.
- Report after every link (`scripts/kwheap.py`): per piece node, range, bytes, in or out and why; the lists; the sum.
- Code RAM on the M3: data access works (D-Code bus). Privileged code needs read-write: true with the MPU off and with
  the default map; a board that write-protects code RAM sets `"off"`. Stands on `shared.md` 20 question 5 [yes]. Speed
  is chip-specific (fetch and data share a bus there): not measurable in QEMU.
- Module loader: `kw_mod_init(NULL, 0)` takes each module's one block (M18) from the system heap and gives it back at
  unload: no fixed split. An own arena stays possible (`KW_NOINIT` array or a node `"off"`): for module code that must
  run from code RAM (TLSF does not choose the region).

## 7. Modules, programs

- All new calls are exported in group `ipc`. In a module `kw_malloc(n)` is `kw_mod_malloc(n, <address of a static byte of the module>)`
  and `kw_free` is `kw_mod_free`: the loader finds the module by the address, chains its blocks (8 B in front) and frees
  what is left at unload or kill, after its threads are gone (`shared.md` 16). A module's block is freed by the module or
  the loader, never by the firmware. Without this a killed application leaks.
- Isolated programs: `kw_malloc` is `deny` (load fails, `KW_ENOSYM`; `native-apps.md` 3.3); they keep `malloc()`.
- Native applications: the row "memory" of `native-apps.md` gains `kw_malloc`; an application for every firmware keeps
  its own array (no system heap: `KW_ENOSYM`).
- `kw/heap_impl.h` stays, no TLSF: a program's heap is 1 to 8 KB (the list holds more), its walk masks no interrupt,
  and TLSF would add 1.2 KB of code to every program.

## 8. Options, tests

```c
/* @kwopt KW_CFG_HEAP_TLSF bool
 * Heap engine: 0 list, 1 TLSF (third_party/tlsf): bounded time, +0.9 KB code, lists in the first region. */
#ifndef KW_CFG_HEAP_TLSF
#define KW_CFG_HEAP_TLSF 0
#endif
/* @kwopt KW_CFG_HEAP_TLSF_MAX_LOG2 int 10..30
 * TLSF: log2 of the largest block and region of any heap. 36 bytes of every heap per step. (17) */
/* @kwopt KW_CFG_HEAP_TLSF_SL_LOG2 int 2..5
 * TLSF: log2 of the lists per doubling of the size; 4 for heaps of 64 KB and more. (3) */
/* @kwopt KW_CFG_SYS_HEAP bool
 * kw_malloc() and kw_free() on everything the image leaves free. (0) */
```
- `tests/kernel` runs with both engines; arrays grow by `KW_HEAP_OVERHEAD` (`test_regress` has 256 B: too small).
- `test_heap_engines.c`: BOTH engine headers in one binary, the same random operations on both (`tmp-tlsf/test.c`):
  8 regions, alignment, contents, bad frees, free bytes back, largest block again. Host, and M3 under QEMU.

## 9. Which one

Pools: one size, fixed time, 0 B per block: first choice. List (default): heaps under 8 KB, few blocks, set up at
start. TLSF: 16 KB and more, many sizes taken and freed while running, calls from interrupts, a latency to keep.

## 10. Left out, open

- No `kw_heap_remove()`: a region that goes away is kept out instead. No low-water mark per region.
- Open: property names (dt-driver-model); `kw_mod_malloc()`, `kw_mod_init(NULL, 0)` (modules area); `-O2` for the file;
  speed of code RAM as data on the real chip.
