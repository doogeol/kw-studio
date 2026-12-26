# Storage guards: capacity, sizes and address access behind two or three independent layers

Kairos Works (kw). Design note for kw-rtos, kw-rom and kw-bl1. Written 2026-12-25 against
`the kw-rtos tree` (commit `2bd63a6`), `kw-rom` and `kw-bl1`. No source was edited.

Order of the owner: "저장매체 관련 코드는 전체 사이즈를 잘 확인하고 주소접근을 방어잘하고 사이즈도 잘 확인하는 이중 삼중
장치가 있어야해". Storage code must establish the total capacity, check every size, and guard every address access with
two or three devices that do not depend on each other.

Tags: [V] read in the source named, [E] estimate of this note (nothing here was compiled), [A] assumption to confirm.
Sizes are Cortex-M3, Thumb-2, `-Os`, bytes of code unless said otherwise.

The three projects stay separate (`SEPARATION.md`): kw-rom and kw-bl1 get their own copies of the few lines they need.
Nothing below is shared between them but the numbers of the boot contract.

---

## 1. What is wrong today

Every item was read in the source. "Layers" counts the checks between a caller and the command on the wire.

| # | Where | Finding | Layers now |
|---|---|---|---|
| D1 | `drivers/flash/spinor_cb.c` `nor_read`, `nor_prog`, `nor_erase` | No check of `block`, `off`, `size`. `block * NOR_SECTOR` wraps in 32 bits, and `nor_addr_io()` sends only the low 24 bits: an erase of block `block_count + k` erases block `k`. This is the reported defect. | 0 |
| D2 | `drivers/block/ramdisk.c` | `memcpy`/`memset` at `mem + block * block_size + off` with no check. `kw_ramdisk_init()` is not told how large `mem` is, so nothing can check it. | 0 |
| D3 | `subsys/fs/kw_fs.c` `bd_read`, `bd_prog`, `bd_erase` | Pass block, offset and size of littlefs straight to the device. `setup()` checks the geometry once, not the requests. | 0 |
| D4 | `subsys/storage/kw_storage.c` `pb_read`, `pb_prog`, `pb_erase` | `block * pb->block_units + off / unit` can wrap: the result is inside the partition, at the wrong place, and `inside()` accepts it. `size / unit` drops a remainder silently. | 1, defeated by the wrap |
| D5 | `subsys/storage/kw_storage.c` `kw_part_read/write/erase` | A partition is compared with the size of its device only in `kw_blockdev_from_partition()`. The generator checks it against the `size` property, when the board gives one and only for the user area. A partition in an eMMC boot area is never compared with `boot_blocks`. | 1 |
| D6 | `drivers/flash/spi_nor.c` | One check, in `nor_op()`. `nor_io()` sends whatever address it is given. `nor_user_cmd()` sends `c.addr` unchecked, also behind a write enable. Security registers: one check in `nor_sec()`. | 1 |
| D7 | `subsys/emmc/kw_emmc.c`, `kw_emmc_erase.c` | One check, in `kw_emmc_enter()`. `emmc_attempt()` and `emmc_erase_piece()` trust `block`; `block * KW_MMC_BLOCK` on a byte-addressed card has no overflow check; `.blocks = (uint16_t)n` truncates silently. `sec_count` is taken from one source. Anyone may write, trim or discard a boot area or a boot slot with `kw_emmc_write(dev, 1, ...)`. | 1, no write protection |
| D8 | `include/kw/dma_map.h`, `drivers/core/kw_dma_map.c` | `kw_dma_map()` checks alignment and `len != 0` only: not `buf + len` wrapping, not that the range is RAM, not that a device may write there. The code of the firmware runs from RAM: a bus master that writes into it destroys the program. | 0 for the range |
| D9 | `kw-rom/subsys/boot/rom_medium.c`, drivers | `medium_read()` indexes `slot_blk[slot]` without a bound and adds `blk` without one. `kw_mmc_read()` and `spi_nor_read()` take any address. Only `hdr_check()` stands between a header and the medium, and between a header and RAM. | 1 |
| D10 | `kw-bl1/subsys/boot/bl1_medium.c`, drivers | As D9, and the write paths (`kw_flash_program()`, `kw_mmc_write()`) accept any address although BL1 writes four known places. | 1 |

What already works and stays: the wrap-safe form `unit <= limit && count <= limit - unit` in `inside()`,
`kw_emmc_enter()`, `nor_op()` and `ramdev_check()`; the generator's overlap, order, unit and `size` checks; `hdr_check()` of
both loaders; `kw_sim_violations` of the simulated bus; the hardware protection of the NOR flash (`kw_flash_protect()`,
`kw,protect-at-start`).

---

## 2. The layers

Six layers. L0 and L1 run once. L2, L3 and L4 run on every request, in three different places, against three different
copies of the limit. L5 is the device.

| Layer | When | Where | What it checks | Result when it refuses |
|---|---|---|---|---|
| **L0 build** | build | devicetree generator, `_Static_assert` | Partitions inside the declared capacity, no overlap, erase alignment, boot slots equal to the boot contract, RAM disk size, constants of the loaders | the build fails |
| **L1 attach** | probe / init | driver, subsystem, `kw_storage_attach()` | Capacity from two sources that must agree; partitions inside the real capacity; the limit is stored twice (plain and sealed) | device not ready (`KW_ENODEV` later), or ready read-only; a partition that does not fit is marked bad |
| **L2 entry** | every call | first lines of the driver or class function | `[start, start + count)` inside the plain capacity, in the units of the API; buffer not NULL and `buf + len` does not wrap; alignment | `KW_EINVAL`, nothing sent |
| **L3 window** | every call through a partition, slot or file system | `kw_part_*`, `pb_*`, `kw_fs` `bd_*`, `kw_update` `slot_*` | The request inside the window, in window units; conversions that cannot wrap; then the write policy (section 5) | `KW_EINVAL`; policy: `KW_EPERM` |
| **L4 issue** | immediately before each command, `memcpy` or DMA program | the one function per driver that puts an address on the wire | The final address and length, in bytes or in the units of the command, against the **sealed** limit and against the fixed limit of the command format (24 address bits, page, erase unit, register) | `KW_EGUARD`, nothing sent, the trip is recorded (section 2.3) |
| **L5 device** | in the hardware | card, chip | eMMC `ADDRESS_OUT_OF_RANGE`, NOR protection bits, eMMC boot write protection | as today: `KW_EINVAL`, `KW_EPROT`, `KW_EPERM` |

How many layers a path has:

| Path | Layers per request |
|---|---|
| file system, updater, application through `kw_part_*` | L3 + L2 + L4 (three) |
| application with a physical address (`kw_flash_*`, `kw_emmc_*`, `kw_block_*`): required by the owner for SPI flash | L2 + L4 (two), and the write policy of section 5 inside the driver |
| loaders (kw-rom, kw-bl1) | header check + window + ceiling in the driver (three) |
| DMA side of a transfer | L2 buffer check + map check + check before the registers are written (three) |

### 2.1 Why the layers are independent

Two checks that read the same word with the same expression are one check. The rules:

1. **Different code.** L2 is in the entry function, L4 in the function that builds the command. Neither calls the other
   and neither is skipped when the other has passed.
2. **Different copy of the limit.** L2 reads the plain field (`d->size`, `c->sec_count`, `BLOCKS`). L4 reads a sealed copy
   that is written once at attach (2.2). One wild write to RAM cannot move both.
3. **Different units, after the conversion.** L2 checks what the caller said (blocks, units). L4 checks what the device
   will see (the byte address after `block * size`, the page, the erase unit). A conversion that wraps, shifts wrongly
   or truncates to 24 bits passes L2 and is caught by L4. D1 and D4 are of this kind.
4. **A fixed limit that needs no variable.** L4 also checks the ceiling of the command format: 3 address bytes mean
   `addr + len <= 0x1000000`; a page program stays in its page; an erase address is a multiple of its unit. These hold
   even if every stored size is wrong.
5. **L3 knows nothing of the device size and the driver knows nothing of windows.** A window compares with its own
   `count`. The partition table is `const`, in the image.

### 2.2 One range helper and the sealed limit

New header `include/kw/span.h`, all `static inline`, no state, usable without the kernel:

```c
/* 1 if [start, start + count) lies in [0, limit). The sum is never formed. count 0 is inside for start <= limit. */
static inline int kw_span_ok(uint32_t start, uint32_t count, uint32_t limit)
{
    return start <= limit && count <= limit - start;
}
/* *out = a * b; 0 if the product does not fit in 32 bits (*out is then undefined and must not be used). */
static inline int kw_span_mul(uint32_t a, uint32_t b, uint32_t *out)
{
    return !__builtin_mul_overflow(a, b, out);
}
/* *out = a + b; 0 if the sum does not fit. */
static inline int kw_span_add(uint32_t a, uint32_t b, uint32_t *out)
{
    return !__builtin_add_overflow(a, b, out);
}
/* 1 if [a, a + an) and [b, b + bn) share a unit. Both ranges have passed kw_span_ok() against the same limit. */
static inline int kw_span_meets(uint32_t a, uint32_t an, uint32_t b, uint32_t bn)
{
    return an != 0u && bn != 0u && a < b + bn && b < a + an;
}
/* 1 if len bytes at p do not wrap around the end of the address space and p is not NULL. */
static inline int kw_span_mem(const void *p, uint32_t len)
{
    return p != NULL && len <= UINTPTR_MAX - (uintptr_t)p;
}
/* A limit that is stored twice. */
struct kw_seal { uint32_t v, n; };                  /* n == ~v, or the seal is broken */
static inline void kw_seal_set(struct kw_seal *s, uint32_t v) { s->v = v; s->n = ~v; }
static inline int  kw_seal_ok(const struct kw_seal *s)        { return (s->v ^ s->n) == 0xFFFFFFFFu; }
```

Rules for all storage code, checked by `scripts/kwlint.py` (package P10):

- No storage source forms `start + count`, `block * size` or `x << n` on a caller's value before `kw_span_ok()`,
  `kw_span_mul()` or `kw_span_add()` has accepted it. The lint rule lists the storage directories and refuses a bare
  `<`/`>` comparison against a size field outside `kw/span.h`.
- A division that drops a remainder (`size / unit`) is preceded by a check that the remainder is 0.
- `count == 0`: the entry check decides once per class and says so in the header. Flash: `KW_EINVAL` (as today). Block,
  eMMC: `KW_OK` without a command (as today). No lower layer sees a zero count.

kw-rom and kw-bl1 each get three lines of their own (`span_ok()` in `rom.h` / `bl1.h`): same expression, no shared file.

### 2.3 `KW_EGUARD` and the trip record

L4 refusing a request means that a layer above it is broken or that memory is corrupt. That is not a caller's mistake
and must not look like one.

- New code in `kw_err.h`: `#define KW_EGUARD (-20)  /* a storage guard stopped a request that a layer above should have refused */`.
- New component `lib/guard/kw_guard.c`, header `include/kw/guard.h`. It needs no driver model.

```c
struct kw_guard_trip {              /* 16 bytes, one in the image */
    uint32_t trips;                 /* since start; saturates */
    uint32_t start, count;          /* of the first trip, in the units of the site */
    uint16_t site;                  /* KW_GUARD_SITE_*: which L4 function */
    uint8_t  latched;               /* 1: writes and erases of all storage are refused until reset */
    uint8_t  reserved;
};
/* Called by an L4 check that failed. Records the first trip, counts all, latches, calls the weak kw_guard_hook(), and
 * returns KW_EGUARD. Never inlined, cold. Any context in which the driver runs. */
int kw_guard_trip(uint32_t site, uint32_t start, uint32_t count);
/* For kw_diag and tests: a copy of the record. Any context. */
void kw_guard_get(struct kw_guard_trip *out);
/* Weak, empty. An application may log, or call kw_fatal_hook(). Runs in the context of the request, locks held. */
void kw_guard_hook(const struct kw_guard_trip *t);
/* 1 after a trip (with KW_CFG_STORAGE_GUARD_LATCH): L2 of every write and erase returns KW_EGUARD. Reads go on. */
static inline int kw_guard_latched(void);
```

After a trip the state of the layers above is not trustworthy, so the default is to stop all writes until reset and
keep reads: the system can still report and be updated by the loader. `kw_storage_sync_all()` still runs. The trip
record is added to the crash record (`kw/crash.h`) and to the `storage` shell command.

A broken seal (`!kw_seal_ok()`) is a trip of site `KW_GUARD_SITE_SEAL`: the request is refused, also a read, because
no limit is known.

---

## 3. Capacity at attach (L1)

The capacity is established once, from two sources that must agree, before the device counts as ready. It is then
stored plain (for L2 and `geometry()`) and sealed (for L4).

| Medium | Source 1 | Source 2 | They disagree | Also checked |
|---|---|---|---|---|
| SPI NOR, `spi_nor.c` | capacity code of the JEDEC ID (`nor_size()`), with the parts table | SFDP density (`nor_sfdp()`), read for **every** chip when `KW_CFG_SPI_NOR_SFDP`, not only for unknown ones | ready, size = the smaller, device read-only (`SPI_NOR_ST_RO_SIZE`), `kw_flash_info().caps` gets `KW_FLASH_CAP_SIZE_DOUBT` | node `size` <= chip (exists); power of two; `>= 64 KiB`; `<= SPI_NOR_MAX_SIZE`; `erase_min` divides it |
| SPI NOR, `spinor_cb.c` | JEDEC ID | `size_bytes` of the caller, when not 0 | caller says more than the ID: `KW_EINVAL`. Caller says less: the smaller is used (a board may reserve the top) | multiple of 4 KiB, 16 KiB to 16 MiB (exists); `block_count * 4096 == size` |
| eMMC user area | `SEC_COUNT`, EXT_CSD[212..215] | CSD `C_SIZE` and the addressing mode of the OCR (bit 30) | `KW_ENOTSUP`, card not attached | rules below |
| eMMC boot areas | `BOOT_SIZE_MULT` x 256 blocks | second read of EXT_CSD at attach (`emmc_ext_csd(verify)`, exists for re-init; now also once at the first attach) | `KW_EIO` | every partition of a boot area inside `boot_blocks` |
| RAM disk, `ramdev.c` | `KW_CFG_RAMDISK_BYTES` | `sizeof d->mem` of the instance | `_Static_assert` (L0) | multiple of `RAMDEV_BLOCK`, not 0 |
| RAM disk, `ramdisk.c` | `mem_bytes` of the caller (new parameter) | `block_size * block_count` by `kw_span_mul()` | `KW_EINVAL` | `block_size != 0`, `block_count != 0` |

eMMC rules [A: to be confirmed against JESD84-B51 section 7.3/7.4 by the implementer, and against the card model]:

- Sector-addressed card (OCR bit 30 = 1): `C_SIZE` must read `0xFFF` and `SEC_COUNT > 0x400000` (more than 2 GiB).
- Byte-addressed card: `SEC_COUNT`, if not 0, must equal the capacity of the CSD, and in any case
  `sec_count <= 0x400000`, so that `block * 512` cannot exceed 32 bits. This turns the silent assumption of
  `emmc_attempt()` into a checked fact.
- `host->max_blocks <= 65535` is asserted at attach (`.blocks` is 16 bits), and `max_blocks * 512` fits by
  `kw_span_mul()`.

Not done, on purpose: probing for address aliasing by reading (a smaller chip that repeats its contents). A read-only
probe cannot tell a repeat from equal data, and a writing probe is not acceptable at start.

### 3.1 Partitions against the real capacity

New `kw_storage_attach()` in `subsys/storage/kw_storage.c`, run once after the storage devices are ready (and again
after `kw_emmc_restart()`):

- For each row of `kw_partitions[]`: `kw_span_ok(p->start, p->count, device_units(p))`, where `device_units` is the
  count of `device_geometry()` for the area of the partition; on a NOR flash also `start` and `count` multiples of the
  erase block.
- A row that fails sets its bit in `kw_part_bad` (one bit per partition, RAM). Every `kw_part_*()` call on it returns
  `KW_EINVAL` and `kw_part_geometry()` too. The other partitions work.
- A device that is not ready yet leaves its rows "unchecked" (second bit map); a `kw_part_*()` call on an unchecked row
  checks it first. So no request reaches a class function through a partition that was never compared with the device.

This replaces the comparison that only `kw_blockdev_from_partition()` makes today (D5); that function keeps its own as
its L3.

---

## 4. The layers per medium

"Entry" is L2, "issue" is L4. Every issue check is the last statement before the bus call, in the one function named.

### 4.1 SPI NOR with the driver model: `drivers/flash/spi_nor.c`

- **L1**: section 3. `nor_find_size()` stores `d->size` and `kw_seal_set(&d->top, size)`.
- **L2**: `nor_op()` as today, rewritten with `kw_span_ok()` plus `kw_span_mem(p, b)`. Writes and erases first ask
  `kw_guard_latched()`.
- **Write policy**: `nor_guard()` (the existing protection read) is preceded by `kw_guard_write(dev, 0, off, n)`
  (section 5).
- **L4**: `nor_io()` is split. Commands without an address keep `nor_io()`. All commands with an address go through one
  new function, and `kw_spi_mem_held()` with `addr_len != 0` is called from nowhere else (lint rule):

```c
/* space: NOR_SPACE_ARRAY, NOR_SPACE_SEC. unit: 0 for read; 256 for a page program; the erase unit for an erase. */
static int nor_addr_io(nor_dev_t dev, uint32_t cmd, uint32_t addr, void *data, uint32_t len, uint32_t unit)
```

  Checks, in this order, each ending in `kw_guard_trip(KW_GUARD_SITE_NOR, addr, len)`:
  1. `kw_seal_ok(&d->top)`.
  2. Array space: `kw_span_ok(addr, unit > 256 ? unit : len, d->top.v)`: an erase is checked with the size of what it
     erases, not with its data length of 0.
  3. Fixed ceiling: address bytes 3 means `kw_span_ok(addr, len_or_unit, 0x1000000)`.
  4. Page program: `(addr & 255u) + len <= 256u`. Erase: `(addr & (unit - 1u)) == 0u`.
  5. Security space: the register number in the address is below the count of the family, the offset plus `len` is
     inside one register (`nor_sec()` already cuts at the register end; L4 re-checks the cut).
  The opcode decides the unit through the table that `nor_erase()` already has (`0x20`, `0x52`, `0xD8`, `0x81`); the
  chip erase `0xC7` has no address and is sent by one line that checks `off == 0 && len == d->top.v` itself.
- **User commands** (`nor_user_cmd()`): a command with `addr_len != 0` is refused with `KW_EINVAL` unless
  `c.addr < d->size`. With `KW_FLASH_CMD_WREN` the effect is unknown, so the policy is asked for the whole 64 KiB block
  that holds `c.addr` (the largest unit a non-chip opcode can touch), and the command goes through `nor_addr_io()` with
  unit 0. Chip-wide opcodes `0x60` and `0xC7` join `nor_never[]`.
- **Security registers**: entry check as today with `kw_span_ok()`. Writes and erases are closed by default (section 5).
- **L5**: the block protection bits, unchanged. `kw,protect-at-start` on the boot slots remains the recommended board
  setting; section 5 does not replace it, it catches the request before the chip has to.

### 4.2 SPI NOR behind callbacks: `drivers/flash/spinor_cb.c`

- **L1**: section 3; `kw_seal_set(&n->top, size)`. `struct kw_spinor` grows by 8 bytes.
- **L2**, new, one function for the three operations:

```c
/* KW_OK, or KW_EINVAL. *addr = block * 4096 + off, which then cannot wrap. */
static int nor_span(const kw_spinor_t *n, uint32_t block, uint32_t off, uint32_t size, uint32_t *addr)
{
    if (block >= n->dev.block_count || !kw_span_ok(off, size, NOR_SECTOR))
        return KW_EINVAL;
    *addr = block * NOR_SECTOR + off;       /* block < block_count <= 4096, off <= 4096: below 2^24 + 2^12 */
    return KW_OK;
}
```

  `nor_erase()` calls it with `off = 0, size = NOR_SECTOR`. A request that crosses a block end is refused: the block
  device contract says offsets are inside a block.
- **L4**: in `nor_addr_io()`, the only sender of an address: seal, `kw_span_ok(addr, unit_or_len, n->top.v)`, the 24-bit
  ceiling, page and erase alignment as in 4.1. An erase passes `NOR_SECTOR`.
- No write policy: this driver has no devicetree and no partitions. Its user is told so in `kw/spinor.h`.

### 4.3 eMMC: `subsys/emmc/`, hosts `drivers/mmc/`

- **L1**: section 3. `kw_emmc_card` gains `struct kw_seal top_user, top_boot` (16 bytes per host).
- **L2**: `kw_emmc_enter()` with `kw_span_ok()`; `kw_emmc_begin()` adds `kw_span_mul(count, 512, &bytes)` and
  `kw_span_mem(buf, bytes)`, and for writes and erases `kw_guard_latched()`.
- **Write policy**: `kw_emmc_write()`, `kw_emmc_write_reliable()` and `kw_emmc_erase()` call
  `kw_guard_write(dev, area, block, count)` after `kw_emmc_begin()` (section 5). Boot areas are closed by default.
- **L4 for data**: in `emmc_attempt()`, directly before `kw_mmc_request()`:
  1. the seal of the area that is **selected now** (the card's `area` state, not the argument of the caller: a failed
     `kw_emmc_area_begin()` or a re-init that fell back to the user area would otherwise write a boot-area block number
     into the user area);
  2. `n != 0`, `n <= h->max_blocks`, `kw_span_ok(block, n, top.v)`;
  3. byte-addressed: `kw_span_mul(block, 512, &arg)`, else `arg = block`.
  `emmc_attempt()` takes `area` as a parameter for this. Failure: `kw_guard_trip(KW_GUARD_SITE_EMMC, block, n)`.
- **L4 for erase, trim, discard**: in `emmc_erase_piece()`, before `EMMC_ERASE_FIRST`: `first <= last`,
  `kw_span_ok(first, last - first + 1, top.v)`, `last - first < EMMC_ERASE_BLOCKS`, and the same area rule. The three
  commands stay under one hold of the host lock (exists). After `EMMC_ERASE_FIRST` and `EMMC_ERASE_LAST` the status of
  each is checked before `EMMC_ERASE` (exists): the card's own range error stops the sequence (L5).
- **Host drivers, L4 of the transfer** (`dw_mshc.c`, `dwcmshc.c`), in `request()` before the command register is
  written: `blocks != 0 && blocks <= max_blocks` (exists, becomes the documented L4 of the host), the byte count written
  to the controller equals `blocks * 512`, and the descriptor chain was built for exactly that many bytes
  (`left == 0` after the loop; a chain that ran out of descriptors is `KW_GUARD_SITE_MMC_HOST`). The host does not know
  the capacity and is not told: the address belongs to the subsystem.
- **L5**: `ST_ADDRESS` (exists, mapped to `KW_EINVAL`). When the card says "out of range" for a request that L2 and L4
  accepted, the capacity that was established is wrong: counted as a trip of site `KW_GUARD_SITE_EMMC_CARD`, latched.
- **Partitions**: `p->hw_part` is checked `<= 2` and against `boot_blocks != 0` in `kw_storage_attach()`.

### 4.4 RAM disks

- `drivers/block/ramdev.c`: L2 is `ramdev_check()` (exists). L4, before each `memcpy`:
  `kw_span_mul(block, RAMDEV_BLOCK, &at) && kw_span_mul(count, RAMDEV_BLOCK, &n) && kw_span_ok(at, n, sizeof d->mem)`
  against the size of the array itself, not `BLOCKS`. `d->mem` becomes an array member (or the config carries
  `mem_bytes`) so that `sizeof` is real.
- `drivers/block/ramdisk.c` (D2): the signature changes, because without the size nothing can be checked:

```c
/* KW_OK; KW_EINVAL: mem NULL, a size 0, block_size * block_count overflows or exceeds mem_bytes. */
int kw_ramdisk_init(kw_ramdisk_t *rd, void *mem, uint32_t mem_bytes, uint32_t block_size, uint32_t block_count);
```

  `kw_ramdisk_t` gains `struct kw_seal top` (bytes). L2 in `ram_read/prog/erase`: `block < block_count`,
  `kw_span_ok(off, size, block_size)`. L4 before the `memcpy`/`memset`: `kw_span_ok(at, size, rd->top.v)` with
  `at = block * block_size + off` computed by `kw_span_mul()` and `kw_span_add()`. All callers (tests, samples) are
  changed in the same package.

### 4.5 File system: `subsys/fs/kw_fs.c`

- **L1 at mount**: `setup()` as today, plus `kw_span_mul(block_size, block_count, &bytes)` (a file system above 4 GiB is
  refused with `KW_EINVAL` until 64-bit offsets exist), and after `lfs_mount()` the block count and block size of the
  superblock are compared with the device (`lfs_fs_stat()` of littlefs 2.11 [V: `LFS_VERSION 0x0002000b`]): a file
  system that says it is larger than its device is `KW_EIO` and is not mounted.
- **L3 per request** (D3): `bd_read`, `bd_prog`, `bd_erase` check `block < c->block_count` and
  `kw_span_ok(off, size, c->block_size)` and `off % read_size == 0 && size % read_size == 0` (prog: `prog_size`) before
  the call of the device. Refusal: `LFS_ERR_INVAL` to littlefs, `KW_EINVAL` to the caller, counted in a
  `fs->bad_requests` word that `kw_fs_stat()` shows. littlefs asking for a block outside its device means a corrupt
  file system; it must not reach a driver.
- Below it: `pb_*` (L3 of the partition), the class L2, the driver L4.

### 4.6 Partition layer: `subsys/storage/kw_storage.c`

- `inside()` becomes `kw_span_ok()`; `kw_part_bad` and the unchecked map of 3.1 are asked first.
- `p->start + unit` is formed by `kw_span_add()` (it cannot fail after attach; the check stays, it costs one branch).
- `pb_read/prog/erase` (D4): `block < pb->bd.block_count`, `kw_span_ok(off, size, pb->bd.block_size)`,
  `off % unit == 0 && size % unit == 0`, then `kw_span_mul(block, pb->block_units, &u)`.
- `kw_part_erase()` on an eMMC and a RAM disk returns `KW_OK` without touching the device (exists); the window check
  runs first, so an out-of-range erase is `KW_EINVAL` there too.
- The write policy of section 5 is **not** in this layer. It is in the drivers, so that a physical-address call cannot
  go around it. `kw_part_write()` only maps `KW_PART_RO` to `KW_EPERM` as today.

### 4.7 Firmware slots and update: `subsys/boot/kw_update.c`

- **L0**: `_Static_assert` that the slots of the devicetree (`KW_DT_SLOTn_START/COUNT/HWPART`) equal the boot contract
  (`slot_blk[]`, `KW_SLOT_BL1`, `KW_SLOT_FW` of the loaders): a board whose table differs from what the mask ROM reads
  does not build. The check exists partly ("static check of the updater"); it is completed to cover start, size and
  area of all four.
- **L3 of the slot**: `slot_read()` and `slot_write()` get `room` (bytes of the slot) and check
  `kw_span_ok(off, len, room)`, `off % KW_DT_SLOT_UNIT == 0`, `len % KW_DT_SLOT_UNIT == 0` before `kw_part_*()`. This
  is independent of `inside()`: it compares bytes with the size of the boot contract, `inside()` compares units with
  the devicetree.
- **Sizes of the image**: `payload_size`, `sig_size` and their rounded sum are compared with `room` once when the header
  arrives (exists, line 314 and 604) and again in `kw_update_write()` for every piece: `u->pos + len <= u->total` by
  `kw_span_ok(u->pos, len, u->total)`. The erase length `ROUND_UP(total, 4096) - PAYLOAD_AT` is formed only after
  `total <= room` and `total >= PAYLOAD_AT`.
- **Write policy**: the updater opens the target slot for the time of the update and closes it on finish, abort and
  every error path (section 5). The running slot is never opened beyond its state block; the guard, not the updater,
  enforces it.
- Below: partition L3, class L2, driver L4.

### 4.8 Loaders

The second layer for the places that had one: `boot-second-layer.md`, implemented in commit d9b0e9a.

Read-only code in 16 KiB that cannot be corrected after tape-out: the checks here must exist before the mask is made.

**kw-rom**

- **R1 header** (exists): `hdr_check()` bounds payload, signature, load address and entry against the slot size and the
  code RAM.
- **R2 window**, new, first statement of `medium_read()`:

```c
static const uint16_t slot_len[5] = { 904, 128, 128, 896, 896 };    /* blocks; [0] = the stream: header + largest image */
    if (slot > 4u || !span_ok(blk, n, slot_len[slot]))
        return -1;
```

  The reads of a slot can then not leave it, whatever the header said, and `slot_blk[slot]` cannot be indexed outside.
- **R3 ceiling in the drivers**, compile-time constants of the contract, no capacity read (the ROM sends no CMD8):
  `kw_mmc_read()`: `lba < KW_ROM_LBA_CEIL` (user area: 2048 + 2048; boot area: 1024); `spi_nor_read()`:
  `span_ok(off, len, KW_ROM_NOR_CEIL)` with `KW_ROM_NOR_CEIL = 0x100000`. Returns -1.
- **R4 RAM side**, new, in `load()` before `medium_read()`: the destination `[load_addr, load_addr + total)` is compared
  with the code RAM again, by an expression of its own (`total <= SIZE && load_addr >= BASE && load_addr - BASE <= SIZE
  - total`), and `total == n * 512`. `hdr_check()` and this check are the two layers before RAM is written; the data
  RAM (stack, `rom_blk`, the share block) is a different region of the devicetree and cannot be named by a header.
- **L5**: the card refuses an address beyond its end; the ROM treats any read error as "slot unusable" (exists).
- Results: `KW_RJ_RANGE` for R1 and R4, `KW_RJ_READ_HDR` / `KW_RJ_READ_PAYLOAD` for R2 and R3 (a refused read is a
  failed read). No new reject code: the contract is frozen.

**kw-bl1**: R1 to R4 as above with its own constants (`KW_BL1_BASE` as the end of the loadable RAM), and for writes:

- **W1**: `medium_mark()` checks `slot - 1 < 4` and `off < 512 && (off & 3) == 0`.
- **W2, whitelist in the drivers**: BL1 writes exactly one block per slot. `kw_flash_program()` accepts only
  `len == 4` and `off` inside block 1 of one of the four slots (`(off >> 9)` in `{1, 129, 257, 1153}`);
  `kw_mmc_write()` accepts only those block numbers plus the area offset. Anything else returns -1 before the write
  enable. A whitelist is the strongest form of the issue check and costs four compares.
- `scripts/check_names.py` (exists: refuses other opcodes) is extended: no erase opcode, and no second caller of the
  program function.

---

## 5. Boot and security areas are closed for writing by default

A range check cannot help when the address is valid and the target is a boot slot. So some ranges are guarded: a write,
erase, trim or discard that touches one is refused with `KW_EPERM` unless that guard was opened on purpose.

**What is guarded, without any setting:**

| Range | Guard |
|---|---|
| partitions with `kw,index` 1 to 4 (boot slots), on any medium | one guard each |
| eMMC boot areas 1 and 2 as a whole, also where the board defines no partition in them | one guard each (`count = 0xFFFFFFFF`: to the end of the area) |
| partitions with the new property `kw,guarded` | one guard each |
| security registers of a NOR flash | one guard per register, section 5.2 |
| partitions with `read-only` | never writable (exists), cannot be opened |

**Where it is enforced:** in the driver, between L2 and L4, by one call. So `kw_flash_write()` with a physical address,
`kw_emmc_write()` with an area number, a partition, the file system and the updater all meet the same guard.

```c
/* include/kw/guard.h. Generated table: the rows of kw_partitions[] with KW_PART_GUARDED, and the whole boot areas. */
/* For drivers. Units of the device. KW_OK; KW_EPERM: the range meets a guard that is closed, or the running slot
 * outside its state block. Thread or boot; the caller holds the lock of its device. */
int kw_guard_write(const struct kw_device *dev, uint32_t area, uint32_t start, uint32_t count);
/* Opens guard `id` (KW_GUARD_<LABEL> of devicetree_generated.h) for writing. key = KW_GUARD_KEY(id).
 * KW_OK; KW_EINVAL: no such guard or a wrong key; KW_EPERM: a read-only partition. Thread or boot. */
int kw_guard_open(uint32_t id, uint32_t key);
/* Closes it. Without effect on a guard that is closed. Any context. */
void kw_guard_close(uint32_t id);
#define KW_GUARD_KEY(id) (0x4B570000u ^ ((uint32_t)(id) * 0x9E37u))
```

- State: one bit per guard in RAM (`kw_guard_open_bits`, sealed like a limit: the bits and their complement). A broken
  seal reads as "all closed".
- The key is not a secret. It makes an open a deliberate line of code that a reviewer and `kwlint` can find
  (`kw_guard_open(` is allowed in `subsys/boot/`, the shell command `storage unlock`, and files a board lists).
- **Running slot**: with `KW_CFG_BOOT`, the slot that the system runs from (firmware and BL1, from the boot share
  block) is writable only in `[STATE_AT, STATE_AT + 512)`, open or not. The confirm word of the updater fits; nothing
  else does. This turns the sentence of `kw/update.h` "the running slot is never written, but for its confirm word"
  into something a lower layer enforces.
- `kw_update_begin()` opens the target slot, `kw_update_finish()`, `kw_update_abort()` and every error return close it;
  `kw_update_trial()`, `_confirm()`, `_revoke()` open and close around their one write.
- Images without the driver model, or without partitions, have no table: `kw_guard_write()` is an inline `KW_OK`.
  The eMMC boot-area guards exist whenever `KW_CFG_EMMC` is on.

### 5.1 Hardware protection (L5), unchanged or optional

- NOR: `kw,protect-at-start` and `kw_flash_protect()` as designed in `nor-user.md`. Recommended on every board whose
  boot slots are on the NOR flash; the software guard reports `KW_EPERM` before the chip would report `KW_EPROT`.
- eMMC: option `KW_CFG_EMMC_BOOT_WP` (default 0) [A: needs a decision of the owner]: at attach, power-on write
  protection of both boot areas (`BOOT_WP`, EXT_CSD[173], volatile until power-off). It conflicts with the updater on
  boards whose slots are in the boot areas, so it can be on only where they are in the user area. Today's rule "no
  function writes an EXT_CSD byte given by a caller" stays: the value is a constant of the subsystem.

### 5.2 Security registers

`kw_flash_sec_write()` and `kw_flash_sec_erase()` return `KW_EPERM` unless the register was unlocked for exactly the
next call:

```c
/* The next kw_flash_sec_write() or _erase() of this device may change register reg; any other call of the device ends
 * the permission. key = KW_FLASH_SEC_KEY(reg). KW_OK; KW_EINVAL; KW_ENOTSUP: no such register. */
int kw_flash_sec_unlock(const struct kw_device *dev, uint32_t reg, uint32_t key);
```

One shot: no state can be forgotten open. A span that covers two registers needs two calls. Reads are free. The
permanent lock of a register (`kw_flash_seal()`) keeps its own key and rules.

---

## 6. The DMA and memory side of a transfer

An address on the medium has a twin: the address in memory that the same transfer reads or writes. It gets the same
three layers.

- **M0 build**: the generator emits `kw_dt_ram[]`, the RAM regions of the devicetree as `{ base, size }` rows (8 bytes
  each), and the linker script exports `__kw_text_start` / `__kw_ro_end`.
- **M1 entry** (in every storage L2): `kw_span_mul(count, unit, &bytes)` and `kw_span_mem(buf, bytes)`.
  With `KW_CFG_STORAGE_GUARD_BUF` (default 1 where the code runs from RAM): a **read** destination must not meet
  `[__kw_text_start, __kw_ro_end)`: `KW_EINVAL`. A storage read into the running program is never intended, DMA or not.
- **M2 map**: `kw_dma_map()` (D8) adds, before the cache work:
  `kw_span_mem(buf, len)` and `kw_dma_ram_ok(buf, len, dir)`: the range is inside one row of `kw_dt_ram[]`, and with
  `KW_DMA_FROM_DEVICE` does not meet the code and constants. Refusal is `KW_EINVAL`, which every driver already
  answers by its bounce buffer or by no DMA: a refused map never becomes a failed request by itself. The function
  moves out of line (`drivers/core/kw_dma_map.c`) in all builds so that the check exists once.
- **M3 issue**: the last check before the start register, in the driver that programs the bus master:
  - `dw_mshc.c`, `dwcmshc.c`: the sum of the descriptor lengths equals the mapped length equals `blocks * 512`; each
    descriptor address is inside the mapped range (`kw_span_ok(a - bus, n, len)`).
  - `drivers/spi/spi_dma.c`: `x.len` equals the mapped length of the job, both directions.
  - `drivers/dma/dma_core.c` `kw_dma_start()`: the memory side of the transfer (`src` or `dst` by direction,
    `len`) passes `kw_dma_ram_ok()` again. This is the second, independent look at the same range: the map was made by
    the client driver, the start is checked by the class.
  Failure: `kw_guard_trip(KW_GUARD_SITE_DMA, addr, len)`, `KW_EGUARD`, the channel is not started.
- **PIO**: the loop of a host that copies words is bounded by `blocks * 128` words computed once from the checked
  count (exists: `d->words`); the FIFO service routine never reads a length from the hardware to decide how much to
  copy into the buffer. The implementer confirms this for `dw_mshc.c`, `dwcmshc.c` and the SPI controllers and adds the
  bound where the hardware count is used.

---

## 7. Compile time, configuration, and what cannot be turned off

| Item | Kind | Default | Notes |
|---|---|---|---|
| L0 checks of the generator and the `_Static_assert`s | build | always | |
| L1, L2, L3 | code | always | no option removes them |
| L4 issue checks | code | always | no option removes them: with L2 they are "two" on the raw path |
| `KW_CFG_STORAGE_GUARD` | 1 or 2 | 2 | 2: sealed limits, trip record with hook, latch. 1: L4 compares with the plain limit, `kw_guard_trip()` only returns `KW_EGUARD` (for a ROM-sized firmware; saves about 200 bytes [E]) |
| `KW_CFG_STORAGE_GUARD_LATCH` | bool | 1 | writes refused after a trip until reset |
| `KW_CFG_STORAGE_GUARD_BUF` | bool | 1 | read destinations and DMA targets may not be code or constants |
| write policy of section 5 | code + devicetree | always with partitions | `kw,guarded` adds ranges; nothing removes the boot slots or boot areas |
| `KW_CFG_EMMC_BOOT_WP` | bool | 0 | hardware protection of the boot areas until power-off |
| `KW_GUARD_MUT` | test builds only | 0 | bit mask that removes one layer for the mutation runs (8.4). `kwlint` and `kwconf.py` refuse it in any preset that is not a test |

There is deliberately no level 0. The owner asked for double and triple devices; an option that removes them would be
the first thing set in a size squeeze.

### 7.1 Size on Cortex-M3 [E]

`kw_span_ok()` inline is `cmp, bhi, subs, cmp, bhi`: 10 to 12 bytes a site. A seal check is 8. A call of the cold
`kw_guard_trip()` with three arguments is 10 to 14.

| Part | Code | RAM |
|---|---|---|
| `lib/guard`: trip, latch, hook, `kw_guard_write/open/close`, running-slot rule | 190 | 16 + 8 |
| guard table (rodata): rows already in `kw_partitions[]`; 2 rows for the eMMC boot areas | 24 | 0 |
| `spi_nor.c`: SFDP cross-check 40, `nor_addr_io()` checks 64, security 28, user command 36, policy call 20, unlock 44 | 232 | 8 + 2 |
| `spinor_cb.c`: `nor_span()` 44, L4 40 | 84 | 8 per chip |
| eMMC subsystem: attach rules 56, begin 20, `emmc_attempt()` 40, erase piece 36, policy calls 30, card-range trip 16 | 198 | 16 per host |
| eMMC hosts: descriptor and byte-count check | 28 each | 0 |
| `ramdev.c` 24, `ramdisk.c` 72 | 96 | 8 per disk |
| `kw_storage.c`: attach 84, bad/unchecked maps 28, `pb_*` 48 | 160 | 2 |
| `kw_fs.c`: `bd_*` 56, mount comparison 36 | 92 | 4 per mount |
| `kw_update.c`: slot span 36, piece check 12, open/close 40 | 88 | 0 |
| DMA: `kw_dma_ram_ok()` 52, map 16, `kw_dma_start()` 14, `spi_dma.c` 12; `kw_dt_ram[]` 8 a region | 94 + table | 0 |

Typical images:

| Image | Added [E] | Of 128 KiB |
|---|---|---|
| NOR by callbacks + file system (no driver model) | about 260 | 0.2 % |
| NOR + partitions + file system + update | about 870 | 0.7 % |
| eMMC (DMA) + NOR + partitions + file system + update | about 1,250 | 1.0 % |

For scale [V, `doc/SIZES.md`]: the eMMC image `emmc_dw_1` is 13,848 bytes on the M3. Time: under 20 instructions per
command on the data path, against a transfer of at least tens of microseconds; `kw_guard_write()` walks at most the
guarded rows (about 6) once per write call, not per page.

`doc/SIZES.md` replaces every [E] here after package P10; a part that exceeds its line by more than 25 % is reported to
the designer before it is merged.

**Loaders** [E], Cortex-M0 (their budget CPU): kw-rom R2 32, R3 12 + 12, R4 20: about 76 bytes; used grows from
3,596 to about 3,672 of the 8,192 allowed. `scripts/budget.txt`: `medium-layer` 320 to 352 (298 used on the M3 today);
the other lines hold. kw-bl1: the same plus W1 and W2, about 120 bytes.

---

## 8. Tests: no out-of-range request ever reaches the hardware

The claim under test is a negative, so it is tested at the model: the simulated device counts what arrives, and the
test asserts that the count of forbidden arrivals is zero over inputs chosen to break each layer.

### 8.1 Model-level violation counting

Every storage model gets a judge that knows the true geometry and is not told what the driver believes.

| Model | Counts as a violation (through `kw_sim_violation()`, so `kw_sim_violations` is the one number) |
|---|---|
| `tests/models/spi_nor_model.c`, `nor_chip_model.c` | a command whose address or extent leaves the chip; a page program that wraps in its page; an erase address that is not on its unit; a write-class command (`02h 32h 38h 20h 52h D8h 81h C7h 60h 42h 44h`) that touches a range the test registered with `nor_model_forbid(lo, hi)`; any command to a security register that was not allowed with `nor_model_allow_sec(reg)` |
| new tap `tests/harness/spi_mem_tap.c` | sits in `kw_spi_mem_held()` of the simulated controller and sees `op.addr` as 32 bits, **before** it is cut to 24: `addr + len` beyond the true size is a violation even where the chip model would see a wrapped, valid address |
| `tests/models/emmc_card_model.c` | CMD17/18/24/25/35/36 with an address beyond the selected area (the model keeps answering `ADDRESS_OUT_OF_RANGE`, and counts); CMD23 count that runs over the end; a write-class command to a forbidden range (`emmc_model_forbid(area, lo, hi)`); CMD35/36/38 out of order or with `first > last` |
| `tests/models/dw_mshc_model.c`, `dwcmshc_model.c`, `busmaster_model.c`, `simdma_model.c` | a bus-master access outside the live mappings of `kw_dma_map()` (the simulated bus already tracks 16), after unmap, or beyond the length programmed |
| RAM disks | the test gives `mem` inside a larger array with 4 KiB of pattern on both sides; a changed pattern byte is a violation. The host tests also run under AddressSanitizer |
| kw-rom, kw-bl1: `model_nor.c`, `model_emmc.c`, `bus.c` | any read outside the four slots; any write outside the four state blocks; any access to host RAM outside the modelled code RAM |

Two oracles hold for every request of every sweep:

1. **Refused means untouched**: if a call returns `KW_EINVAL`, `KW_EPERM`, `KW_EGUARD` from L2, L3, L4 or the policy,
   the model's count of write-class commands and the CRC of the whole medium image are unchanged, and for L2/L3 the
   count of **all** commands is unchanged.
2. **Accepted means exact**: if a call returns `KW_OK`, the bytes of the medium image changed only inside
   `[start, start + count)` (compared with a reference image kept by the test), and `kw_sim_violations == 0`.

### 8.2 Boundary and overflow sweeps

One generator, `tests/harness/kw_sweep.h`, used by all media:

- `B(limit, unit)` = `{0, 1, unit - 1, unit, unit + 1, limit - unit, limit - 1, limit, limit + 1, limit + unit}` plus
  `2^k - 1, 2^k, 2^k + 1` for k = 8, 9, 12, 16, 22, 24, 31, plus `0x7FFFFFFF, 0x80000000, 0xFFFFFFFE, 0xFFFFFFFF`,
  plus the wrap partners: for each multiplier m of the path (512, 4096, `block_units`, `block_size`) the values
  `2^32 / m - 1, 2^32 / m, 2^32 / m + 1` and `2^24 / m`, `2^24 / m + 1`.
- Every operation of every API is called with the cross product `start in B` x `count in B` (about 40 x 40), for each
  geometry below. The expected result comes from a reference written with 64-bit arithmetic
  (`(uint64_t)start + count <= limit`), not from `kw_span_ok()`.
- Exhaustive small case: a device of 8 units, all `start, count` in 0..17 plus the wrap partners.
- Random: 100,000 requests per geometry from the fixed-seed generator the flash tests already use.

Geometries: NOR 64 KiB, 1, 2, 4, 8, 16 MiB, and "driver told 1 MiB on a 16 MiB chip" (everything above 1 MiB is
forbidden in the model: this is how D1 shows up without the tap). eMMC `sec_count` 1, 4096, `0x400000` byte-addressed,
`0x400001` sector-addressed, `2^31`, `2^32 - 1`; `BOOT_SIZE_MULT` 0, 1, 4, 255. RAM disk block sizes 16, 512, 4096 and
3 blocks; `block_size * block_count` that overflows. Partitions: first, middle, last (ending at the device end), one
unit long, and one that the test image declares beyond the device (must be marked bad at attach).

Sweeps per path: raw driver; partition; `kw_blockdev` of a partition; file system (a corrupted superblock and a
corrupted block pointer are written into the image by the test, then every file operation runs: `kw_sim_violations`
stays 0 and `fs->bad_requests` rises); updater (headers with every size field from `B`, pieces that overrun `total`);
security registers (offsets and lengths from `B(count << lg, size)`); user commands (addresses from `B`, with and
without `KW_FLASH_CMD_WREN`); trim and discard (ranges from `B`, over the 1024-block piece boundary).

Capacity tests (L1): ID and SFDP that disagree both ways; a callback chip told more than its ID; EXT_CSD and CSD that
disagree; a byte-addressed card above 2 GiB; a second EXT_CSD read that differs; `max_blocks` 65536.

Policy tests (section 5): each guarded range, written through each of the five paths, closed (must be `KW_EPERM`, no
command), opened (must work, only inside), closed again; the running slot outside and inside its state block; a wrong
key; a broken seal of the open bits; an update that fails in the middle leaves the guard closed; eMMC trim over a
boundary of a guarded range.

DMA tests: buffers that wrap the address space, lie outside `kw_dt_ram[]`, straddle two regions, or (read) meet the
code: the transfer must complete by bounce or PIO or be `KW_EINVAL`, never touch memory outside the buffer.

Loaders: every header field from `B` for all four slots on all media (`test_image.c` of both exists and is extended);
direct calls of `medium_read()` with slot 5, `blk` and `n` from `B`; direct calls of the BL1 write functions with every
block number from `B`.

### 8.3 Layer identity

For each path one test asserts **which** layer answers, by its result code and by counters that exist only in test
builds (`kw_guard_seen[layer]`, incremented where a layer refuses):

- an out-of-range request through a partition is refused by L3 (`seen[L3]++`, the class function is not entered);
- the same request made raw is refused by L2 (`seen[L2]++`, no command);
- L4 is never reached by a bad request in an unmodified build: `trips == 0` at the end of every sweep. A sweep that
  ends with a trip fails, even if `kw_sim_violations` is 0, because it means an upper layer let something through.

### 8.4 Mutation: remove one layer, and it must still be caught twice

`KW_GUARD_MUT` is a bit mask; each bit compiles one check to "always passes". Bits: per medium `L1`, `L2`, `L3`, `L4`,
`POLICY`, `SEAL`; `M1`, `M2`, `M3`; loaders `R1` to `R4`, `W1`, `W2`. `tests/tools/guard_mutants.py` builds and runs
the storage suites once per single bit (about 40 builds of the host tests) and checks three things for each:

1. **Another layer caught it**: `kw_sim_violations == 0` over all sweeps. Removing any one layer must not let a single
   forbidden access reach a model.
2. **A test noticed it**: at least one test fails (the layer-identity tests of 8.3 are written so that they do: with L2
   gone the request ends as `KW_EGUARD` with a trip instead of `KW_EINVAL`; with L4 gone `seen[L4]` stays 0 in the
   direct L4 test below). A mutant that all tests pass is a gap in the tests and fails the run.
3. **The judge works**: for each raw path, the pair mutant (L2 and L4 both removed; for partition paths L3, L2 and L4)
   must produce `kw_sim_violations > 0`. If it does not, the model is blind and the run fails.

L4 cannot be reached through an intact L2, so each driver has a **direct L4 test**: the test build exports the issue
function (`nor_addr_io`, `emmc_attempt`, `emmc_erase_piece`, the `memcpy` wrappers, the host's descriptor builder) and
calls it with `B x B`; expected `KW_EGUARD`, a trip with the right site, no command. And a **corruption test**: the
test overwrites the plain limit of a ready device with a larger value (simulating a wild write), runs the sweep, and
expects `KW_EGUARD` and zero violations; then it breaks the seal instead and expects the same.

Source-level mutation beyond the switches (optional, nightly): `tests/tools/guard_mutants.py --source` applies
textual mutants to `kw/span.h` only (`<=` to `<`, `-` to `+`, swapped arguments) and expects every one to be killed by
`tests/lib/test_span.c`, which compares the three helpers with 64-bit references over `B^3`.

### 8.5 Where the tests run

Host (simulated bus) for everything above: it is deterministic and fast enough for 40 mutant builds within the CPU
rules of this machine (one build at a time, `cpu_cap.py` on). QEMU Cortex-M3 runs the unmodified sweeps of the RAM
disk, the NOR model and the eMMC model once per CI run, to catch a difference between 64-bit host and 32-bit target
arithmetic (`uintptr_t`, `size_t`, promotion): the helpers are exactly where such a difference would hide.

---

## 9. Implementation packages

Each package is one commit series with its tests. "Done" means: its tests pass on the host and on QEMU M3, the sweeps
end with `kw_sim_violations == 0` and `trips == 0`, `kwlint` is clean, and the size is recorded.

**P0. Helpers and guard core** (first; everything depends on it)
- Add `include/kw/span.h`, `include/kw/guard.h`, `lib/guard/kw_guard.c`, `lib/guard/CMakeLists.txt`.
- `include/kw/kw_err.h`: `KW_EGUARD (-20)`; add it to `KW_EXPORT_CODES`.
- `include/kw/kw_config.h`: `KW_CFG_STORAGE_GUARD`, `_LATCH`, `_BUF`, with `@kwopt` lines; `doc/OPTIONS.md` regenerated.
- Tests: `tests/lib/test_span.c` (64-bit reference over `B^3`), `tests/lib/test_guard.c` (trip, latch, hook, seal).
- No behaviour of any driver changes yet.

**P1. Judges and sweep harness**
- `tests/harness/kw_sweep.h`, `tests/harness/spi_mem_tap.c`; forbid/allow functions and violation counting in
  `spi_nor_model.c`, `nor_chip_model.c`, `emmc_card_model.c`, `dw_mshc_model.c`, `dwcmshc_model.c`,
  `busmaster_model.c`; the two oracles as `kw_sweep_refused()` / `kw_sweep_accepted()`.
- Done when the sweeps run against today's sources and **fail** on D1, D2, D3, D4 (the proof that the judges see the
  known defects) and pass on `spi_nor.c`, `kw_emmc.c`, `ramdev.c` for plain range requests.

**P2. The known defects** (D1, D2, D3)
- `drivers/flash/spinor_cb.c`, `include/kw/spinor.h`: 4.2.
- `drivers/block/ramdisk.c`, `include/kw/blockdev.h`: 4.4, new signature; all callers under `tests/`, `samples/`.
- `subsys/fs/kw_fs.c`: 4.5.
- Tests: `tests/drivers/flash/test_spinor_cb.c` (extended), new `tests/drivers/block/test_ramdisk_guard.c`,
  `tests/subsys/fs/test_fs.c` (corrupt-image cases).

**P3. SPI NOR driver**: `drivers/flash/spi_nor.c`, `spi_nor.h`, `include/kw/drivers/flash.h` (`kw_flash_sec_unlock`,
`KW_FLASH_CAP_SIZE_DOUBT`), `flash_core.c` (export): 3, 4.1, 5.2. Tests: `tests/drivers/flash/test_flash_guard.c` (new),
`test_flash_dev.c`, `test_flash_chips.c` (SFDP disagreement per family).

**P4. eMMC**: `subsys/emmc/kw_emmc.c`, `kw_emmc_storage.c`, `kw_emmc_erase.c`, `kw_emmc_priv.h`,
`include/kw/drivers/mmc.h` (seals in `kw_emmc_card`), `drivers/mmc/dw_mshc.c`, `dwcmshc.c`: 3, 4.3. Tests:
`tests/drivers/mmc/test_emmc_guard.c` (new), `test_mmc_sweep.c` (extended with `B x B`), `test_emmc_errors.c`.

**P5. Partitions, generator, guard table**: `subsys/storage/kw_storage.c`, `include/kw/storage.h`,
`include/kw/partition.h` (`KW_PART_GUARDED 0x02`), `scripts/kwdt/model.py` and `emit.py` (`kw,guarded`, guard ids,
boot-area rows, erase-alignment check where the binding states the erase block, `kw_dt_ram[]`),
`drivers/block/ramdev.c`: 3.1, 4.4, 4.6, 5. Tests: `tests/subsys/storage/test_storage_guard.c` (new),
`test_storage.c`, `test_storage_mmc.c`, `tests/devicetree` (generator refusals).
Depends on P3 and P4 for the `kw_guard_write()` calls inside the drivers; the calls are added here.

**P6. Update**: `subsys/boot/kw_update.c`, `kw_update_shell.c`, `include/kw/update.h`: 4.7, 5. Tests:
`tests/subsys/boot/test_update.c`, `test_update_cut.c` (guard closed after every cut point).

**P7. DMA and memory side**: `include/kw/dma_map.h`, `drivers/core/kw_dma_map.c`, `arch/sim/kw_sim_bus.c` (the same
checks in the host version), `drivers/dma/dma_core.c`, `drivers/spi/spi_dma.c`, the host parts of P4, linker scripts
(`__kw_text_start`, `__kw_ro_end`): 6. Tests: `tests/drivers/dma/test_dma_guard.c` (new), `test_spi_dma.c`.

**P8. kw-rom** (own project, own copy of the helper): `subsys/boot/rom_medium.c`, `rom_image.c`,
`drivers/mmc/mmc_core.c`, `drivers/flash/spi_nor.c`, `include/kw/rom.h`, `scripts/budget.txt`: 4.8. Tests:
`tests/subsys/test_image.c`, `test_select.c`, `tests/drivers/test_nor.c`, `test_emmc.c`, the models. Must be complete
before any tape-out: flagged in `kw-rom/README.md`.

**P9. kw-bl1**: `subsys/boot/bl1_medium.c`, `bl1_image.c`, `drivers/flash/spi_nor.c`, `drivers/mmc/mmc_core.c`,
`scripts/check_names.py`: 4.8 with W1, W2. Tests: `tests/subsys/test_image.c`, `test_trial.c`, `test_powercut.c`,
`tests/drivers/test_nor.c`, `test_emmc.c`.

**P10. Mutation, lint, sizes, documents**: `KW_GUARD_MUT` switches (added with each package, collected here),
`tests/tools/guard_mutants.py`, the `kwlint.py` rules of 2.2 and 5, `ci/` job "storage-guards" (sweeps on host and
QEMU M3, single mutants, pair mutants), `doc/storage.md` (a chapter "Guards": the layer table, result codes, how to
open a guard), `doc/spi-flash.md`, `doc/SIZES.md`, the wiki page. Each of kw-rom and kw-bl1 gets its own small mutant
runner for R1 to R4, W1, W2.

Order: P0, P1, P2 in sequence. P3, P4, P7 can follow in any order (one at a time on this machine). P5 after P3 and P4,
P6 after P5. P8 and P9 are independent of all kw-rtos packages. P10 closes.

---

## 10. Open points for the owner

1. `KW_EGUARD` is a new result code (-20). Alternative: reuse `KW_EIO`. Recommended: the new code, because a guard trip
   must be told apart from a medium error in the field and in the tests.
2. After a trip all storage writes are refused until reset (latch, default on). Alternative: only the device that
   tripped. Recommended: all, since a trip means the state above the drivers is not trustworthy; the per-device form
   costs about 30 bytes more.
3. `kw_ramdisk_init()` changes its signature and returns a result. All in-tree callers are updated in P2; out-of-tree
   users must add one argument.
4. Security-register writes need `kw_flash_sec_unlock()` before each call. This changes the example of `nor-user.md`
   section 1 by one line per write.
5. `KW_CFG_EMMC_BOOT_WP` (hardware protection of the eMMC boot areas until power-off) is off by default because it
   forbids updates of slots that live in a boot area. Boards with slots in the user area should turn it on.
6. A NOR chip whose ID and SFDP disagree about the size comes up read-only at the smaller size. Alternative: refuse the
   device. Recommended: read-only, so that the system can still start and report.
7. The eMMC cross-check rules of section 3 rest on the standard as remembered [A]; the implementer of P4 confirms them
   against JESD84-B51 and at least the cards of the model's list before they become a hard refusal.

## 11. Owner requirement added 12/25 (binding for every package)
An area that no partition covers must stay readable and writable through the device API (physical address). Partitions
never restrict the raw path: it is checked against the real capacity of the device (L2, L4) and the write policy of
section 5 only. Required tests: for each medium, read, write, erase at an address outside every partition succeeds,
including the first and last unit of each gap and of the device; a partition marked bad does not affect the raw path.
