# Boot loaders: the second layer for the five places that had one

Kairos Works (kw). Design note for `kw-rom` (16 KiB mask ROM) and `kw-bl1`, written 2026-12-25 against commit `5410ed6`.
It continues `storage-guards.md` (section 4.8, the loaders) and keeps its rules of independence (2.1): another function,
another copy of the limit, another unit, or a fixed limit. No source of the repository was edited.

Tags: [V] read in the source. [M] compiled and measured in a trial copy (arm-none-eabi-gcc 13.3.1, `-Os`). [T] shown by the
host tests of the trial copy (ASan + UBSan). [A] assumption to confirm. [E] estimate.

The trial copy is `work/tmp-second-layer/fin`, not in the repository (both projects, every step below applied). It is a
scratch tree, not a patch to take over: its tests were adapted only as far as needed to see what changes. It can be deleted
when this note has been implemented.

The two projects stay separate: every line below is written twice, once with `KW_ROM_*` / `rom_blk`, once with `KW_BL1_*` /
`bl1_blk`. Nothing is shared but the numbers of the boot contract.

---

## 1. Result

Every one of the five items gets a second layer. None had to be given up. Two of them keep a limit that is named in 1.2.

| Item | Second layer | Where | Cost, bytes [M] (M0 / M3) |
|---|---|---|---|
| (a) slot number | the image layer refuses a slot that does not exist before it asks the medium layer; the loop over a pair stops at 2 | `examine()`, `*_boot_pair()` | image +16..28 |
| (a) first block, wrap | no sum is formed between R2 and R3: the drivers get first block and block number apart and check both; the eMMC driver gets a floor | `kw_mmc_read()`, `spi_nor_read()` | eMMC +4..12, NOR -8..+16, medium -4..0 |
| (b) wrong word, eMMC | the driver reads the state block again itself and takes one word, at an offset it checked itself, from the caller | BL1 `kw_mmc_write()` | eMMC +52..60, medium +4..8 |
| (c) address type | "byte" is tested against behaviour at every identification; "sector" is tested before every block whose number is also a legal byte address | `kw_mmc_init()`, `kw_mmc_read()` | eMMC: ROM +146 / +148, BL1 +114 / +116 |
| (d) NOR under 1 MiB | after a valid header the block 0x80000 further on is read: the same header there = the chip ignores address bit 19 | new `medium_repeats()`, `examine()` | medium +96, image +16..20 |
| (e) medium in RAM | kept twice, the second inverted; one reader, `medium_cur()`, returns 0 when they differ | medium layer of both | medium +32..36, `.bss` +4 |

Whole image [M]: kw-rom `ref_m0` 3780 -> 4104 (+324), `ref_m3` 3560 -> 3868, largest board `ref_m0_t` 3900 -> 4220, gate 8192.
kw-bl1 `ref_m3` 4004 -> 4344 (+340), `ref_m0` 4052 -> 4416, largest board `ref_m0_rec` 4452 -> 4824, gate 8192.

### 1.1 Budgets that grow

| Project | Line of `scripts/budget.txt` | Now | New | Largest use after the change [M] | Paid by |
|---|---|---|---|---|---|
| kw-bl1 | `emmc-device` | 832 | **1088** (+256) | 1010 (`ref_m0`) | `hooks` 1536 -> 1280 (uses 2 bytes today [M]) |
| kw-bl1 | `medium` | 448 | **608** (+160) | 552 (`ref_m0_rec`) | `emmc-host` 1024 -> 896 (uses at most 590 [M]; 896 is what the ROM gives its host) |
| kw-bl1 | `image`, `nor`, `stream` | 1152, 544, 192 | unchanged | 1000, 524, 132 | |
| kw-rom | `emmc-device` | 640 | **768** (+128) | 712 (`ref_m3`) | the gate: the sum of the lines goes 6816 -> 7104 of 8192 |
| kw-rom | `medium-layer` | 352 | **512** (+160) | 444 | the gate |
| kw-rom | `spi-nor`, `image`, `stream` | 320, 1024, 192 | unchanged | 314 (was 318), 852, 140 | |

kw-bl1 has a test that the lines sum to at most 8192 (`tests/tools/test_checks.py`, `test_budget_of_the_project`) [V]: the
sum goes 8032 -> 8064. That is why two reserves shrink. If the owner wants `emmc-host` left alone: `hooks` 1536 -> 1152
gives the same sum. Shrinking a reserve is the owner's decision (section 11, O1).

1088 and not 1024 for the eMMC driver of BL1: the measured 1010 leaves 14 bytes at 1024, and the answer to O3 may still add
a few lines there.

### 1.2 What stays with one layer, and why

- **(c) against a device that lies the same way every time.** The device's own statement is the first layer; a device that
  repeats the lie passes it. The behaviour test is then the only thing that *prevents* the foreign read; header checks and
  CRC still *contain* it. A second preventing layer needs a second source for the address type. The only one is the
  capacity in EXT_CSD (SEC_COUNT): CMD8, a new command in a ROM whose contract says "not used: EXT_CSD", about 60 bytes [E],
  and it is weaker evidence than the behaviour itself. Not proposed.
- **(d) against a chip that does not wrap.** The test finds a chip that ignores the address bits above its size, which is
  what serial NOR does [A2]. A chip that answered 0xFF behind its end would pass; it brings no foreign data, only erased
  bytes, and the CRC of the image refuses them. A second source for the capacity does not exist at a price a mask ROM can
  pay: the capacity byte of the JEDEC ID is a habit of the vendors, not a rule, and a wrong guess would lock out a good
  chip for the life of the mask; SFDP costs about 100 bytes and a third opcode [E].
- **The value of the tried word** is not an address and gets no layer of its own: section 4.3.

---

## 2. Three findings the trial made on the way

- **F1. R3 of the eMMC has no floor [V].** `kw_mmc_read()` checks `lba >= KW_*_LBA_CEIL` only. In the user layout the slots
  begin at block 2048 (ROM) and BL1's at 2304. With R2 out, `2048 + slot_blk[slot] + blk` wraps: for slot 1, `blk` = 0xFFFFFFFF is
  block 2047 and `blk` = 0 - 2048 is block 0. Every block below the slots can be reached, and all are below the ceiling. So "R2 and R3" was one
  layer for a wrapped sum. Section 3.2 closes it.
- **F2. A byte device that says "sector" makes the ROM read a foreign block in the user layout [T].** The header of slot 1
  is block 2048; 2048 is a legal byte address, block 4 of the user area. The device delivers it. The judge of the host tests
  did not see it because `cmd17()` of the eMMC model skips the judge for exactly these cases (`card.says_other`). With the
  skip removed and the driver as it is today: `FORBIDDEN: read outside of the slots: area, offset (0, 800)`. In the boot
  layout the same happens at block 512 of an area (payload block 384 of slot 3 or 4) when a re-identification in the middle
  of a load gets a different answer. Section 5.2 closes both.
- **F3. `nslots` is not bounded [V].** `*_boot_pair()` writes `c[i]` for `i < nslots` into `struct cand c[2]`. All three
  callers pass 1 or 2. Section 3.1 bounds it.

---

## 3. (a) A slot that does not exist, a first block that wraps

### 3.1 Slot number: the image layer checks first

Layers after the change: the constants of the callers; the image layer (new); R2 in `medium_read()`; R3, which now holds
the first block inside the slots whatever table index produced it (3.2).

**kw-rom, `subsys/boot/rom_image.c`, `examine()`** - before the first `medium_read()`:

```c
    c->rank = 0;
    if (slot > 4u)
        return KW_RJ_NONE;              /* no such slot: nothing is asked of the medium layer */
    if (medium_read(slot, 0, 1, rom_blk))
        return KW_RJ_READ_HDR;
```

**kw-bl1, `subsys/boot/bl1_image.c`, `examine()`** - BL1 examines the stream (0) and the firmware slots only:

```c
    c->rank = 0;
    if (slot && slot - 3u > 1u)
        return KW_RJ_NONE;              /* not the stream, not slot 3 or 4: nothing is asked of the medium layer */
    if (medium_read(slot, 0, 1, bl1_blk))
        return KW_RJ_READ_HDR;
```

`KW_RJ_NONE` (0) and not `KW_RJ_READ_HDR`: it is the only way a test can tell this layer from R2, which answers 0x10. The
rank is 0, so nothing is loaded; `set_rej()` ignores a slot outside 1..4 (BL1: 3..4) [V], so nothing reaches the shared
block. `load()` and `mark()` are reached only for a slot that `examine()` accepted.

**Both, `*_boot_pair()`**:

```c
    for (i = 0; i < nslots && !(i > 1u); i++) {
```

Written with `!(i > 1u)` so that the mutation test can take the guard out by replacing `i > 1u` with `0`.

The variant "check `slot0` and `nslots` once at the top of `*_boot_pair()`" was tried and costs 56 to 88 bytes more on the
M3 [M] (the compiler stops merging the two calls). Not used.

### 3.2 First block: the drivers get the parts

Principle: between R2 and R3 nothing is added that could wrap. `medium_read()` passes the first block of the slot (a
constant or a table entry) and the block number inside the slot (what R2 checked) as two arguments. R3 checks each against
its own limit and only then adds. A wrapped or huge `blk` cannot become a small sum any more.

The cheaper idea, a fixed limit on `blk` inside the loop of `medium_read()`, was rejected: it would sit in the same
function as R2, a few lines below it, and a jump over R2 would jump over it too.

**New constants**, in `include/kw/boot_share.h` of each project, next to the ceilings:

```c
/* kw-rom */
#define KW_ROM_LBA_FLOOR (KW_DT_BOOT_EMMC == 2 ? 2048u : 0u)    /* first block of slot 1 */
#define KW_ROM_LBA_ODD   (KW_DT_BOOT_EMMC == 2 ? 2049u : 1u)    /* section 5.1 */
/* kw-bl1 */
#define KW_BL1_LBA_FLOOR (KW_DT_BOOT_EMMC == 2 ? 2304u : 128u)  /* first block of slot 3 (boot layout: of slot 3 and 4) */
#define KW_BL1_LBA_ODD   (KW_DT_BOOT_EMMC == 2 ? 2305u : 129u)  /* section 5.1 */
```

**`include/kw/drivers/mmc.h`** (both): `int kw_mmc_read(const struct kw_device *dev, uint32_t area, uint32_t first,
uint32_t blk, uint8_t *dst);` - "block `blk` of the slot that begins at block `first`; -1 without any command when `first`
is outside the slots or `blk` is behind their end".

**`drivers/mmc/mmc_core.c`, `kw_mmc_read()`** (BL1 shown; the ROM with `KW_ROM_*`):

```c
int kw_mmc_read(const struct kw_device *dev, uint32_t area, uint32_t first, uint32_t blk, uint8_t *dst)
{
    uint32_t t, lba = first + blk;      /* used only behind the checks, where it cannot have wrapped */

    if (area > 2u || first - KW_BL1_LBA_FLOOR > KW_BL1_LBA_CEIL - KW_BL1_LBA_FLOOR || blk >= KW_BL1_LBA_CEIL - first)
        return -1;
```

Keep the three conditions as three texts joined by `||` in this order: the mutation test takes each out alone. With
`first` inside [floor, ceiling], `ceiling - first` cannot wrap, and `blk < ceiling - first` means `first + blk < ceiling`.

**`include/kw/drivers/flash.h`** (both): the `read` member and `kw_flash_read()` become
`(const struct kw_device *dev, uint32_t first, uint32_t blk, uint8_t *dst)`: one block of 512 bytes. Nobody reads another
length today [V].

**`drivers/flash/spi_nor.c`, `spi_nor_read()`** (BL1 shown):

```c
static int spi_nor_read(const struct kw_device *dev, uint32_t first, uint32_t blk, uint8_t *dst)
{
    const struct spi_nor_cfg *c = dev->cfg;
    uint32_t r, len = 512;

    if (first > KW_BL1_NOR_CEIL >> 9 || blk >= (KW_BL1_NOR_CEIL >> 9) - first)
        return -1;                                      /* behind the slots: nothing is sent */
    ...
    r = address(c->bus, r, (first + blk) << 9);
```

In the ROM the address is `off = (first + blk) << 9;` set behind the check, before the loop that shifts it out.

No floor for the NOR: the slots begin at 0 in the ROM, and BL1 needs the header block of slot 2 for section 6. A block
below BL1's slots on the NOR is the ROM's own BL1 pair, not foreign data.

**`subsys/boot/*_medium.c`, `medium_read()`** - the three calls:

```c
            if (kw_mmc_read(KW_DEV_BOOT_MMC, 2u - (slot & 1u), slot > 2u ? 128u : 0u, blk, dst))
            if (kw_mmc_read(KW_DEV_BOOT_MMC, 0, 2048u + slot_blk[slot], blk, dst))
            if (kw_flash_read(KW_DEV_BOOT_FLASH, slot_blk[slot], blk, dst))
```

**`_Static_assert`s**, next to the two that tie the ceilings to the slots today (`*_medium.c`):

```c
/* kw-rom */
_Static_assert(KW_ROM_LBA_FLOOR + ((KW_DT_BOOT_EMMC == KW_MEDIUM_EMMC_USER ? KW_ROM_NOR_CEIL : KW_SLOT_BL1 + KW_SLOT_FW) >> 9) ==
               KW_ROM_LBA_CEIL, "the slots begin where the driver of the eMMC begins");
/* kw-bl1 */
_Static_assert(KW_BL1_LBA_FLOOR == (KW_DT_BOOT_EMMC == KW_MEDIUM_EMMC_USER ? 2048u + (2u * KW_SLOT_BL1 >> 9) : KW_SLOT_BL1 >> 9),
               "the firmware slots begin where the driver of the eMMC begins");
```

**The stream** has no address, so it gets a fixed limit of its own (both, `subsys/stream/stream.c`, `stream_read()`,
+4 bytes [M]):

```c
    if (blk < pos || blk >= KW_SLOT_FW >> 9)
```

---

## 4. (b) A wrong word inside the right state record (kw-bl1, eMMC)

### 4.1 Decision

Today W2 of the eMMC checks the place of the block and then sends 512 bytes the caller made. After the change the driver
trusts the caller for one word only:

1. the place list, as today;
2. the offset of the word: one of 32, 48, 64, 80 (a copy of the limit of `medium_mark()`, in another file);
3. the driver takes the word at that offset from the caller's buffer, **reads the block again from the device** into the
   buffer, puts the word back and writes.

A stray write to `bl1_blk` between `mark()`'s read and the write can now change the tried word and nothing else: the
confirm word, the trial word and the other three tried words come from the medium a moment before the write.

### 4.2 Instructions

**`include/kw/drivers/mmc.h`**: `int kw_mmc_write(const struct kw_device *dev, uint32_t area, uint32_t lba, uint8_t *rec,
uint32_t off);` - "sets the 4 bytes at `off` of the state record at `lba` to those at `rec + off`; the rest of `rec` is
overwritten with the block as the device holds it. -1 without a write when the place is not a state record of a firmware
slot or `off` is not a tried word."

**`drivers/mmc/mmc_core.c`**:

```c
int kw_mmc_write(const struct kw_device *dev, uint32_t area, uint32_t lba, uint8_t *rec, uint32_t off)
{
    uint32_t r, cmd = KW_MMC_CMD24, *w = (uint32_t *)(void *)(rec + off), v;

    /* Block 1, the state record, of slot 3 or 4 (contract 3): BL1 has nothing else to write. */
    if (<the place list, unchanged>)
        return -1;
    if ((off & 15u) || off - 32u > 48u)
        return -1;                      /* not a tried word: nothing is read from the caller, nothing is sent */
    if (damaged())
        goto fail;                      /* before the read below, which would repair the state and hide the damage */
    v = *w;
    if (kw_mmc_read(dev, area, lba - 1u, 1u, rec))
        return -1;                      /* the record as the device holds it: the caller's copy is not written */
    *w = v;
    if (damaged())
        goto fail;
    <as today, with rec in place of src in kw_mmc_host_write512()>
```

`lba - 1u` is the first block of the slot (the place list allows no other `lba`), so the read goes through R3 of 3.2 with
`blk` = 1. The first `damaged()` has to stay in front of the read: without it the trial showed `what the driver knows,
damaged: slot 3 was written` [T], because the read re-identifies the device.

**`subsys/boot/bl1_medium.c`, `medium_mark()`**: pass `off` as the fifth argument of both `kw_mmc_write()` calls. `mark()`
does not change: it still reads, sets the word, calls `medium_mark()` and reads back.

`scripts/check_names.py` accepts this as it is [T]: `kw_mmc_write()` is still named by `medium_mark()` alone, and CMD17 is
on the list of commands.

### 4.3 The value of the word

The driver cannot check the value: it is `hdr_crc ^ 0x44495254` and the header is not its business. A wrong value reads as
"not set" (contract 2.4) and `mark()` compares after its read-back, so no trial starts on it. What remains: a word that was
already set and is overwritten with a wrong value counts one trial too few. That needs a wrong `word` index that passes W1
and a wrong value in the same start. No layer is proposed for it. If the owner wants one: the driver reads block 0 of the
slot first and refuses when `v != w[31] ^ KW_K_TRIED`, one more CMD17 per mark and about 24 bytes [E] (O3).

---

## 5. (c) An eMMC that names the wrong address type

Bit 30 of the answer to CMD1 has no CRC. Today "byte" must be said twice. A device (or a line fault) that says the wrong
thing both times passes.

### 5.1 "Byte" is tested against behaviour

A device that takes byte addresses refuses a block of 512 bytes at an address that is no multiple of 512 [A1]. A device
that counts sectors delivers it. So, in every identification that ends with "byte": read one block at an odd address that,
taken as a sector number, lies inside the slots. Data arrives = the device counts sectors = the medium is refused.

`KW_*_LBA_ODD` is block 1 of the first slot the stage may read: as a sector number it is a state record of its own slots,
as a byte address it is misaligned.

**`drivers/mmc/mmc_core.c`** (both; BL1 shown). `give_up()` gets one line, the helper `block()` is new, and
`kw_mmc_init()` moves below `select_area()`:

```c
static int give_up(const struct kw_device *dev)
{
    mmc_state[1] = mmc_state[0];        /* what identify() noted is believed no longer: damaged() is true from here */
    kw_mmc_done(dev);
    return -1;
}

/* One block: 0 when the device answered without an address error and the data came. */
static int block(const struct kw_device *dev, uint32_t arg, uint8_t *dst)
{
    uint32_t r;

    return kw_mmc_host_cmd(dev, KW_MMC_CMD17, arg, &r) || (r & 0xC0000000u) || kw_mmc_host_read512(dev, dst);
}

int kw_mmc_init(const struct kw_device *dev)
{
    if (identify(dev))
        return -1;
    if (mmc_state[0] & BY_SECTOR)
        return 0;
    /* "Byte" has no CRC (bit 30 of CMD1). A device that counts sectors delivers the block at an odd address. */
    if ((KW_DT_BOOT_EMMC == KW_MEDIUM_EMMC_BOOT && select_area(dev, 1)) || !block(dev, KW_BL1_LBA_ODD, bl1_blk))
        return give_up(dev);
    return identify(dev);               /* the refused block may have left the device in an error state; and "byte" twice */
}
```

- The second `identify()` stays: it is the recovery from the refused command and still the second statement.
- `r & 0xC0000000u` (ADDRESS_OUT_OF_RANGE, ADDRESS_MISALIGN) ends the test at once on a device that reports the error in
  the answer. A device that reports it later sends no data, and `kw_mmc_host_read512()` gives up after its 1 s: the result
  is the same, a start from a byte device is then 1 s longer per identification.
- The buffer is the one block buffer of the image layer (`rom_blk` / `bl1_blk`, already visible through the header the
  driver includes [V]). Its content is void at every place `kw_mmc_init()` can run: before a header read, inside a failed
  read, or in `kw_mmc_write()` behind the point where the word was saved.
- The line in `give_up()` matters for a caller that goes on after a refused open: without it `kw_mmc_read()` would find a
  valid state that says "byte" and send 512 times the block number.

### 5.2 "Sector" is tested where it could be wrong without being noticed

A byte device that is addressed in sectors refuses every block whose number is no multiple of 512 [A1]. The blocks whose
number *is* a multiple of 512 are the hole (F2). For those, and only those, the block behind it is read first: its number
is no multiple of 512, so a byte device refuses, and a sector device delivers a block of the same slot that is thrown away.

Since 2026-12-27 the ROM reads `lba + 2` instead of `lba + 1`: behind the header of slot 1 or 2 the next block is the state block, and
a slot whose state block a power cut has left unreadable has to start. BL1 reads no header at such a number and keeps `lba + 1`.

**`kw_mmc_read()`**, the loop (both):

```c
    for (t = 0; t < 2; t++) {
        if (!damaged() && !(KW_DT_BOOT_EMMC == KW_MEDIUM_EMMC_BOOT && select_area(dev, area)) &&
            !((mmc_state[0] & BY_SECTOR) && !(lba & 511u) && block(dev, lba + 1u, dst)) &&
            !block(dev, mmc_state[0] & BY_SECTOR ? lba : lba << 9, dst))
            return 0;
        if (kw_mmc_init(dev))           /* the one recovery, for every error: again from the controller reset */
            break;
    }
```

```c
_Static_assert(!(KW_BL1_LBA_CEIL & 511u) && (KW_BL1_LBA_ODD & 511u) && KW_BL1_LBA_ODD == KW_BL1_LBA_FLOOR + 1u,
               "the block behind a multiple of 512 lies below the ceiling; the odd address is misaligned in bytes");
```

The blocks concerned: boot layout, block 0 of an area (header of slot 1 and 2) and block 512 (payload of slot 3 and 4);
user layout, 2048 (header of slot 1), 2560, 3072, 3584. None is the last block of a slot [V], so `lba + 1` is in the same
slot. Price at run time: one more CMD17 each time one of these blocks is read.

In BL1 the first reads of a start (blocks 128, 2304, 3200) are no multiples of 512, so F2 needs a re-identification with
another answer in the middle of a load there. The rule is built in all the same: it costs 38 to 44 bytes [M], and "the
order of the reads protects" is not a layer.

The write of BL1 goes to block 129, 2305 or 3201: never a multiple of 512, and since section 4 the same block has just
been read with the same state.

### 5.3 What [A1] decides

[A1]: a device with byte addressing has READ_BLK_MISALIGN = 0 (CSD bit 77) and refuses a 512-byte read that crosses a
block boundary. The code relies on it today already [V] (comment above `kw_mmc_init()`: "byte shows itself at the first
block whose address is no multiple of 512: the device refuses it"), and both models behave so. New is the consequence when
it is false: a byte device that delivers misaligned blocks would be **refused as a boot medium** by 5.1. That fails to the
safe side, but it is a mask ROM. Before the freeze: confirm against JESD84 and on one device of at most 2 GB, and write the
requirement into the list of contract 3.1 (O2).

---

## 6. (d) A NOR smaller than 1 MiB

### 6.1 Decision

A serial NOR ignores the address bits above its size [A2]. The slots fill exactly 1 MiB, so every chip of 512 KiB or less
ignores bit 19, and the block 0x80000 away from any block is the same cells. After a header passed `hdr_check()`, the block
0x80000 away from it is read. The same magic and the same header CRC there mean: this chip repeats, nothing of this slot is
believed.

| Slot | Header at | Partner | What lies there on 1 MiB |
|---|---|---|---|
| 1 | 0x00000 | 0x80000 | payload of slot 3 (block 768) |
| 2 | 0x10000 | 0x90000 | header of slot 4 |
| 3 | 0x20000 | 0xA0000 | payload of slot 4 (block 128) |
| 4 | 0x90000 | 0x10000 | header of slot 2 |

On a good chip the partner holds other data: a header of slot 4 never has the header CRC of slot 2 unless the two headers
are the same bytes, and they differ at least in the type (BL1 / firmware). A false refusal needs an image that carries a
copy of the other header block at exactly that place; then that slot is not used and the other one is.

The check is done for every slot with a valid header, so on a small chip no image starts, no state record is read and BL1
marks nothing: `rank` stays 0.

Reject code: `KW_RJ_READ_HDR` (0x10). No new code; contract 2.3 gets half a sentence (section 9).

### 6.2 Instructions (both projects; BL1 shown)

**`include/kw/bl1.h` / `rom.h`**: the declaration of the block buffer gets the alignment its definition already has [V]
(without it the M0 loads the two words byte by byte, about 50 bytes more [M]), and the new function:

```c
extern uint8_t bl1_blk[512] __attribute__((aligned(4)));
/* 1 when the medium shows the header of this slot a second time, half the slots further on (a NOR smaller than the slots),
 * or cannot be asked; 0 when not, and on every medium that is not a NOR. Overwrites bl1_blk. */
int  medium_repeats(uint32_t slot, const struct kw_img_hdr *h);
```

**`subsys/boot/*_medium.c`**:

```c
_Static_assert(KW_BL1_NOR_CEIL == 0x100000u, "medium_repeats(): the partner of a block is half the slots away, 1024 blocks");

int medium_repeats(uint32_t slot, const struct kw_img_hdr *h)
{
    const uint32_t *w = (const void *)bl1_blk;

    if (!(KW_DT_BOOT_NOR && medium_cur() == KW_MEDIUM_NOR))
        return 0;
    return slot - 1u > 3u || kw_flash_read(KW_DEV_BOOT_FLASH, slot_blk[slot] ^ 1024u, 0, bl1_blk) ||
           (w[0] == h->magic && w[31] == h->hdr_crc);
}
```

`slot_blk[slot] ^ 1024u` is below 2048 for every slot, so R3 of the NOR passes it. `medium_cur()` is section 7.

**`subsys/boot/*_image.c`, `examine()`** - behind `hdr_check()`, where the state record is read:

```c
    if (medium_repeats(slot, &c->h) || medium_read(slot, 1, 1, bl1_blk))
        return KW_RJ_READ_HDR;
```

Price at run time: one block of 512 bytes per valid header, at most four per start of the ROM, two of BL1.

---

## 7. (e) The medium in RAM

### 7.1 Decision

`medium_now` becomes two words, the second inverted, like `mmc_state[]`. One function reads them and returns 0 when they
differ; 0 is no medium, so every function of the layer refuses. Each function of the layer asks once, at its top, and uses
that value to its end (a register, not RAM).

The case of the task: BL1 reads a record from the NOR, a stray write changes the medium, `medium_mark()` writes the same
slot on the eMMC. After the change one stray write makes the copies differ: `medium_mark()` returns -1 without an access.

The ROM gets the same, although the item names BL1: its `medium_now` steers which device a read goes to, and a mask cannot
get it later. It costs 32 to 36 bytes there [M]. If the owner wants the ROM left as it is: leave out 7.2 for kw-rom, and
`medium_repeats()` asks `medium_now` instead.

### 7.2 Instructions

**`subsys/boot/*_medium.c`** (BL1 shown; in the ROM `medium_cur()` is `static`):

```c
KW_HOST_STATIC uint32_t medium_is[2];   /* the medium opened last (KW_MEDIUM_*), and the same inverted */

uint32_t medium_cur(void)
{
    return medium_is[0] != ~medium_is[1] ? 0u : medium_is[0];
}

int medium_open(uint32_t m)
{
    medium_is[0] = m;
    medium_is[1] = ~m;
    ...
```

- `medium_read()`, `medium_mark()`, `medium_close()`: first line `uint32_t medium_now = medium_cur();`; the bodies keep the
  name and so stay as they are, with two exceptions.
- `medium_read()`, last branch: `} else if (!(KW_DT_BOOT_STREAM && medium_now == KW_MEDIUM_STREAM) || stream_read(blk, dst)) {`.
  Today everything that is not eMMC or NOR falls to the stream; a medium of 0 must not.
- `medium_close()`: `if (KW_DT_BOOT_EMMC && (medium_now == KW_DT_BOOT_EMMC || !medium_now))`: when the medium is not known
  the device still has to be idle at the jump (contract 7); a CMD0 too many harms nothing.

**kw-bl1 only**: `extern uint8_t medium_now;` leaves `include/kw/bl1.h`, `uint32_t medium_cur(void);` comes ("the medium
opened last, 0 when the two copies of it differ"). `bl1_image.c`, `start()`: `s->medium = (uint8_t)medium_cur();`. A 0
there is what the field holds when no storage medium is known [V] (`if (slot || !s->medium)`); `start()` runs behind
`medium_close()`, so nothing is accessed with it.

`.bss` grows by 4 bytes [M].

---

## 8. Tests

Rule as in `storage-guards.md` 8: each new guard is shown alone by a direct test, the judge of the harness sees every
access, and the mutation test proves that each guard is what holds.

### 8.1 What the trial already showed [T]

Host tests of the trial copy, DesignWare host, all guards in, the tests adapted as far as 8.5 says:

- kw-rom, boot layout and user layout, T1 to T10, T12, T13: all cases pass but two, both expected. T12 "R3, the end of the
  slots, medium 3" still sweeps `(off, len)` and has to be rewritten (8.3). T13 "a NOR of 256 KiB repeats its contents"
  expects 0x21 for slot 2 and 3 and now gets 0x10: the chip is found before the payload is read (8.4).
- kw-rom with the skip for lying devices removed from the model (F2): no forbidden access in either layout. The same test
  with the rule of 5.2 taken out again finds the read of block 4.
- kw-bl1, T1 to T16: all pass but T9 (the count of CMD0 in `damaged_answers()` assumes five commands per identification,
  twice; 119 failures, every printed one is that count) and T15 "R3, the end of the slots, medium 3" (as above). The
  lying-device cases of T16 were run with a device of full size instead of one that ends behind the slots: nothing
  forbidden.

Not run: the mutation tests, the emulator tests (`tests/emu`), the DWC host, RISC-V builds. The golden bus traces and the
stack numbers will change (8.6).

### 8.2 Mutation tests (`tests/tools/test_guard_mutants.py`)

The condition text is replaced by `0`; each text has to occur once in its file, so write the conditions exactly as in
sections 3 to 7. `STREAM` is `subsys/stream/stream.c`.

Entries of `GUARDS` that change or are new (kw-bl1; kw-rom the same with `KW_ROM_*`, `rom_blk`, and without the W lines):

```python
    'I slot number': [(IMAGE, 'slot && slot - 3u > 1u')],            # kw-rom: 'slot > 4u'
    'I pair': [(IMAGE, 'i > 1u')],
    'R3 eMMC first': [(MMC, 'first - KW_BL1_LBA_FLOOR > KW_BL1_LBA_CEIL - KW_BL1_LBA_FLOOR')],
    'R3 eMMC block': [(MMC, 'blk >= KW_BL1_LBA_CEIL - first')],
    'R3 NOR first': [(NOR, 'first > KW_BL1_NOR_CEIL >> 9')],
    'R3 NOR block': [(NOR, 'blk >= (KW_BL1_NOR_CEIL >> 9) - first')],
    'W2 eMMC word': [(MMC, '(off & 15u) || off - 32u > 48u')],
    'W2 eMMC fresh': [(MMC, 'kw_mmc_read(dev, area, lba - 1u, 1u, rec)')],
    'NOR repeat': [(MEDIUM, 'w[0] == h->magic && w[31] == h->hdr_crc')],
    'medium copy': [(MEDIUM, 'medium_is[0] != ~medium_is[1]')],
    'stream end': [(STREAM, 'blk >= KW_SLOT_FW >> 9')],              # only where the host program has the stream
```

`'R3 NOR'` goes. `PAIRS` (both out: the judge or the sanitizer must see it):

```python
    ('R2 slot number', 'I slot number'),
    ('R2 blocks', 'R3 eMMC block'), ('R2 blocks', 'R3 NOR block'),   # as today, now with the wrapping requests of 8.4
    ('W1', 'W2 eMMC word'),                                          # kw-bl1; joins ('W1', 'W2 eMMC') and ('W1', 'W2 NOR place')
```

A third list is new, for the two guards of section 5 that have no partner which prevents the access (1.2):

```python
ALONE = {
    'eMMC byte test': [(MMC, '!block(dev, KW_BL1_LBA_ODD, bl1_blk)')],
    'eMMC sector test': [(MMC, '(mmc_state[0] & BY_SECTOR) && !(lba & 511u) && block(dev, lba + 1u, dst)')],
}
```

`test_alone`: with one of them out, T12 / T15 fails (the direct test of 8.3 notices), T13 / T16 reports forbidden accesses,
and no line of it says `outcome`: the foreign block was read and nothing started. For `'eMMC sector test'` in the boot
layout T13 / T16 has no such start; there only the direct test is asked for.

`'R3 eMMC first'` and `'R3 NOR first'` have no pair: no single missing guard above them produces a wrong first block
without the sanitizer stopping the table access before. They are shown by the direct sweeps.

The line of `give_up()` is no condition. Show once by hand that its direct test (8.3) fails without it, and say so in the
commit message.

### 8.3 Direct tests (kw-rom T12, kw-bl1 T15, `tests/subsys/test_guard.c`)

Every refused call: return -1 (or the code named) and `device_accesses()` unchanged.

1. **Slot number.** Inside `boot_part()`: `rom_boot_pair(KW_IMG_TYPE_FW, s, 1, 0, 1)` for s = 5, 6, 255, 0x80000003,
   0xFFFFFFFF returns `KW_RJ_NONE`, no access, the shared block unchanged. BL1: `bl1_boot_pair(s, 1)` for s = 1, 2, 5, 255,
   0xFFFFFFFF.
2. **Pair.** `rom_boot_pair(KW_IMG_TYPE_FW, 3, 3, 0, 1)` and `bl1_boot_pair(3, 3)`, and the same with 0xFFFFFFFF: come
   back; the sanitizer is the judge for `c[2]`.
3. **R3 eMMC**, replaces the sweep of `lba`. `kw_mmc_read(dev, area, first, blk, buf)` for area in {0, 1, 2, 3,
   0xFFFFFFFF}, `first` in {0, 1, floor - 1, floor, floor + 1, the first block of every slot, ceiling - 1, ceiling,
   ceiling + 1, 0x80000000, 0xFFFFFFFF} and `blk` in {0, 1, 7, 8, ceiling - first - 1, ceiling - first,
   ceiling - first + 1, 0 - first, floor - first, ceiling - 1 - first, 0x80000000, 0xFFFFFFFF} (unsigned, wrapping: the
   three in the middle make sums that wrap to 0, to the floor and to the last block). Allowed exactly when area <= 2 and
   floor <= first <= ceiling and blk < ceiling - first; then the bytes are those of block first + blk of that area and the
   model saw that block and no other. Sector and byte device.
4. **R3 NOR**, replaces the sweep of `(off, len)`. `kw_flash_read(dev, first, blk, buf)` with `first` in {0, 1, 128, 256,
   1152, 2047, 2048, 2049, 0x800000, 0xFFFFFFFF} and `blk` in {0, 1, 2047 - first, 2048 - first, 2049 - first, 0 - first,
   0x800000 - first, 0xFFFFFFFF}. Allowed exactly when first <= 2048 and blk < 2048 - first.
5. **W2 eMMC word** (BL1). `kw_mmc_write(dev, area, lba, buf, off)` at both legal places with `off` in {0, 16, 28, 31, 33,
   36, 44, 96, 112, 508, 512, 0x80000020, 0xFFFFFFF0}: -1, no command at all. `off` in {32, 48, 64, 80}: 0.
6. **W2 eMMC fresh** (BL1). Fill the slots (`fill_slots()`), fill `buf` with another pattern, set one word at a legal
   `off`, write. Afterwards the block on the medium differs from before in exactly those 4 bytes, and `buf` holds the block
   of the medium. Once more with a model that fails the read: -1 and no CMD24 / CMD25.
7. **Damaged state before a write** (BL1): the existing case stays and must still say "nothing was written".
8. **Byte test.** `card.says_other = 1`, a sector device: `kw_mmc_init()` returns -1; the model saw exactly one CMD17, with
   argument `KW_*_LBA_ODD`, in area 1 or the user area; then `kw_mmc_read()` of the first block of every slot returns -1
   and no CMD17 with another argument follows (this is the test of the line in `give_up()`). A true byte device:
   `kw_mmc_init()` returns 0, the odd block was asked and refused, CMD1 was asked in two identifications.
9. **Sector test.** A byte device that says "sector": `kw_mmc_read()` for every block of the window whose number is a
   multiple of 512 (5.2 lists them) returns -1, and the model delivered no data block at all. A true sector device: the same
   reads bring the right bytes, and the model saw `lba + 1` just before `lba`.
10. **NOR repeat.** With `nor.size` in {0x10000, 0x20000, 0x40000, 0x80000} and a valid image in every slot:
    `medium_repeats(s, &h)` is 1 for every slot. With 0x100000 and 0x200000: 0. With 0x100000 and a copy of the header
    block of slot s at its partner: 1 for s, and for the slot whose header that copy replaced (s = 2 or 4); 0 for the rest. On the eMMC and the stream: 0 without an access. With a NOR
    that fails the read: 1.
11. **Medium copy.** `medium_open(m)` for every medium of the build; then each of the 64 bits of `medium_is[]` flipped
    alone, and `medium_is[0]` alone set to each other medium code: `medium_read()` of every slot returns -1 without an
    access; BL1: `medium_mark(3, 32)` and `mark(3, crc, 0)` return -1 and no medium was written (compare the images of
    every medium of the model before and after); `medium_close()` sends at most CMD0. `medium_open(m)` again: everything
    works.
12. **Stream** (where built): `stream_read(KW_SLOT_FW >> 9, buf)`, and with 0xFFFFFFFF: -1, no `?` is sent.

### 8.4 Whole starts (kw-rom T13, kw-bl1 T16)

1. **Wrapping requests.** `requests over the end of the slots` (ROM) and `leave_part` (BL1) additionally ask
   `medium_read(slot, blk, n, buf)` with `blk` in {0xFFFFFFFF, 0 - 2048 - slot_blk[slot], 0 - slot_blk[slot], 0x80000000,
   0x7FFFFF} and n in {1, 2}: -1, no access. With `'R2 blocks'` out these are what makes the pair with R3 visible.
2. **A slot that does not exist.** One start per layout that calls the pair function with the values of 8.3 (1) through
   `boot_part()`: nothing forbidden.
3. **Lying eMMC.** Both directions with a device of full size (kw-bl1 sets `emmc_k.blocks` so that the wrong unit falls
   behind the end today; add the case with `blocks = 0`). Outcome as today (the ROM gives up, BL1 finds no firmware), and
   zero forbidden accesses. In kw-rom this needs the skip removed from the model (8.5).
4. **Small NOR.** kw-rom, the existing case "a NOR of 256 KiB repeats its contents": slot 2 now 0x10, slot 3 0x10 where it
   holds an image (0x11 where it does not), slot 4 stays 0x14. New for both: sizes 64, 128, 256 and 512 KiB with a
   confirmed image written to every slot: nothing starts; no slot is 0x01 or 0x02, each is 0x10 or a code of the header
   checks (a slot that shows the header of the other type through the repeat is 0x14 as today); the model saw no read of a
   payload block (block 8 or higher of a slot) and no write. 1 MiB and 2 MiB: the start as today. kw-bl1 with a trial image in
   slot 3 on 512 KiB: no tried word is programmed.
5. **Mark beside the place** (BL1): `mark_beside_part` skips the eMMC today because the device takes the whole block; it no
   longer has to.

### 8.5 Harness, models and judge

- **Judge, NOR partner.** kw-rom `tests/harness/bus.c` `judge_read()`, kw-bl1 `tests/harness/mkimg.c` `storage_read()`: on
  medium 3 a read of the one block at `(512 * slot_blk[s]) ^ 0x80000` is allowed when the read before it on this medium
  was the header block of slot s. In kw-bl1 it is no event of the start (the order checks of T3 and `check_code_ram()` in
  `tests/harness/bus.c` would take it for a payload block otherwise [T]). Nothing else is opened: for BL1 this is the only
  read outside the firmware slots.
- **Judge, eMMC write** (kw-bl1 `storage_write()`): a block write is forbidden when the block differs from what the medium
  held in any byte outside the four tried words, or in more than one of them.
- **eMMC model, kw-rom** `tests/models/model_emmc.c` `cmd17()`: the condition `card.fault != FAULT_BIT30 &&
  !card.says_other` in front of `judge_read()` goes. The judge is asked for every CMD17 that delivers data; a misaligned
  byte address is refused by the model and is no read: `if (!(card.byte_addressed && arg % 512)) judge_read(...)`.
- **eMMC model, kw-bl1**: the `CHECK` on the argument of CMD17 accepts `KW_BL1_LBA_ODD` (T9 failed with "CMD17: byte
  address 81" without it [T]).
- **Model option for [A1]**: a byte device that delivers misaligned blocks (`card.misalign_ok`). One case per project that
  states what happens: the medium is refused, nothing forbidden. It documents 5.3; it is no requirement on the code.
- **kw-bl1 T9 `damaged_answers()`**: a good start with a byte device is now identification (5 commands), in the boot
  layout CMD6, CMD13, CMD6, CMD13, then CMD17, then identification (5). Derive the expected count of CMD0 from that order
  instead of `5 * ids`.
- **kw-bl1 `tests/tools/test_checks.py`**: five cases use the text `medium_now = (uint8_t)m;` as the place to insert a
  line (lines 170 to 216 [V]); the anchor becomes `medium_is[0] = m;`. `test_budget_of_the_project` passes with the lines
  of 1.1.
- All call sites of `kw_mmc_read()`, `kw_mmc_write()` and `kw_flash_read()` in the tests take the new arguments.

### 8.6 To measure again after the implementation

- Golden bus traces of both emulator suites (`tests/emu/bus_golden.txt`): one more NOR block per valid header; one more
  CMD17 before the blocks of 5.2; in BL1 one more CMD17 per mark.
- Stack. BL1: `kw_mmc_write()` now calls `kw_mmc_read()`, one frame deeper on the deepest path; the limit of
  `tests/emu/test_start.py` is 600 bytes and 528 were seen before. ROM: `medium_repeats()` under `examine()`; limit 1024.
- Sizes on every board of both projects, the RISC-V ones included; the table of 1.1 was measured on the Arm boards.
- Time of a start from a byte device (5.1: up to 1 s more per identification when the device reports the error late).

---

## 9. Documents

- `README.md` of both projects, the part on guards: the sentence "Two places have one guard ..." (kw-rom) and "Three things
  have one guard ..." (kw-bl1) goes. In its place: the table of section 1, and 1.2 in two sentences.
- `doc/drivers.md` of both: the new signatures of the eMMC read, the eMMC write (BL1) and the flash read; "a driver gets
  the first block of the slot and the block inside it, and checks both".
- Contract (`kw-bl1/doc/boot-contract.md`, and what `kw-rom/doc` keeps of it), all O2:
  3.1 - the sequence gets "after an identification that says byte addressing: CMD17 at block 1 of slot 1 (BL1: of slot 3);
  data = the medium is not used; then the identification again" and "before a block whose number is a multiple of 512 the
  block behind it is read"; the list of what the device must keep gets "a device with byte addressing refuses a read that
  crosses a block boundary (READ_BLK_MISALIGN = 0)".
  3.2 - "after a valid header the block 0x80000 further on is read"; "the chip has at least 1 MiB".
  2.3 - code 0x10: "... or the NOR shows this header again 0x80000 further on".
- `storage-guards.md` 4.8: a line that points here.

---

## 10. Order of work

Each step builds and passes its tests alone; one commit per step and project. The numbers are the sections above.

| Step | Content | Tests that come with it |
|---|---|---|
| S1 | the budgets of 1.1; 7: `medium_is[]`, `medium_cur()` | 8.3 (11), mutant `medium copy`, anchors in `test_checks.py` |
| S2 | 3.2: drivers get the parts, floors, stream limit | 8.3 (3, 4, 12), 8.4 (1), the R3 mutants |
| S3 | 3.1: image layer, pair | 8.3 (1, 2), 8.4 (2), mutants `I slot number`, `I pair` and their pair |
| S4 | 5: `block()`, byte test, sector test, `give_up()` | 8.3 (8, 9), 8.4 (3), `ALONE`, the models, T9 |
| S5 | 4: `kw_mmc_write()` (kw-bl1) | 8.3 (5, 6, 7), 8.4 (5), the W2 mutants, the write judge |
| S6 | 6: `medium_repeats()` | 8.3 (10), 8.4 (4), mutant `NOR repeat`, the read judge |
| S7 | 8.6, 9 | golden traces, stack, documents |

S5 needs S2 (it calls the new `kw_mmc_read()`); S6 needs S1 and S2.

---

## 11. Open points

- **O1, owner.** kw-bl1: `hooks` 1536 -> 1280 and `emmc-host` 1024 -> 896 pay for the two lines that grow. Both are
  reserves for hardware that is not known yet.
- **O2, owner.** The texts of contract 3.1, 3.2 and 2.3 change (section 9), and [A1] becomes a requirement on a
  byte-addressed device. No ROM is frozen yet (`kw-rom/doc/FROZEN.md` has no entry [V]), so it is still possible.
- **O3, owner.** Whether the value of the tried word shall be checked by the driver too (4.3): about 24 bytes and one more
  read per mark.
- **O4.** [A1] against JESD84 and a real device of at most 2 GB; [A2] against the data sheets of the NOR parts on the list
  (Winbond, GigaDevice, Macronix, Puya).
- **O5.** The ROM gets (e) although the item named BL1 (7.1), and the sector test is built into the boot layout and into
  BL1 although F2 was shown in the user layout of the ROM only (5.2). Both were chosen because a mask cannot be changed;
  each can be left out without touching the rest.
- **O6.** Not verified by this note: the mutation tests, the emulator suites, RISC-V, the DWC host; the 107 failures of
  kw-bl1 T9 that the test did not print are taken to be the same count as the 12 it printed.
