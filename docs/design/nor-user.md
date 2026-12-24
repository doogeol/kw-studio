# kw-rtos design: the SPI NOR flash for the user (`nor-user.md`)

2026-12-24. Orders: `decisions/shared.md` 21, entry 15:05, points 1-9. Wins over `bus-class.md` 3.7, 3.8, 4.5, 4.6, 6.4, 6.5; what it does not name stays (detection of an absent or busy chip, `nor_wait_ready()`, the busy mark,
`spinor_cb.c`). Chip facts: `research/spi-nor-extended.md` ([V] data sheet, [M] memory). [T] run in `design/tmp-nor/`, [E] estimate, [A] assumption. kw-rtos only: nothing is shared with kw-rom or kw-bl1; 4.5 shows that their frozen
read (contract 3.2) stays true.

## 1. The user's view

```c
#include "kw/drivers/flash.h"
int demo(void) /* built-in code, a driver module or a program: the same source */
{
    const struct kw_device *nor = kw_dev_find("nor0");
    struct kw_flash_info fi;
    struct kw_flash_range r = { 0u, 0x90000u }; /* wanted: the boot slots */
    uint8_t buf[256];
    int e;

    if (nor == NULL || kw_flash_info(nor, &fi) != KW_OK) return KW_ENODEV;
    e = kw_flash_read(nor, 0x3F0000u, buf, sizeof buf); /* physical address; 4 data lines if board, controller and chip can */
    if (e == KW_OK) e = kw_flash_erase(nor, 0x3F0000u, 0x10000u); /* one 64 KiB command */
    if (e == KW_OK) e = kw_flash_write(nor, 0x3F00F0u, buf, sizeof buf); /* two page programs, split at the page end */
    if (e != KW_OK) return e;
    e = kw_flash_protect(nor, &r, KW_FLASH_PROT_VOLATILE); /* KW_ERANGE: r is now { 0, 0x100000 }, nothing changed */
    if (e == KW_ERANGE) e = kw_flash_protect(nor, &r, KW_FLASH_PROT_VOLATILE);
    if (e == KW_OK && kw_flash_write(nor, 0x1000u, buf, 16u) != KW_EPROT) return KW_EIO; /* refused, nothing sent */
    if ((fi.caps & KW_FLASH_CAP_SEC) != 0u) { /* register 1 = bytes sec_size .. 2 * sec_size - 1 */
        if ((fi.caps & KW_FLASH_CAP_SEC_ERASE) != 0u) e = kw_flash_sec_erase(nor, fi.sec_size, fi.sec_size);
        if (e == KW_OK) e = kw_flash_sec_write(nor, fi.sec_size, buf, 32u);
        if (e == KW_OK) e = kw_flash_sec_read(nor, fi.sec_size, buf, 32u);
 /* for ever: kw_flash_seal(nor, KW_FLASH_SEAL_SEC(1), KW_FLASH_SEAL_KEY(KW_FLASH_SEAL_SEC(1))); */
    }
    return e;
}
```

One jump: every `kw_flash_*()` (built in: two loads and `blx` in the caller; a module: the real copy exported by `flash_core.c`, thin-layers 2.2). Function of a class core: `kw_spi_mem()` / `kw_spi_mem_held()` (4.1), once per
chip-select cycle.

## 2. The flash class: `include/kw/drivers/flash.h` (complete; replaces the header of bus-class 3.8)

```c
struct kw_flash_range { uint32_t off, len; }; /* bytes; len 0 = nothing */

struct kw_flash_info { /* 24 bytes; from the chip entry and the probe, no bus traffic */
    uint32_t size; /* bytes */
    uint32_t caps; /* KW_FLASH_CAP_* */
    uint8_t  id[3]; /* JEDEC id: maker, type, capacity */
    uint8_t  part; /* KW_NOR_* number of the entry in use; 0 = none (unknown chip) */
    uint8_t  lines_rd, lines_wr; /* data lines in use for read / program: 1, 2 or 4 */
    uint8_t  sec_count; /* security registers (OTP areas); 0 = none */
    uint8_t  uid_len; /* bytes of the unique id: 0, 8 or 16 */
    uint16_t sec_size; /* bytes of one security register: 64 .. 1024 */
    uint16_t erase_min; /* smallest erase and the alignment of kw_flash_erase(): 4096, or 256 with CAP_ERASE_PAGE */
    uint16_t ms_erase_4k, ms_erase_64k; /* longest time of one such erase command (limit of the wait, and of another thread's wait) */
};
#define KW_FLASH_CAP_ERASE_32K     0x0001u /* 52h */
#define KW_FLASH_CAP_ERASE_64K     0x0002u /* D8h */
#define KW_FLASH_CAP_ERASE_PAGE    0x0004u /* 256-byte erase 81h (Puya P25Q) */
#define KW_FLASH_CAP_QUAD          0x0008u /* the chip has quad commands; whether they are in use: lines_rd, lines_wr */
#define KW_FLASH_CAP_PROT          0x0010u /* range protection (block protection bits) */
#define KW_FLASH_CAP_PROT_VOLATILE 0x0020u /* ... also until reset or power-off, without wear (50h) */
#define KW_FLASH_CAP_UNITS         0x0040u /* individual locks: 4 KiB units in the first and last 64 KiB, 64 KiB units between */
#define KW_FLASH_CAP_UNITS_ONEWAY  0x0080u /* ... reached only by a one-time switch (Macronix 68h): kw_flash_seal() */
#define KW_FLASH_CAP_BOTTOM_ONEWAY 0x0100u /* a range that starts at 0 needs a one-time bit first (Macronix TB): kw_flash_seal() */
#define KW_FLASH_CAP_FAIL_BITS     0x0200u /* the chip reports a failed program or erase; the driver reads it after each */
#define KW_FLASH_CAP_SEC           0x0400u /* security registers */
#define KW_FLASH_CAP_SEC_ERASE     0x0800u /* ... erasable (not: Macronix OTP area) */
#define KW_FLASH_CAP_SEAL_POWER    0x1000u /* status registers can be locked until power-off */
#define KW_FLASH_CAP_SEAL_PERM     0x2000u /* ... and for ever */
#define KW_FLASH_CAP_AMBIGUOUS     0x4000u /* several parts share this id and the devicetree names none: their common subset is used */
#define KW_FLASH_CAP_UNKNOWN       0x8000u /* no entry: read, program, 4 KiB erase on one line only; all else KW_ENOTSUP */

struct kw_flash_prot { /* 20 bytes */
    struct kw_flash_range ask; /* in: a range to ask about; len 0 = no question */
    struct kw_flash_range range; /* out: range protected by the block protection bits (len 0 = none); 0, 0 in the unit scheme */
    uint8_t scheme; /* KW_FLASH_SCHEME_RANGE 0, KW_FLASH_SCHEME_UNITS 1 */
    uint8_t hit; /* 1: at least one byte of ask is write-protected now (either scheme), else 0 */
    uint8_t sr_lock; /* KW_FLASH_SR_OPEN 0, _PIN 1 (the WP# pin decides; off while quad is enabled), _POWER 2, _PERM 3 */
    uint8_t sec_locked; /* bit n = 1: security register n is read-only for ever */
};
/* how of kw_flash_protect(): exactly one of the first two, plus at most one of the others */
#define KW_FLASH_PROT_VOLATILE     0x01u /* until reset or power-off; the stored setting returns then */
#define KW_FLASH_PROT_STORED       0x02u /* non-volatile: one status write (wear, 12-50 ms), only if the value differs */
#define KW_FLASH_PROT_ADD          0x04u /* unit scheme: protect the units of r in addition */
#define KW_FLASH_PROT_REMOVE       0x08u /* unit scheme: open the units of r, leave the others */
#define KW_FLASH_PROT_SCHEME_UNITS 0x10u /* switch to individual locks (r = NULL). After power-up all units are locked [V] */
#define KW_FLASH_PROT_SCHEME_RANGE 0x20u /* switch back to the block protection bits (r = NULL) */

#define KW_FLASH_SEAL_SR_POWER     1u /* status registers read-only until power-off: protected range and quad enable freeze */
#define KW_FLASH_SEAL_SR_PERM      2u /* the same for ever */
#define KW_FLASH_SEAL_UNITS        3u /* CAP_UNITS_ONEWAY: individual locks for ever */
#define KW_FLASH_SEAL_BOTTOM       4u /* CAP_BOTTOM_ONEWAY: ranges count from address 0 for ever */
#define KW_FLASH_SEAL_SEC(n)       (0x10u + (n)) /* security register n read-only for ever (one OTP area: n = 0) */
#define KW_FLASH_SEAL_KEY(what)    (0x5EA1C0DEu ^ ((what) * 0x01010101u))

struct kw_flash_cmd { /* 16 bytes: the layout of struct kw_spi_mem_op (4.1), passed through without a copy */
    uint8_t  opcode, addr_len, dummy, flags; /* flags: KW_SPI_MEM_* | KW_FLASH_CMD_WREN */
    uint32_t addr;
    void    *data; /* read into, or (KW_SPI_MEM_OUT) sent from */
    uint32_t len;
};
#define KW_FLASH_CMD_WREN 0x80u /* send 06h first and wait until the chip is ready afterwards (limit: ms_erase_64k) */
#define KW_FLASH_SREG_VOLATILE 0x100u /* in reg of kw_flash_sreg(): 50h form */

/* All calls: thread context (boot: before the scheduler, polling). KW_ENODEV: device not ready. A bus error of the controller is
 * returned unchanged. KW_ETIMEOUT: the chip stayed busy longer than its entry allows; the next call tests the status first.
 * Mandatory operations of a driver: read, geometry, info (the first three slots). An absent optional one: KW_ENOTSUP. */

/* Read len bytes at physical address off. KW_OK; KW_EINVAL beyond the chip. One chip-select cycle. */
KW_THIN int kw_flash_read(const struct kw_device *dev, uint32_t off, void *buf, uint32_t len);
/* unit 1, count = size, erase_units = 4096, flags KW_STORAGE_F_AND_WRITE (| _READ_ONLY). For the partition layer. */
KW_THIN int kw_flash_geometry(const struct kw_device *dev, struct kw_storage_geometry *g);
/* What this chip is and can do. KW_OK. */
KW_THIN int kw_flash_info(const struct kw_device *dev, struct kw_flash_info *fi);
/* Program len bytes at off, any off and len; no erase: each bit ends as old AND new. KW_OK; KW_EINVAL; KW_EPROT a byte of the
 * span is protected (nothing sent for that piece; earlier pieces stay written); KW_EIO write enable refused or the chip
 * reported a failure; KW_EPERM read-only node. */
KW_THIN int kw_flash_write(const struct kw_device *dev, uint32_t off, const void *buf, uint32_t len);
/* Erase [off, off + len): both multiples of erase_min. The driver takes the largest command that fits at each address
 * (64 KiB, 32 KiB, 4 KiB, 256 B). Results as write. */
KW_THIN int kw_flash_erase(const struct kw_device *dev, uint32_t off, uint32_t len);
/* Make *r the protected range (len 0: open everything). KW_OK: exactly *r is protected, read back from the chip.
 * KW_ERANGE: the chip cannot protect exactly *r; *r now holds the smallest range it can protect that contains the wanted one;
 * nothing was written. KW_EINVAL: beyond the chip, how malformed, or r NULL without a scheme switch. KW_ENOTSUP: no
 * protection, no volatile form, STORED for unit locks, no such scheme. KW_EPROT: the status registers are locked.
 * KW_EPERM: the change needs kw_flash_seal(). In the unit scheme every range on the unit grid is exact. */
KW_THIN int kw_flash_protect(const struct kw_device *dev, struct kw_flash_range *r, uint32_t how);
/* Read the protection back from the chip (never from memory) and answer the question in p->ask. KW_OK; KW_ENOTSUP. */
KW_THIN int kw_flash_protection(const struct kw_device *dev, struct kw_flash_prot *p);
/* Status register reg (1, 2, 3 = third register of the maker), for what the model does not cover (drive strength, dummy
 * clocks, pin function). mask_val = (mask << 8) | value: mask 0 reads; else read, change the masked bits, write (two bytes
 * where one would clear the second register), read back. *now = the value at the end. KW_OK; KW_EPERM the mask holds a bit
 * the entry guards (one-time bits, lock bits, quad enable, busy and write-enable flags); KW_ENOTSUP no such register or no
 * volatile form; KW_EPROT locked; KW_EIO the read-back differs. */
KW_THIN int kw_flash_sreg(const struct kw_device *dev, uint32_t reg, uint32_t mask_val, uint8_t *now);
/* The only way to a lock that a program cannot take back. what: KW_FLASH_SEAL_*; key must be KW_FLASH_SEAL_KEY(what).
 * KW_OK: done and read back, or it was so already (nothing written). KW_EINVAL wrong key or what (nothing sent). KW_EPERM a
 * permanent kind on a board without kw,permanent-locks. KW_ENOTSUP the chip has no such lock. KW_EIO the bit did not set. */
KW_THIN int kw_flash_seal(const struct kw_device *dev, uint32_t what, uint32_t key);
/* Security registers as one area of sec_count * sec_size bytes: register n is [n * sec_size, (n + 1) * sec_size).
 * read: any span. write: any span, AND as the array; KW_EPROT a register of the span is locked. erase: off and len
 * multiples of sec_size, whole registers. KW_EINVAL beyond the area or misaligned. KW_ENOTSUP no area, or no erase. */
KW_THIN int kw_flash_sec_read(const struct kw_device *dev, uint32_t off, void *buf, uint32_t len);
KW_THIN int kw_flash_sec_write(const struct kw_device *dev, uint32_t off, const void *buf, uint32_t len);
KW_THIN int kw_flash_sec_erase(const struct kw_device *dev, uint32_t off, uint32_t len);
/* Unique id of the chip: uid_len bytes into buf. KW_OK; KW_EINVAL len < uid_len; KW_ENOTSUP none (Macronix). */
KW_THIN int kw_flash_uid(const struct kw_device *dev, uint8_t *buf, uint32_t len);
/* One command of this chip that the class does not know (5a), under the bus lock. KW_OK; KW_EPERM the opcode is not in
 * kw,user-opcodes of the node, or is one the driver never passes (5a); KW_ENOTSUP lines or dummy clocks the controller
 * cannot make; KW_ETIMEOUT. */
KW_THIN int kw_flash_cmd(const struct kw_device *dev, const struct kw_flash_cmd *c);
```

`struct kw_flash_ops` has these fourteen members in this order with the signatures of the calls; inline bodies as thin-layers 2.2 (mandatory: the jump; optional: NULL test, `KW_ENOTSUP`); with `KW_CFG_SPI_NOR_READ_ONLY` the writing
slots are NULL. New codes, asked from the owner of `kw_err.h`: `KW_EPROT` -17 (write-protected in the device), `KW_ERANGE` -18 (not exactly possible; the nearest is handed back). Chip erase C7h is sent only for `[0, size)` on a family
marked fast (P25Q: 20 ms [V]); elsewhere it gains nothing and would hold the bus up to 200 s. Capacity: `info.size` = `1 << id[2]` (14h..18h), checked against `size` of the node. A chip above 16 MiB is refused at probe (`KW_ENOTSUP`,
log line; order point 7).

## 3. Protection

**3.1 Range to bits.** All block protection of the makers read is one range that touches an end of the chip, by two rules (research 3.2): A (Winbond, GigaDevice, Puya: 3 bits, top or bottom, 4 KiB steps, complement) and B (Macronix:
4 bits, 64 KiB steps). `nor_bp_range(size, rule, code)` gives the range of a code; `nor_bp_find()` walks the at most 128 codes and returns the code of the wanted range or the smallest range that contains it; it skips codes the maker
does not list and codes that would change a one-time bit. [T `bp.c`: 292 B on M0, 288 on M3; all 384 codes of 2 to 16 MiB found again, 8,169 other ranges answered with a containing range, 0 errors; rule A has 40 ranges per size, rule B 14 to 18.] The containing range is handed back because who protects wants no byte left open. Example [T]: `[0, 0x90000)` (the slots the ROM reads) is exact on no size; `[0, 0x100000)` is
exact on 4, 8 and 16 MiB under both rules.

**3.2 Write.** Read the registers, change only the range bits, write (two bytes with 01h where one byte clears the second register), read back, compare; lock bits and quad enable are copied as read. An equal value is not written
(wear; a power cut in a status write can leave wrong bits). `VOLATILE` = 50h + write: no wear, no busy time, gone at reset; `KW_ENOTSUP` on Macronix [V].

**3.3 Individual locks** (`CAP_UNITS`: Winbond, P25Q32H/32SH/128H, PY25Q by the WPS bit; Macronix after its one-time switch). `SCHEME_UNITS` switches. Then `kw_flash_protect(r)` makes exactly `r` protected (7Eh or 98h, then 36h / 39h,
Macronix E1h, for the smaller side); `ADD` and `REMOVE` change only the units of `r`; all volatile by nature. `kw,protect-at-start` (4.2) is how a board lives with "all locked after reset".

**3.4 Seals.** `SR_POWER`: SRL, or SRP1,SRP0 = 1,0. `SR_PERM`: 1,1 on GigaDevice E and Puya [V "special order"]; `KW_ENOTSUP` on Winbond JV and GD25Q64H, which need a sequence given on request. `SEC(n)`: the LB bit; Macronix 2Fh.
`UNITS`: 68h. `BOTTOM`: the one-time TB bit. The bit is read first and nothing is written if it is set. No other path writes a guarded bit: `kw_flash_sreg()` masks them, `kw_flash_cmd()` refuses the opcodes, and the model counts every
one-time bit that goes to 1 (section 10).

**3.5 A protected address.** Before each piece of a program or erase the driver reads the status (the read that also tests "busy"), computes the range (or reads the unit lock, 3Dh / E0h) and returns `KW_EPROT` without write enable:
one or two 2-byte transfers beside a wait of 0.4 ms or more. With `CAP_FAIL_BITS` (P25Q32SH, PY25Q: SR2 bit 2; Macronix: 2Bh bits 5, 6) it reads the failure bit after the wait: `KW_EIO`.

**3.6 Partitions, file system, update.** They know nothing of protection: `kw_part_write()` and `_erase()` hand `KW_EPROT` through, the file system reports an I/O error, `kw_update_begin()` fails at its first write with the slot
unchanged. The board states the range in `kw,protect-at-start`; an updater opens it with `VOLATILE` (a power cut or reset returns the stored setting), writes, closes.

## 4. Quad

**4.1 SPI class: one memory command** (added to `include/kw/drivers/spi.h`; nothing else of bus-class 3.7 changes).

```c
struct kw_spi_mem_op { /* 16 bytes, on the caller's stack */
    uint8_t  opcode; /* always on one line (no QPI) */
    uint8_t  addr_len; /* address bytes: 0 or 3 */
    uint8_t  dummy; /* clocks between address and data, mode clocks included. The lines of the address phase
        * are driven HIGH for at least the first two (a mode byte reads FFh), then high or released */
    uint8_t  flags; /* KW_SPI_MEM_*; bits 6, 7 belong to the caller, a controller ignores them */
    uint32_t addr;
    union { const void *out; void *in; } data;
    uint32_t len; /* data bytes; 0 = no data phase */
};
#define KW_SPI_MEM_ADDR_2 0x01u /* address and dummy phase on 2 lines; */
#define KW_SPI_MEM_ADDR_4 0x02u /* ... on 4; neither: 1 */
#define KW_SPI_MEM_DATA_2 0x04u /* data phase on 2 lines; */
#define KW_SPI_MEM_DATA_4 0x08u /* ... on 4; neither: 1 */
#define KW_SPI_MEM_OUT    0x10u /* data go to the device; else they are read */
#define KW_SPI_MEM_CHECK  0x20u /* touch nothing: KW_OK if this controller can run exactly this command with cfg, else KW_ENOTSUP */

/* New LAST member of struct kw_spi_ops, optional (NULL): one chip-select cycle for op; configuration handling, time-outs and
 * results as transfer. Bus lock held. A controller that runs only memory commands answers KW_ENOTSUP in transfer. */
int (*mem)(const struct kw_device *dev, const struct kw_spi_config *cfg, const struct kw_spi_mem_op *op);

/* Consumers: one memory command. kw_spi_mem() takes the bus lock; _held() is for the holder of kw_spi_lock() (KW_EPERM
 * otherwise). KW_OK; KW_ENOTSUP lines, dummy clocks or address length the controller cannot make; KW_EINVAL (op or cfg NULL,
 * hz 0, data NULL with len != 0); KW_ENODEV; KW_EISR; results of the controller. Thread or boot. */
int kw_spi_mem(const struct kw_device *bus, const struct kw_spi_config *cfg, const struct kw_spi_mem_op *op);
int kw_spi_mem_held(const struct kw_device *bus, const struct kw_spi_config *cfg, const struct kw_spi_mem_op *op);
```

The core (one body, two entries): `ops->mem != NULL` → the jump. Else, if every phase has one line and `dummy` is a multiple of 8 up to 32: a header of at most 8 bytes on the stack (opcode, address, FFh per dummy byte) and
`ops->transfer`; with `CHECK` just `KW_OK`. Else `KW_ENOTSUP`. `xspi` walks the phases, `xqspi` writes the command into its registers (order point 9); either may use DMA for the data phase (point 8). Cost for everybody else: 4 B per controller table and about 110 B in the SPI core [E], dropped from an image without a memory consumer; `kw_spi_transfer()` keeps its path.

**4.2 Devicetree** (`dts/bindings/flash/spi_nor.json`; chip facts are NOT here, they are in the entry):

| Property | Meaning |
|---|---|
| `spi-max-frequency` | what board and wiring allow; the driver uses min(this, entry) for every command (one configuration) |
| `spi-rx-bus-width`, `spi-tx-bus-width` | data lines wired between chip and controller: 1 (default), 2, 4. Width 4 says that IO2 and IO3 go only to the controller, so quad enable may be set |
| `kw,part = <KW_NOR_...>` | the exact part (`include/kw/dt-bindings/spi_nor.h`), for shared ids and invisible ordering options. Another id is read: probe `KW_ENODEV`, log line |
| `kw,protect-at-start = <off len>` | after probe exactly this range is protected: volatile where the chip can, else stored and written only if different. Not exact: probe `KW_ERANGE` |
| `kw,permanent-locks` | the board allows the permanent kinds of `kw_flash_seal()` |
| `kw,user-opcodes = <0xAABBCCDD>` | up to four opcodes (00 = unused) that `kw_flash_cmd()` passes |
| `kw,user-access`, `kw,user-range` | isolation (section 8) |
| `size`, `kw,program-timeout-ms`, `kw,erase-timeout-ms`, `m25p,fast-read`, `read-only` | as before; size and times count only without an entry |

**4.3 Probe** (`spi_nor_hw_init()`, bus lock held, the frame of bus-class 4.6):

1. One cycle FFh FFh on one line: ends a continuous read that other software left (research 2.2); a no-op otherwise [V for the parts read].
2. `nor_detect()` as before (9Fh, 05h; absent, busy, stuck).
3. Entry: `kw,part` → that entry, id compared. Else the first part with this id (shared id: the subset entry, `CAP_AMBIGUOUS`). Else none: `CAP_UNKNOWN`; with `KW_CFG_SPI_NOR_SFDP` (default 1) 5Ah gives size and the 4 KiB erase
   opcode, nothing else (Puya's tables lack quad enable, times and page size; none speaks of protection or security registers [V]).
4. Macronix family: C1h once (leaves an OTP mode that a reset interrupted) [A: a no-op outside the mode].
5. Lines: for read the candidates EBh (1-4-4, 6 dummy clocks), 6Bh (1-1-4, 8), 3Bh (1-1-2, 8), 0Bh (8); the first one that the widths of the node allow, the entry has and `kw_spi_mem_held(CHECK)` accepts. Program: 32h, or 38h
   (1-4-4) on Macronix; else 02h. Unknown chip: 03h, or 0Bh with `m25p,fast-read`.
6. Quad enable (4.4) if step 5 chose four lines; if it cannot be set, step 5 again without four lines.
7. `kw,protect-at-start`.

**4.4 Quad enable, once.** Kind from the entry: none; SR1 bit 6 by 01h (Macronix); SR2 bit 1 by 31h (Winbond, GD25Q64E/128E/64H, P25Q32H/32SH/128H, PY25Q); SR2 bit 1 by 01h with two bytes (GD25Q16E, GD25LQ128E, small P25Q, where 31h is
another register). Bit set (delivered so, or set at the first start): nothing is written, now and at every later start. Clear: write enable, the write with all other bits as read, wait, read back; still clear (locked, refused): one
line, a log line. So the cost is one status write per chip, in practice at the factory test. The driver never clears the bit and `kw_flash_sreg()` guards it. Quad enable turns off WP#, HOLD# and RESET# of the chip [V]: `sr_lock` never
reports `_PIN` then.

**4.5 After a reset; kw-rom and kw-bl1.** Their read (contract 3.2, frozen): ABh, 1 ms, 66h, 99h, 05h until ready, 03h. What kw-rtos can leave behind at any instant, and why that read still works:

| State left | Why the ROM still reads |
|---|---|
| quad enable = 1 (stored) | it changes pins only; ABh, 66h, 99h, 05h, 03h are one-line commands and work [V] |
| a quad or dual read or program cut in the middle | no mode is entered: the mode byte is always FFh (checked by the model on every EBh) and QPI, 4-byte mode and B7h are never sent. The cycle ends when chip select rises; the ROM's ABh cycle ends it at the latest |
| erase, program or status write running | the reset pair aborts or the status poll waits (up to 500 ms; a status write lasts at most 50 ms). The unit under work is undefined, as after a power cut: boot-firmware's update order covers it |
| volatile protection, unit locks, Macronix OTP mode | cleared by 66h/99h; protection does not hinder reading |
| stored protection, seals | reading is not affected |

So the contract's sentence about 4-byte, continuous-read and QPI mode holds by construction; the test of section 10 cuts the bus at every position of every command and runs the ROM's sequence. kw-rtos itself after a reset: steps 1, 2, 4
of 4.3.

## 5. Security registers

| Form (entry) | Area as data | Commands |
|---|---|---|
| registers: Winbond 3 x 256 B; GigaDevice 3 x 1024 B (GD25Q16E: 2 x 1024 B from chip address 0, lock bits S10, S11); Puya 3 x 512 B (small P25Q) or 3 x 1024 B | kind, count, log2 size, first address >> 12, first lock bit | read 48h + 8 dummy clocks; program 42h, split at 256 B and at the register end (the chip wraps inside a register [V]); erase 44h, wait as a 4 KiB erase; lock: the LB bit by `kw_flash_seal()` |
| OTP mode: Macronix 512 B for the customer; MX25L12833F and the U parts show the factory half as a second, locked register | the same | B1h, the normal read or 02h, C1h under ONE hold of the bus lock, C1h on every path, because the array is unreachable in between [V]. No erase: `CAP_SEC_ERASE` clear, `kw_flash_sec_erase()` `KW_ENOTSUP` (the chip has no such thing). Lock: 2Fh |

Chip address of byte `off`: `((first + off / sec_size) << 12) | (off % sec_size)`. A locked register is known before any write (lock bits are read first): `KW_EPROT`. Unique id: 4Bh + 32 dummy clocks, 8 bytes (Winbond) or 16
(GigaDevice, Puya) [V]; Macronix has none. `kw_flash_info()` gives `sec_count`, `sec_size`, `uid_len`, the two caps; `kw_flash_protection()` gives `sec_locked`.

## 5a. Functions of one maker

| Maker's own | Reached by |
|---|---|
| 256-byte erase and 20 ms chip erase (P25Q); failure bits; 128-bit id; WPS locks; OTP area without erase; 1-4-4 program (Macronix) | the common calls; `kw_flash_info()` says so |
| third-register bits: output strength, HOLD/RESET pin, dummy-clock bit, Puya's configure register (31h on P25Q16H: the entry knows), MX25R high-performance bit | `kw_flash_sreg()` |
| burst wrap 77h, Puya's status output 25h, Macronix non-volatile unit bits E2h-E4h, deep power-down B9h/ABh, suspend 75h/7Ah, anything of a later chip | `kw_flash_cmd()`, opcode listed by the board in `kw,user-opcodes` |

`kw_flash_cmd()` is safe because it runs under the bus lock between two complete operations, waits for the chip with `KW_FLASH_CMD_WREN`, refuses an opcode the board did not list, and never passes ten opcodes, listed or not, that on
some maker change a mode or a one-time bit or bypass the driver's read-modify-write: 01h, 11h, 31h, 35h, 38h, 42h, 2Fh, 68h, B7h, B1h. There is no layer per maker: the differences are fields of the entry. **A chip the table lacks:**
the board's file `boards/<board>/nor_parts.c` defines `kw_board_nor_parts[]` and `kw_board_nor_nparts` (weak and empty in the driver), searched first, numbers C0h..FFh, each pointing to a family of the driver or of the same file. No
shared file changes.

## 6. Chip table (`drivers/flash/spi_nor_parts.c`, private header `spi_nor_parts.h`)

```c
struct spi_nor_family { /* 16 bytes, const */
    uint8_t qe; /* NOR_QE_NONE, _SR1B6, _S9_31 (31h), _S9_01W (01h with two bytes) */
    uint8_t prot; /* rule A or B | complement bit | bottom bit one-time | one-byte 01h clears SR2 |
        * 50h form | failure sign: none, SR2 bit 2, 2Bh */
    uint8_t units; /* individual locks: none; WPS (register, bit); Macronix after 68h */
    uint8_t seal; /* power lock: none, SRL, SRP1; permanent: none, SRP1 + SRP0 */
    uint8_t sec, sec2; /* kind (none, registers, OTP mode), count, log2 size; first address >> 12, first lock bit */
    uint8_t misc; /* id bytes 0/8/16 | quad program 32h or 38h | EBh, 6Bh present | page erase | fast chip erase */
    uint8_t guard[3]; /* per status register: the bits kw_flash_sreg() never writes */
    uint8_t t_w, t_pp; /* longest status write and page program, ms */
    uint8_t t_4k, t_64k; /* longest 4 KiB erase in 10 ms, 64 KiB erase in 100 ms */
    uint8_t mhz, mhz4; /* top clock of the one-line commands; of the quad reads with default dummy clocks */
};
struct spi_nor_part { /* 6 bytes, const */
    uint8_t id[3];
    uint8_t part; /* KW_NOR_*: the number a devicetree names */
    uint8_t family; /* index */
    uint8_t flags; /* NOR_PF_SHARED_ID | NOR_PF_SUBSET (the entry taken for a shared id without kw,part) */
};
```

| Family | Parts (id) |
|---|---|
| Winbond JV/JW: S9 by 31h, rule A + CMP, 50h, WPS, 3 x 256, 8-byte id, power lock only | W25Q128JV EF4018, W25Q64JW EF8017 [V]; W25Q64JV, W25Q32JV [ids M] |
| GigaDevice E: 31h, A + CMP, 3 x 1024, 16-byte id, permanent lock | GD25Q64E C84017, GD25Q128E C84018 [V]; GD25Q32E [not read] |
| GigaDevice H: as E, SR3, power lock by SRL | GD25Q64H C84017 (shared) |
| GigaDevice 01W: QE by 01h with two bytes, one byte clears | GD25LQ128E C86018; own family GD25Q16E C84015 (2 x 1024 at 0, S10/S11) |
| Puya small: 01W, 31h is the configure register, 3 x 512, page erase, fast chip erase | P25Q16H / P25Q16LE 856015 (shared), P25Q80H, P25Q40U |
| Puya 32/128: 31h, WPS, 3 x 1024, page erase | P25Q32H 856016 (shared), P25Q128H 856018 |
| Puya 32S: as 32/128 + failure bit, other times | P25Q32SH 856016 (shared) |
| Puya PY: 31h, WPS, failure bit, no page erase | PY25Q32HB 852016, PY25Q64HA 852017, PY25Q128HA 852018 |
| Macronix F: QE = SR1 bit 6, rule B, bottom one-time, no 50h, units after 68h, OTP mode, 2Bh, 38h | MX25L12833F C22018 (shared), MX25U12832F C22538, MX25U6432F C22537 |
| Macronix B: as F without units | MX25L3233F C22016, MX25R6435F C22817, MX25L12835F C22018 (shared) |

11 families x 16 B + about 24 parts x 6 B = about 320 B. **Id:** candidate parts and size. **Devicetree:** the exact part where the id cannot tell, lines and clock of the board, what the board allows (4.2). **Entry:** everything a maker
does differently. **SFDP:** only size and 4 KiB erase of a chip without entry. **Unknown chip:** one line as in bus-class (03h, 02h, 20h, times of the node), `CAP_UNKNOWN`, all else `KW_ENOTSUP`; nothing maker-specific is sent to it.
An entry is written only from a data sheet that was read (section 12).

## 7. Locks and several users

- Every operation: checks, `kw_spi_lock()`, `kw_dev_is_ready()`, the pieces through `kw_spi_mem_held()`, `kw_spi_unlock()`. No second lock and no copy of the protection in RAM (`struct spi_nor_data`: 16 → 24 B for the entry pointer
  and the read and program command), so nothing goes stale between users.
- Held without a gap: write enable + command + wait; the read-modify-write-verify of a status register; 50h + write; B1h .. C1h.
- Released and taken again between two erase commands and after every 4 KiB programmed: a reader, another program or another device of the bus waits at most `ms_erase_64k` (typically 0.15-0.3 s). The chip cannot read while it
  erases; suspend (75h) is not built. Two writers of one range are ordered per piece, never inside a command; who needs more has a lock of its own (partitions, file system). A read is one cycle of any length.
- Power cut in a status write: never write a value that is there; prefer the volatile form; quad enable once; nothing is remembered across a start (probe and `kw_flash_protection()` read the chip, `kw,protect-at-start` writes what
  differs). A cut that leaves the registers locked or a lock bit set cannot be repaired: section 12.

## 8. Isolation and modules

`KW_CFG_USERSPACE=1`: `drivers/flash/flash.gates` has thirteen gates and `deny kw_flash_seal`. The services (`drivers/flash/flash_gate.c`, built only then) check the device against `kw_devices[]` and its class, buffers by length,
structures (`info`, `prot`, `range`, `cmd` with its inner pointer) by size and alignment, then **the rule of the board**, then jump; every prototype has at most four register arguments. The rule: `kw,user-access` on the node with bits
READ (read, uid), WRITE (write, erase), PROT (protect, sreg), SEC_READ, SEC_WRITE, CMD (default 0; `info`, `geometry`, `protection` always), and `kw,user-range = <off len>`, the window for read, write and erase of programs. Refusal:
`KW_EPERM`. Export groups (a release picks): `flash` (read, geometry, info, write, erase, uid), `flash_prot` (protect, protection, sreg, seal), `flash_sec`, `flash_cmd`; `spi` gains `kw_spi_mem`, `kw_spi_mem_held`.

## 9. Bytes (Cortex-M0; M3 within 5 %; [E] unless marked)

SPI core memory command 110; probe (exit, entry search, lines, quad enable) 330; read, program, erase chooser with release 210; range rules 292 (M3 288) [T]; status register write-verify, protect, protection, at-start 560; check
before write and failure bits 110; unit locks 220; seal 160, sreg 110, cmd 90, info 70; security registers 200, OTP mode 110, id 50; SFDP 200; tables 320, ten more slots 40. **New: about 3.2 KB**, + 8 B of RAM per chip; with the
0.93 KB of bus-class about 4.1 KB, 1.6-3.2 % of the code RAM. Cuts: `KW_CFG_SPI_NOR_MAKERS` (bit per maker, default all four; one maker about -0.5 KB), `KW_CFG_SPI_NOR_SFDP=0` (-0.2), `KW_CFG_SPI_NOR_READ_ONLY` (about -2.3).
**Out:** QPI, 4-byte addresses, DTR, continuous read and execute in place, suspend, dual program, dummy-clock bits for a higher clock, the automatic MX25R power switch, passwords, entries for ISSI, Micron, Zbit, XMC, Boya. `kw_spinor_t` gets nothing of this.

## 10. Model and tests

**Model** (`spi_nor_model`, host; written from the data sheets, not from the driver's table). Personalities: W25Q128JV, W25Q64JW, GD25Q64E, GD25Q64H, GD25Q16E, P25Q16H, P25Q32H, P25Q32SH, PY25Q64HA, MX25L12833F, MX25L3233F, at 4, 8
and 16 MiB where the family has the size. It decodes only the opcodes of its personality (35h on Macronix enters QPI and the one-line side goes dead; 31h on P25Q16H writes the configure register; a one-byte 01h clears SR2 where the
maker says so); applies rule A or B and ignores a program or erase of a protected address in silence, with the failure bit where the part has one; sets all WPS locks at power-up; has 50h, the power lock, the one-time bits with a
counter **`one_time_sets`**, counters `sr_writes` and `violations`; security registers with holes and wrap; the OTP mode as a state; quad phases with lines and dummy clocks checked, ignored without quad enable, the mode byte recorded
(not FFh: a violation; A5h enters continuous read); the times of the part; a cut of power or bus at a chosen position with a torn status write (old, new or garbage).

| Case | Expected |
|---|---|
| 4 makers x 3 sizes: probe, info, read, program, erase at 0, at size - 256, across a 64 KiB border | data right; `info` matches the personality; erase(0, 132 KiB) = 2 x D8h + 1 x 20h; P25Q: erase(256, 256) one 81h, erase(0, size) one C7h |
| board with four lines (`xspi`, `xqspi`); with one; width 2; controller refuses 1-4-4 | EBh + 32h (Macronix 38h); 0Bh + 02h; 3Bh; 6Bh; the same data everywhere; mode byte FFh on every EBh |
| quad enable: first probe; second; delivered as 1; status locked | 1 status write; 0; 0; one line, `lines_rd` 1, results unchanged. P25Q16H: 01h with two bytes, no 31h. GD25Q16E: CMP and lock bits as before. Macronix: bit 6, no 35h ever |
| protection: every code of both rules on each size; inexact range; volatile then model reset; equal value; Macronix volatile | read-back equals the request; `KW_ERANGE`, `sr_writes` unchanged, the handed-back range then gives `KW_OK`; stored setting returns; 0 writes; `KW_ENOTSUP` |
| program and erase inside, across and just outside the protected range | `KW_EPROT` with no 06h on the bus; outside `KW_OK`; model failure on a part with failure bits: `KW_EIO` |
| unit scheme: after power-up; exact range; ADD, REMOVE; `kw,protect-at-start`; GigaDevice; Macronix before the seal | all hit; exactly the units of the range; only those; set at probe; `KW_ENOTSUP`; `KW_EPERM` |
| seals: wrong key; no `kw,permanent-locks`; each kind; again; after `SR_POWER` | `KW_EINVAL` and no bus traffic; `KW_EPERM`; `one_time_sets` + 1 (power kind: 0) and read back; 0 writes; protect `KW_EPROT` until the model's power cycle |
| every other test at its end; 100,000 random calls of all functions but seal with random arguments | `one_time_sets == 0`, quad enable unchanged |
| sreg: guarded bit; drive strength; volatile; register absent | `KW_EPERM`; written, read back; gone after reset; `KW_ENOTSUP` |
| security, each form: read across registers; program 300 B at 200; erase; locked register; Macronix with an error injected after B1h; a second thread reading the array meanwhile | split, no wrap; pieces 56, 244 (register and page ends); whole registers only; `KW_EPROT`; C1h still sent; never between B1h and C1h. Macronix erase `KW_ENOTSUP`. GD25Q16E: two registers, S12 untouched. id 8 / 16 / `KW_ENOTSUP` |
| cmd: unlisted; listed 77h; 31h listed; with WREN | `KW_EPERM`; passes; `KW_EPERM`; 06h before, wait after |
| wrong use: beyond the chip, erase off 100, len 0, NULL, read-only node, unknown id, 32 MiB chip, `kw,part` with another id, shared id without `kw,part` | `KW_EINVAL` x4 without traffic, `KW_EPERM`, `CAP_UNKNOWN` with basic work, probe `KW_ENOTSUP`, `KW_ENODEV`, subset entry + `CAP_AMBIGUOUS` |
| cut at every bus position of: quad read, quad program, erase, quad enable write, stored protect, seal, security program; then the ROM's sequence of contract 3.2 written in the test, then a probe | the ROM sequence reads the image bytes; probe `KW_OK`; status old or new; torn: reported by `protection()`, repaired by at-start unless locked; `one_time_sets` never above the request |
| thread A erases 1 MiB, B reads on another core; a second device on the bus; suspend | B waits one erase command at most; the other device gets the bus between pieces; suspend returns after the piece |
| derivatives: `ref_m3` (four lines, W25Q128JV) and `ref_m3_py`, whose overlay holds only `kw,part = <KW_NOR_P25Q32SH>`; `ref_m0` with one line and MX25L3233F; a part added in `boards/x/nor_parts.c`; a chip revision whose controller instance has one line | the same test source passes on all; no shared file differs; the revision falls to one line by the controller's answer alone |

**Path budget, read of 256 bytes, built in, four lines:** 1 bus-lock round trip, 2 indirect calls (`read`, `mem`), 1 chip-select cycle, 0 status reads, 0 copies of the data, a 16-byte command on the stack; driver and SPI core at most
150 instructions on M3 and 450 cycles on M0 without mutex and controller [E: frozen as a limit test once measured]. Clocks: EBh 8 + 6 + 6 + 512 = 532, 6Bh 552, 0Bh 2,088, 03h 2,080.

## 11. Changes to other documents

**bus-class.md.** D16: the rejections of status register writes, quad and SFDP are withdrawn; options `KW_CFG_SPI_NOR_FAST_READ`, `_ERASE_64K` go, `KW_CFG_SPI_NOR_SFDP` (1), `KW_CFG_SPI_NOR_MAKERS` (0x0F) come. 3.7: + 4.1 here. 3.8: `flash.h` = section 2; class line `"flash"`: `mandatory-ops` 3;
`struct spi_nor_data` 24 B; `spinor.h` unchanged. 3.10: `KW_EPROT` passes through; `erase_units` stays 4096. 3.13: binding = 4.2; `kw,erase-64k` removed. 3.14: export lines of section 8. 3.15: three rows (another maker's chip, a part not in the table, fewer lines). 4.5: `xspi` gets `mem`; `xqspi` added. 4.6: `nor_io()` is one `kw_spi_mem_held()`; opcodes, dummy clocks, limits
from the entry; pieces with release; check before each piece; probe = 4.3. 6.4: rows for `mem` (fall-back, CHECK, a memory-only controller). 6.5: one lock round trip "per piece"; fast-read and 64 KiB rows replaced by section 10.
7: section 9.
**thin-layers.md.** 2.2 kind 1: the fourteen flash names; 6.2: the release between pieces.
**posix-isolation.md.** 3.8 and file table: `flash.gates` (thirteen gates, `deny kw_flash_seal`), `flash_gate.c`; a structure with an inner pointer needs a hand-written service; `kw,user-access` / `kw,user-range` decide "which
programs".
**boot-firmware.md.** (1) `kw_update_*()` return `KW_EPROT` unchanged, slot untouched; the updater opens the range with `KW_FLASH_PROT_VOLATILE`. (2) NOR medium: the firmware side of contract 3.2 is 4.5 here. (3) Tests: a row "slot
protected"; the storage model is a personality of section 10. (4) Board notes: on Macronix a protected area at address 0 needs the one-time bottom bit.
**shared.md 7.** `KW_EPROT` -17, `KW_ERANGE` -18; if refused, `KW_EPERM` and `KW_EINVAL`.

## 12. Needs confirmation, risks

1. Permanent seals need `kw,permanent-locks` on the node and are denied to isolated programs.
2. Quad enable is stored once; a volatile write at every start has no wear but is not stated for every part.
3. Width 4 in the devicetree is the board's permission to set quad enable (WP#, HOLD#, RESET# of the chip stop working).
4. Not read: data sheets of W25Q32JV, W25Q64JV, GD25Q32E and a 3 V 64 Mbit Macronix part. Which parts are fitted?
7. [A] FFh FFh and C1h at probe are no-ops outside the modes they end; the reset pair during a status write does not corrupt it.
8. A power cut during a stored status write can leave wrong or locked bits: such writes are near zero, the risk is not. No chip was measured.
