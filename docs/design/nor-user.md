# kw-rtos design: the SPI NOR flash for the user (`nor-user.md`)

2026-12-24. Orders: `decisions/shared.md` 21, entry 15:05, points 1-9. Wins over `bus-class.md` 3.7, 3.8, 4.5, 4.6, 6.4, 6.5; what it does not name stays (detection of an absent or busy chip, `nor_wait_ready()`, the busy mark,
`spinor_cb.c`). Chip facts: `research/spi-nor-extended.md` ([V] data sheet, [M] memory); this document wins where it differs (checked again against the sheets, plus W25Q32JV Rev G, W25Q64JV Rev I, GD25B32E Rev 1.1, MX25L6433F Rev 1.4).
[T] run in `design/tmp-nor/`: `bp.c`, and in `check/` the declarations (`hdr.sh`), all protection tables (`bp_sheets.c`), a complete sketch of the driver (`nor_sketch.c`, `parts_new.*`) against a chip model (`model.c`, `run.sh`). [E] estimate, [A] assumption. kw-rtos only: nothing is shared with kw-rom or kw-bl1; 4.5 shows that their frozen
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
    uint32_t how;
    int e;

    if (nor == NULL || kw_flash_info(nor, &fi) != KW_OK) return KW_ENODEV;
    e = kw_flash_read(nor, 0x3F0000u, buf, sizeof buf); /* physical address; 4 data lines if board, controller and chip can */
    if (e == KW_OK) e = kw_flash_erase(nor, 0x3F0000u, 0x10000u); /* one 64 KiB command */
    if (e == KW_OK) e = kw_flash_write(nor, 0x3F00F0u, buf, sizeof buf); /* two page programs, split at the page end */
    if (e != KW_OK) return e;
    how = (fi.caps & KW_FLASH_CAP_PROT_VOLATILE) != 0u ? KW_FLASH_PROT_VOLATILE : KW_FLASH_PROT_STORED;
    e = kw_flash_protect(nor, &r, how); /* KW_ERANGE: r is now { 0, 0x100000 }, nothing changed. Macronix: KW_EPERM (3.4 BOTTOM) */
    if (e == KW_ERANGE) e = kw_flash_protect(nor, &r, how);
    if (e == KW_OK && kw_flash_write(nor, 0x1000u, buf, 16u) != KW_EPROT) return KW_EIO; /* refused, nothing sent */
    if ((fi.caps & KW_FLASH_CAP_SEC) != 0u) { /* register 0 = bytes 0 .. sec_size - 1 */
        e = (fi.caps & KW_FLASH_CAP_SEC_ERASE) != 0u ? kw_flash_sec_erase(nor, 0u, fi.sec_size) : KW_OK;
        if (e == KW_OK) e = kw_flash_sec_write(nor, 0u, buf, 32u);
        if (e == KW_OK) e = kw_flash_sec_read(nor, 0u, buf, 32u);
 /* for ever: kw_flash_seal(nor, KW_FLASH_SEAL_SEC(0), KW_FLASH_SEAL_KEY(KW_FLASH_SEAL_SEC(0))); */
    }
    return e;
}
```

One jump: every `kw_flash_*()` (built in: two loads and `blx` in the caller; a module: the real copy exported by `flash_core.c`, thin-layers 2.2). Function of a class core: `kw_spi_mem()` / `kw_spi_mem_held()` (4.1), once per
chip-select cycle.

## 2. The flash class: `include/kw/drivers/flash.h` (complete; replaces the header of bus-class 3.8)

After the includes of every class header: `#include "kw/drivers/storage.h"` and `#include "kw/drivers/spi.h"` (the `KW_SPI_MEM_*` flags of `struct kw_flash_cmd`).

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
#define KW_FLASH_CAP_SEAL_POWER    0x1000u /* status registers can be locked until power-off (GD25Q64H: until a reset of the chip) */
#define KW_FLASH_CAP_SEAL_PERM     0x2000u /* ... and for ever */
#define KW_FLASH_CAP_AMBIGUOUS     0x4000u /* several parts share this id and the devicetree names none: a common subset, no permanent lock */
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
#define KW_FLASH_PROT_STORED       0x02u /* non-volatile: one or two status writes (wear, 12-50 ms each), only if the stored value differs */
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
#define KW_FLASH_SEAL_KEY_SLOTS(what) (KW_FLASH_SEAL_KEY(what) ^ 0x00B00700u) /* ... although it freezes the protection of a boot slot (3.4) */

struct kw_flash_cmd { /* 16 bytes. The driver copies it first and checks and sends the copy: the caller may be a program with a second thread */
    uint8_t  opcode, addr_len, dummy, flags; /* flags: KW_SPI_MEM_* | KW_FLASH_CMD_WREN */
    uint32_t addr;
    void    *data; /* read into, or (KW_SPI_MEM_OUT) sent from */
    uint32_t len;
};
#define KW_FLASH_CMD_WREN 0x80u /* send 06h first, wait until the chip is ready afterwards (limit: ms_erase_64k); KW_EPERM on a read-only node */
#define KW_FLASH_SREG_VOLATILE 0x100u /* in reg of kw_flash_sreg(): 50h form */

/* All calls: thread context (boot: before the scheduler, polling). KW_ENODEV: device not ready. A bus error of the controller is
 * returned unchanged. KW_ETIMEOUT: the chip stayed busy longer than its entry allows; the next call tests the status first.
 * Mandatory operations of a driver: read, geometry, info (the first three slots). An absent optional one: KW_ENOTSUP. */

/* Read len bytes at physical address off. KW_OK; KW_EINVAL beyond the chip, len 0, NULL (write and erase: the same).
 * One chip-select cycle. */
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
 * protection, no volatile form, STORED for unit locks, ADD or REMOVE in the range scheme, no such scheme. KW_EPROT: the
 * status registers are locked. KW_EPERM: only after kw_flash_seal() (units, or a range from 0 on Macronix); *r unchanged.
 * In the unit scheme every range on the unit grid is exact. The setting is the chip's, not the caller's: one range for all
 * users, and while it is open it is open for all. Allowed on a read-only node. A resume starts the chip anew: the stored
 * setting and kw,protect-at-start are in force then, not an earlier volatile one. */
KW_THIN int kw_flash_protect(const struct kw_device *dev, struct kw_flash_range *r, uint32_t how);
/* Read the protection back from the chip (never from memory) and answer the question in p->ask. KW_OK; KW_ENOTSUP. */
KW_THIN int kw_flash_protection(const struct kw_device *dev, struct kw_flash_prot *p);
/* Status register reg: 1 = 05h; 2 = 35h (Macronix: configuration register, 15h); 3 = the maker's third (15h; MX25R: second
 * byte of 15h), for what the model does not cover (drive strength, pin function, MX25R power mode). mask_val =
 * (mask << 8) | value: mask 0 reads; else change the masked bits and read back. *now = the value at the end. KW_OK; KW_EINVAL
 * value bits outside the mask; KW_EPERM the mask holds a guarded bit (6: one-time and lock bits, quad enable, scheme,
 * dummy clocks and page size, on which the driver's own commands depend, reserved bits); KW_ENOTSUP no such register or
 * no volatile form; KW_EPROT locked; KW_EIO the read-back differs or a one-time bit reads other than remembered (3.2). */
KW_THIN int kw_flash_sreg(const struct kw_device *dev, uint32_t reg, uint32_t mask_val, uint8_t *now);
/* The only way to a lock that a program cannot take back. what: KW_FLASH_SEAL_*; key must be KW_FLASH_SEAL_KEY(what).
 * KW_OK: done and read back, or it was so already (nothing written). KW_EINVAL wrong key or what (nothing sent). KW_EPERM a
 * lock that would freeze the protection of a boot slot (KW_FLASH_SEAL_KEY_SLOTS(what) says that this is meant); a permanent kind on a board without kw,permanent-locks, on a chip with CAP_AMBIGUOUS, or on a read-only node. KW_ENOTSUP the
 * chip has no such lock. KW_EIO the bit did not set. SR_PERM: GigaDevice and Puya sell it "on special order"; whether another
 * part obeys the bits that read back 1,1 is not stated. */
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
 * kw,user-opcodes of the node, or is one the driver never passes (5a); KW_ENOTSUP unknown chip, or lines or dummy clocks
 * the controller cannot make; KW_ETIMEOUT. */
KW_THIN int kw_flash_cmd(const struct kw_device *dev, const struct kw_flash_cmd *c);
```

`struct kw_flash_ops` has these fourteen members in this order with the signatures of the calls; inline bodies as thin-layers 2.2 (mandatory: the jump; optional: NULL test, `KW_ENOTSUP`); with `KW_CFG_SPI_NOR_READ_ONLY` the writing
slots are NULL (`sreg` then only reads). `KW_API_NONE_OPS` (dt-driver-model) is 16 now, so `kw_api_none[]` covers all fourteen; the static assertion of bus-class 3.1 stands in `flash_core.c`. New codes, asked from the owner of `kw_err.h`: `KW_EPROT` -17 (write-protected in the device), `KW_ERANGE` -18 (not exactly possible; the nearest is handed back). Chip erase C7h is sent only for `[0, size)` on a family
marked fast (P25Q: 20 ms [V]); elsewhere it gains nothing and would hold the bus up to 200 s. Capacity: `info.size` = `1 << id[2]` (14h..18h), checked against `size` of the node. A chip above 16 MiB is refused at probe (`KW_ENOTSUP`,
log line; order point 7).

## 3. Protection

**3.1 Range to bits.** All block protection of the makers read is one range that touches an end of the chip, by two rules (research 3.2): A (Winbond, GigaDevice, Puya: 3 bits, top or bottom, 4 KiB steps, complement) and B (Macronix:
4 bits, 64 KiB steps). `nor_bp_range(size, rule, code)` gives the range of a code; `nor_bp_find()` walks the at most 128 codes and returns the code of the wanted range or the smallest range that contains it; it skips the code W25Q does not list (4 KiB steps with n = 6) and
the other setting of a one-time bit. Take both from `bp.c` (300 B on M0, 302 on M3 [T]).
[T `check/bp_sheets.c`: all 1,300 printed rows of 24 data sheets (17 of rule A, 7 of rule B; 2 to 16 MiB) and EVERY range on the 4 KiB grid of every size, 151 million questions, against an independent search over the printed rows: exact exactly when a row has it, otherwise the
smallest row that contains it, 0 errors. The one deviation: four rows of PY25Q32HB (complement with n = 6) contradict the row before them; these codes are never written. `bp.c` read the code "4 KiB steps, n = 5" of a 2 MiB chip as "all": corrected.] Rule A has 40 ranges per size,
rule B 14 to 18, of which 8 to 10 without the one-time bit. The containing range is handed back because who protects wants no byte left open. `[0, 0x90000)` (the slots the ROM reads) is exact on no size; `[0, 0x100000)` is exact on 4, 8 and 16 MiB under both rules.
On Macronix with the bottom bit still 0 a range `[0, x)` shorter than the chip is `KW_EPERM`, `*r` unchanged; without this rule the answer would be `KW_ERANGE` with the WHOLE chip, and a caller that repeats would protect everything.

**3.2 The one writer of status registers.** `nor_sr_set(mask, value, stored, one-time bits that may rise)` is the only path; protection, seals, quad enable and `kw_flash_sreg()` use it. `d->st[3]` holds the STORED values, read twice and compared at probe right after
the reset pair of 4.3 (which ends every volatile setting), and set after each verified stored write.

1. Read the registers. A one-time or lock bit that differs from `st`: `KW_EIO`, nothing written. Without this one bad read (a bit read as 1) is written back into LB1-LB3 for ever [T: the sketch without the comparison does it].
2. What shall be stored is `st` with the change, never what the chip shows: the registers show VOLATILE values too, and a sealed security register would otherwise make a volatile complement bit permanent. A register is written if the stored value differs or the chip
   shows another one; a stored value that is there already is not written (wear; a power cut in a status write can leave wrong bits). Then a volatile setting of other bits that was in force is put back with 50h.
3. One gate before every write: a guarded bit that would go 0 to 1 and is not named by the caller: `KW_EPERM`. Lock bit S8 set: `KW_EPROT`.
4. The bytes, per kind of the entry: **31h kind** (Winbond, GD25Q32E/64E/128E/64H, P25Q32H/32SH/128H, PY25Q): SR1 with 01h and ONE byte, then SR2 is read again, then SR2 with 31h if it is not as wanted. P25Q32H, 32SH and 128H clear CMP, QE and SRP1 with a one-byte 01h, and
   their sheets list no two-byte form; GigaDevice E and H take one byte only [V]. **01h kind** (GD25Q16E, GD25LQ128E, P25Q16H/16LE/80H, P25Q32H option "D"): always two bytes. **Macronix:** one byte; the configuration register (two bytes; MX25R third byte) only when a bit of it changes, so
   that the one-time bottom bit is not sent along with every protection change.
5. Read back and compare: `KW_OK`; else `KW_EPROT` if SR1 bit 7 is set (the WP# pin may hold the registers), else `KW_EIO`.

On the 31h kind a change of both registers is two writes: a cut between them leaves new SR1 with old (or cleared) SR2, a third range. The next start shows it in `kw_flash_protection()`, `kw,protect-at-start` corrects it, and the quad enable of 4.4 is set again.
`VOLATILE` = 50h before each of the same writes: no wear, no busy time, gone at reset; `KW_ENOTSUP` on Macronix [V].

**3.3 Individual locks** (`CAP_UNITS`: Winbond, P25Q32H/32SH/128H, PY25Q by the WPS bit; Macronix after its one-time switch). `SCHEME_UNITS` switches. Then `kw_flash_protect(r)` makes exactly `r` protected (7Eh or 98h, then 36h / 39h,
Macronix E1h with FOUR address bytes [V], for the smaller side); `ADD` and `REMOVE` change only the units of `r`; all volatile by nature. A range off the grid: `KW_ERANGE` and the grid range around it. With `SCHEME_UNITS` stored, or after the Macronix switch, the chip starts locked for EVERY stage: see 3.6. `kw,protect-at-start` (4.2) is how a board lives with "all locked after reset".

**3.4 Seals.** `SR_POWER`: SRL (Winbond, GD25Q64H); elsewhere SRP1,SRP0 = 1,0, and because 1,1 is "for ever", SRP0 is cleared FIRST, read back, and only then SRP1 set [T with SRP0 = 1 at the start]. Written with 06h, not 50h. It ends at power-off; on
GD25Q64H also at the reset pair [V], so at every start; on PY25Q at no reset [V]; the others do not say. `SR_PERM`: SRP0, then SRP1 (a cut or a refusal between them leaves the registers under the WP# pin, repairable), on GigaDevice E and Puya [V "special order"]; `KW_ENOTSUP` on Winbond and GD25Q64H, which need a sequence given on request.
`SEC(n)`: the LB bit; Macronix 2Fh. `UNITS`: 68h. `BOTTOM`: the one-time TB bit. The bit is read first and nothing is written if it is set: a retry is harmless. Permanent kinds need `kw,permanent-locks` and a chip that is known exactly (no `CAP_AMBIGUOUS`).
**Boot slots** (request (3) of boot-firmware 8): `SR_POWER` and `SR_PERM` are refused with `KW_EPERM` while a byte of a partition with `kw,index` 1..4 is protected, and `UNITS` whenever the board has such partitions, because updates and BL1's trial record would end until the
power goes, or for ever. The key `KW_FLASH_SEAL_KEY_SLOTS(what)` does it all the same. The driver takes the places from `KW_DT_SLOT<n>_START`, `_COUNT` (compiled only with `KW_DT_SLOT_UNIT` = 1); they name no chip, so a second NOR of such a board is treated alike [T].
No other path writes a guarded bit: 3.2 has the gate, `kw_flash_cmd()` refuses the opcodes, and the model counts every one-time bit that goes to 1 (section 10).

**3.5 A protected address.** Before each piece (one erase command, or the program of at most 4 KiB under one hold of the lock) the driver reads the registers and computes the range, or reads the lock of each unit the piece touches (3Dh / E0h; at most 16), and returns
`KW_EPROT` without write enable: one to three 2-byte transfers beside a wait of 0.4 ms or more. With `CAP_FAIL_BITS` (P25Q32SH, PY25Q: SR2 bit 2; Macronix: 2Bh bits 5, 6) it reads the failure bit after each wait: `KW_EIO`; this also catches a non-volatile Macronix unit
bit (E2h-E4h), which the check does not read.

**3.6 Partitions, file system, update, boot stages.** They know nothing of protection: `kw_part_write()` and `_erase()` hand `KW_EPROT` through, the file system reports an I/O error. The updater asks first (`ask` / `hit`, boot-firmware 4.2): `KW_EPROT` with nothing changed. The board states the range in `kw,protect-at-start`; who updates or confirms opens it (`VOLATILE`; a power cut or reset returns the stored setting), writes, closes. There is one range: while
it is open every thread and program can write the chip as far as its own rights go; the driver itself never opens anything, not for a moment. Protect the other slot instead of opening everything, or use unit locks (`REMOVE`), where that matters.
**What is STORED binds BL1 as well:** BL1 writes the `tried` word of a slot on trial (contract 2.5, 4.1), knows no protection, and finds by its read-back that the write had no effect: the slot then counts as unconfirmed and a new firmware is never tried. So a stored range, stored
`SCHEME_UNITS`, or the Macronix seal `UNITS` must not cover the state record of slot 3 or 4 on a board whose BL1 runs trials. `kw,protect-at-start` is volatile, so without effect on BL1, except on Macronix, which has no volatile form: leave the property out there or protect other places.

## 4. Quad

**4.1 SPI class: one memory command** (added to `include/kw/drivers/spi.h`, the type and flags before `struct kw_spi_ops`; nothing else of bus-class 3.7 changes).

```c
struct kw_spi_mem_op { /* 16 bytes, on the caller's stack */
    uint8_t  opcode; /* always on one line (no QPI) */
    uint8_t  addr_len; /* address bytes: 0, 3, or 4 (Macronix E0h, E1h; no 4-byte mode is entered) */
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
#define KW_SPI_MEM_CHECK  0x20u /* touch nothing: KW_OK if this controller can run exactly this command with cfg, else KW_ENOTSUP;
                                 * data may be NULL */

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
`ops->transfer`; with `CHECK` just `KW_OK`. Else `KW_ENOTSUP`. A controller with `mem` must run every one-line command with 0, 3 or 4 address bytes and 0 or 8 dummy clocks: the driver needs no other one-line form. `xspi` walks the phases, `xqspi` writes the command into its registers (order point 9); either may use DMA for the data phase (point 8). Cost for everybody else: 4 B per controller table and 304 B in the SPI core (M3 298) [T], dropped from an image without a memory consumer; `kw_spi_transfer()` keeps its path.

**4.2 Devicetree** (`dts/bindings/flash/spi_nor.json`; chip facts are NOT here, they are in the entry):

| Property | Meaning |
|---|---|
| `spi-max-frequency` | what board and wiring allow; the driver uses min(this, entry) for every command (one configuration; with dual or quad reads the lower limit of those); 33 MHz at most until the entry is known |
| `spi-rx-bus-width`, `spi-tx-bus-width` | data lines wired between chip and controller: 1 (default), 2, 4. Width 4 says that IO2 and IO3 go only to the controller, so quad enable may be set |
| `kw,part = <KW_NOR_...>` | the exact part (`include/kw/dt-bindings/spi_nor.h`), for shared ids and invisible ordering options. Another id is read: probe `KW_ENODEV`, log line |
| `kw,protect-at-start = <off len>` | after probe exactly this range is protected: volatile where the chip can, else stored and written only if different. Not exact: probe `KW_ERANGE` (Macronix bottom range before the seal: `KW_EPERM`); `KW_EPROT` if the registers are locked and differ. A derived board with another size or maker checks this value first |
| `kw,permanent-locks` | the board allows the permanent kinds of `kw_flash_seal()` |
| `kw,user-opcodes = <0xAABBCCDD>` | up to four opcodes (00 = unused) that `kw_flash_cmd()` passes |
| `kw,user-access`, `kw,user-range` | isolation (section 8) |
| `size`, `kw,program-timeout-ms`, `kw,erase-timeout-ms`, `m25p,fast-read`, `read-only` | as before; size and times count only without an entry |

**4.3 Probe** (`spi_nor_hw_init()`, bus lock held, the frame of bus-class 4.6):

1. The clock is at most 33 MHz until step 3 found the entry. One cycle FFh FFh on one line: ends a continuous read that other software left (research 2.2); a no-op otherwise [V for the parts read].
2. `nor_detect()` as before (9Fh, 05h; absent, busy, stuck).
3. Entry: `kw,part` → that entry, id compared. Else the first part with this id (shared id: the subset entry, `CAP_AMBIGUOUS`). Else none: `CAP_UNKNOWN`; with `KW_CFG_SPI_NOR_SFDP` (default 1) 5Ah gives size and the 4 KiB erase
   opcode, nothing else (Puya's tables lack quad enable, times and page size; none speaks of protection or security registers [V]).
4. With an entry: 66h, 99h, 100 us, status until ready. The chip is idle here (step 2), so nothing is cut. All parts of the table have the pair [V]. It ends every volatile state other software or the run before a CPU-only reset left: volatile protection, dummy clocks,
   page size, burst wrap; the registers now show the STORED values. Macronix: C1h (OTP mode) [A: a no-op outside the mode]. Then `st` is read twice (3.2).
5. Quad enable (4.4) if the receive width of the node is 4.
6. Lines: for read the candidates EBh (1-4-4, 6 dummy clocks), 6Bh (1-1-4, 8), 3Bh (1-1-2, 8), 0Bh (8); the first one that the widths of the node allow, for which quad enable reads 1 (four lines), that `kw_spi_mem_held(CHECK)` accepts and that is
   faster than 0Bh at its own clock limit (MX25R in low power: 8 MHz for dual and quad against 33). EBh is left out when the NON-VOLATILE dummy bit of GigaDevice is set (GD25Q16E S12, the others S16: 10 dummy clocks then [V]); 6Bh does not depend on it.
   EBh and the quad programs also need transmit width 4. Program: 32h, or 38h (1-4-4) on Macronix, if a quad read was chosen and `CHECK` accepts it; else 02h. Unknown chip: 03h, or 0Bh with `m25p,fast-read`.
7. `kw,protect-at-start`.

**4.4 Quad enable, once.** Kind from the entry: none; SR1 bit 6 by 01h (Macronix); SR2 bit 1 by 31h (Winbond, GD25Q32E/64E/128E/64H, P25Q32H/32SH/128H, PY25Q); SR2 bit 1 by 01h with two bytes (GD25Q16E, GD25LQ128E, small P25Q, where 31h is
another register, P25Q32H option "D", where it is invalid). Bit set (delivered so, or set at the first start): nothing is written, now and at every later start. Clear: one stored change by 3.2; still clear (locked, refused): fewer lines, a log line. An image with `KW_CFG_SPI_NOR_READ_ONLY` uses the bit
if it is set and never sets it. So the cost is one status write per chip, in practice at the factory test. The driver never clears the bit and `kw_flash_sreg()` guards it. Quad enable turns off WP#, HOLD# and RESET# of the chip [V]: `sr_lock` never
reports `_PIN` then.

**4.5 After a reset; kw-rom and kw-bl1.** Their read (contract 3.2, frozen): ABh, 1 ms, 66h, 99h, 05h until ready, 03h. What kw-rtos can leave behind at any instant, and why that read still works:

| State left | Why the ROM still reads |
|---|---|
| quad enable = 1 (stored) | it changes pins only; ABh, 66h, 99h, 05h, 03h are one-line commands and work [V] |
| a quad or dual read or program cut in the middle | no mode is entered: the mode byte is always FFh (checked by the model on every EBh) and QPI, 4-byte mode and B7h are never sent. The cycle ends when chip select rises [T `check/romcut.py`: every command cut after every clock]. If chip select stays LOW over the reset, the bits of the ROM's ABh can complete the mode byte of an EBh: continuous read is entered and swallows 66h, 99h; 05h and 03h then work [T] |
| a status write cut in the middle | chip select high: not on a byte border, so ignored [V]; a two-byte 01h cut after its first byte clears CMP and QE (31h kind: nothing), set again at the next probe. **Chip select low over the reset: the ROM's ABh becomes the data byte**, 31h then writes ABh into SR2 (locks LB1, LB3 and SRP1), 01h of Macronix writes ABh into the configuration register (one-time bottom bit) [T]. So the BOARD must make CS# rise at a reset of the SoC: a pull-up at CS#, and pins that are released by the reset |
| erase, program or status write running | the reset pair aborts or the status poll waits (up to 500 ms; a status write lasts at most 50 ms). The unit under work is undefined, as after a power cut: boot-firmware's update order covers it |
| volatile protection, unit locks, Macronix OTP mode | cleared by 66h/99h; protection does not hinder reading |
| stored protection, seals | reading is not affected; WRITES of BL1 are (3.6) |

So the contract's sentence about 4-byte, continuous-read and QPI mode holds by construction; the test of section 10 cuts the bus at every position of every command and runs the ROM's sequence. kw-rtos itself after a reset: steps 1, 2, 4
and 5 of 4.3.

## 5. Security registers

| Form (entry) | Area as data | Commands |
|---|---|---|
| registers: Winbond 3 x 256 B; GigaDevice 3 x 1024 B (GD25Q16E: 2 x 1024 B from chip address 0, lock bits S10, S11); Puya 3 x 512 B (small P25Q) or 3 x 1024 B | kind, count, log2 size, first address >> 12, first lock bit | read 48h + 8 dummy clocks; program 42h, split at 256 B and at the register end (the chip wraps inside a register [V]); erase 44h, wait as a 4 KiB erase; lock: the LB bit by `kw_flash_seal()` |
| OTP mode: Macronix 512 B for the customer (MX25L3233F: or for the factory, then locked; MX25L12835F: the first 16 B may hold a serial number of the factory); MX25L6433F, MX25L12833F, MX25R6435F and the U parts show the factory half as a second register, locked when 2Bh bit 0 is 1 | the same | B1h, 0Bh or 02h on one line, C1h under ONE hold of the bus lock, C1h on every path, because the array is unreachable in between [V]. If C1h itself fails, or the chip is still busy and would ignore it, a state bit makes the next operation of anybody wait and send C1h first: else its read would return OTP bytes as data with `KW_OK`. No erase: `CAP_SEC_ERASE` clear, `kw_flash_sec_erase()` `KW_ENOTSUP` (the chip has no such thing). Lock: 2Fh |

Chip address of byte `off`: `((first + off / sec_size) << 12) | (off % sec_size)`. A locked register is known before any write (lock bits are read first): `KW_EPROT`. Unique id: 4Bh, three address bytes 0 and 8 dummy clocks (the same clocks as "four dummy bytes", and no controller has to make 32 dummy clocks), 8 bytes (Winbond) or 16
(GigaDevice, Puya) [V]; Macronix has none. `kw_flash_info()` gives `sec_count`, `sec_size`, `uid_len`, the two caps; `kw_flash_protection()` gives `sec_locked`.

## 5a. Functions of one maker

| Maker's own | Reached by |
|---|---|
| 256-byte erase and 20 ms chip erase (P25Q); failure bits; 128-bit id; WPS locks; OTP area without erase; 1-4-4 program (Macronix) | the common calls; `kw_flash_info()` says so |
| third-register bits: output strength, HOLD/RESET pin, MX25R high-performance bit (volatile: set again after each start; the reads chosen at probe stay) | `kw_flash_sreg()`; Puya's page-size bits and all dummy-clock bits are readable only, because 81h and EBh of the driver depend on them |
| Puya's status output 25h, Macronix non-volatile unit bits E2h-E4h and factory mode 41h, dual program A2h, anything of a later chip | `kw_flash_cmd()`, opcode listed by the board in `kw,user-opcodes` |
| burst wrap 77h / C0h, deep power-down B9h, QPI | not: they change what every other user reads (an EBh of the driver would wrap at 8 to 64 bytes; a sleeping chip answers FFh to a read that returns `KW_OK`, and a probe after a CPU-only reset finds no chip). Suspend 75h finds nothing to suspend: operations are complete when the lock is free |

`kw_flash_cmd()` is safe because it runs under the bus lock between two complete operations, waits for the chip with `KW_FLASH_CMD_WREN`, refuses an opcode the board did not list, and never passes seventeen opcodes, listed or not, that on
some maker change a mode, a volatile protection or a one-time bit or bypass the one writer of 3.2: 01h, 11h, 2Ch (Macronix lock register, one-time), 2Fh, 31h, 35h, 38h, 42h, 50h, 66h, 68h, 77h, 99h, B1h, B7h, B9h, C0h. An array opcode in the list (02h, 20h, 03h ...) reaches every address,
past `kw,user-range`: a board that isolates programs does not list one. There is no layer per maker: the differences are fields of the entry. **A chip the table lacks:**
the board's file `boards/<board>/nor_parts.c` defines `kw_board_nor_parts[]` and `kw_board_nor_nparts` (weak and empty in the driver), searched first, numbers C0h..FFh, each pointing to a family of the driver or of the same file. No
shared file changes.

## 6. Chip table (`drivers/flash/spi_nor_parts.c`, private header `spi_nor_parts.h`)

Header (every bit is defined here; compiled and run [T]):

```c
struct spi_nor_family { /* 16 bytes, const */
    uint8_t sr;       /* NOR_QE_* | NOR_R3_* | NOR_DC_*: how the registers are written */
    uint8_t prot;     /* NOR_P_* */
    uint8_t units;    /* NOR_U_* */
    uint8_t seal;     /* NOR_L_* */
    uint8_t sec;      /* NOR_SEC_* | count << 2 | log2(size) << 4 */
    uint8_t sec2;     /* chip address of register 0 >> 12 | (bit of its lock in SR2) << 4 */
    uint8_t misc;     /* NOR_M_* | bytes of the unique id / 8 */
    uint8_t guard[3]; /* bits of SR1, SR2 (Macronix: CR), register 3 that kw_flash_sreg() never changes */
    uint8_t t_w, t_pp;   /* longest status write and page program, ms */
    uint8_t t_4k, t_64k; /* longest 4 KiB erase in 10 ms, 64 KiB erase in 100 ms: worst temperature grade of the data sheet */
    uint8_t mhz, mhz4;   /* top clock of 0Bh and the commands; of 3Bh, 6Bh, EBh with default dummy clocks: lowest supply voltage */
};
#define NOR_QE_NONE  0x00u /* no quad enable bit known: never four lines */
#define NOR_QE_S1B6  0x01u /* Macronix: SR1 bit 6. SR1 alone: 01h + 1 byte; CR (read 15h): 01h + SR1 + CR */
#define NOR_QE_31H   0x02u /* SR2 bit 1. SR1: 01h + 1 byte; SR2: 31h. After 01h SR2 is read again: Puya clears it */
#define NOR_QE_01W   0x03u /* SR2 bit 1. Always 01h + SR1 + SR2, one byte would clear SR2 */
#define NOR_QE_MASK  0x03u
#define NOR_R3_NONE  0x00u /* third register: none; */
#define NOR_R3_11H   0x04u /* read 15h, written 11h; */
#define NOR_R3_31H   0x08u /* read 15h, written 31h (P25Q16H); */
#define NOR_R3_CR2   0x0Cu /* second byte of 15h, third byte of 01h (MX25R) */
#define NOR_R3_MASK  0x0Cu
#define NOR_DC_SR2   0x10u /* NON-VOLATILE dummy bit in SR2 bit 4 (GD25Q16E) */
#define NOR_DC_SR3   0x20u /* ... in SR3 bit 0 (GD25Q32E/64E/128E/64H): when set, EBh is not used */
#define NOR_P_A      0x01u /* rule A with complement */
#define NOR_P_B      0x02u /* rule B, the bottom bit (CR bit 3) can be set once */
#define NOR_P_VOL    0x04u /* 50h: volatile status write */
#define NOR_P_FAIL2  0x08u /* SR2 bit 2 after a program or erase: failed */
#define NOR_P_FAILB  0x10u /* 2Bh bits 5, 6: failed */
#define NOR_U_WPS    0x01u /* SR3 bit 2 selects 36h 39h 3Dh 7Eh 98h */
#define NOR_U_DPB    0x02u /* after 68h (2Bh bit 7 = 1): E0h, E1h with FOUR address bytes, 7Eh, 98h */
#define NOR_L_SRL    0x01u /* power lock: SR2 bit 0 */
#define NOR_L_SRP    0x02u /* power lock: SR2 bit 0 = 1 with SR1 bit 7 = 0 (cleared first: 1,1 is for ever) */
#define NOR_L_PERM   0x04u /* for ever: SR1 bit 7, then SR2 bit 0 */
#define NOR_SEC_REGS 0x01u /* 48h, 42h, 44h */
#define NOR_SEC_OTP  0x02u /* B1h, C1h, 2Fh */
#define NOR_M_PP38   0x04u /* quad program 38h (1-4-4) instead of 32h (1-1-4) */
#define NOR_M_PAGE   0x08u /* 81h erases 256 bytes */
#define NOR_M_FASTCE 0x10u /* C7h ends within 1 s */
#define NOR_M_DP     0x20u /* register 3 bit 7 is non-volatile and makes 81h erase 512 bytes: when set, no 81h */

struct spi_nor_part { /* 6 bytes, const */
    uint8_t id[3];
    uint8_t part;     /* KW_NOR_*: the number a devicetree names */
    uint8_t family;   /* index */
    uint8_t flags;    /* NOR_PF_SHARED_ID | NOR_PF_SUBSET (the entry taken for a shared id without kw,part) */
};
#define NOR_PF_SHARED_ID 0x01u
#define NOR_PF_SUBSET    0x02u
```

Table (240 B + 174 B). Times: the longest of all temperature grades in the sheet; clocks: the lowest of the supply range. All values [V] except the id of GD25Q32E (its sheet was not found; GD25B32E, read, has the id C8 40 16):

```c
enum { F_WB, F_GDE, F_GDH, F_GDL, F_GD16, F_P16, F_P32, F_P32S, F_P32D, F_PY, F_MXF, F_MX35, F_MX32, F_MX64, F_MXR };
#define SEC(kind, n, lg) ((uint8_t)((kind) | (n) << 2 | (lg) << 4))
static const struct spi_nor_family nor_fam[] = {
/*          sr                                       prot                      units      seal                    sec                      sec2  misc                                     guard                 tW tPP 4K 64K MHz */
[F_WB]   = { NOR_QE_31H | NOR_R3_11H, NOR_P_A | NOR_P_VOL, NOR_U_WPS, NOR_L_SRL, SEC(NOR_SEC_REGS, 3, 8), 0x31, 1u, { 0x83, 0xBF, 0x1F }, 15, 3, 40, 20, 104, 104 },
[F_GDE]  = { NOR_QE_31H | NOR_R3_11H | NOR_DC_SR3, NOR_P_A | NOR_P_VOL, 0, NOR_L_SRP | NOR_L_PERM, SEC(NOR_SEC_REGS, 3, 10), 0x31, 2u, { 0x83, 0xBF, 0x1F }, 30, 4, 80, 30, 104, 104 },
[F_GDH]  = { NOR_QE_31H | NOR_R3_11H | NOR_DC_SR3, NOR_P_A | NOR_P_VOL, 0, NOR_L_SRL, SEC(NOR_SEC_REGS, 3, 10), 0x31, 2u, { 0x83, 0xBF, 0x1F }, 30, 3, 50, 20, 104, 104 },
[F_GDL]  = { NOR_QE_01W, NOR_P_A | NOR_P_VOL, 0, NOR_L_SRP | NOR_L_PERM, SEC(NOR_SEC_REGS, 3, 10), 0x31, 2u, { 0x83, 0xBF, 0xFF }, 50, 4, 50, 30, 104, 104 },
[F_GD16] = { NOR_QE_01W | NOR_DC_SR2, NOR_P_A | NOR_P_VOL, 0, NOR_L_SRP | NOR_L_PERM, SEC(NOR_SEC_REGS, 2, 10), 0x20, 2u, { 0x83, 0xBF, 0xFF }, 30, 4, 80, 30, 104, 104 },
[F_P16]  = { NOR_QE_01W | NOR_R3_31H, NOR_P_A | NOR_P_VOL, 0, NOR_L_SRP | NOR_L_PERM, SEC(NOR_SEC_REGS, 3, 9), 0x31, 2u | NOR_M_PAGE | NOR_M_FASTCE | NOR_M_DP, { 0x83, 0xBF, 0xFF }, 12, 3, 2, 1, 104, 104 },
[F_P32]  = { NOR_QE_31H | NOR_R3_11H, NOR_P_A | NOR_P_VOL, NOR_U_WPS, NOR_L_SRP | NOR_L_PERM, SEC(NOR_SEC_REGS, 3, 10), 0x31, 2u | NOR_M_PAGE | NOR_M_FASTCE, { 0x83, 0xBF, 0x1F }, 12, 3, 3, 1, 104, 104 },
[F_P32S] = { NOR_QE_31H | NOR_R3_11H, NOR_P_A | NOR_P_VOL | NOR_P_FAIL2, NOR_U_WPS, NOR_L_SRP | NOR_L_PERM, SEC(NOR_SEC_REGS, 3, 10), 0x31, 2u | NOR_M_PAGE | NOR_M_FASTCE, { 0x83, 0xBF, 0x1F }, 12, 3, 3, 1, 104, 104 },
[F_P32D] = { NOR_QE_01W, NOR_P_A | NOR_P_VOL, 0, NOR_L_SRP | NOR_L_PERM, SEC(NOR_SEC_REGS, 3, 10), 0x31, 2u | NOR_M_PAGE | NOR_M_FASTCE, { 0x83, 0xBF, 0xFF }, 12, 3, 3, 1, 104, 104 },
[F_PY]   = { NOR_QE_31H | NOR_R3_11H, NOR_P_A | NOR_P_VOL | NOR_P_FAIL2, NOR_U_WPS, NOR_L_SRP | NOR_L_PERM, SEC(NOR_SEC_REGS, 3, 10), 0x31, 2u, { 0x83, 0xBF, 0x1F }, 12, 3, 30, 12, 104, 104 },
[F_MXF]  = { NOR_QE_S1B6, NOR_P_B | NOR_P_FAILB, NOR_U_DPB, 0, SEC(NOR_SEC_OTP, 2, 9), 0, NOR_M_PP38, { 0xC3, 0xF8, 0xFF }, 40, 3, 20, 20, 104, 84 },
[F_MX35] = { NOR_QE_S1B6, NOR_P_B | NOR_P_FAILB, NOR_U_DPB, 0, SEC(NOR_SEC_OTP, 1, 9), 0, NOR_M_PP38, { 0xC3, 0xF8, 0xFF }, 40, 2, 12, 7, 104, 84 },
[F_MX32] = { NOR_QE_S1B6, NOR_P_B | NOR_P_FAILB, 0, 0, SEC(NOR_SEC_OTP, 1, 9), 0, NOR_M_PP38, { 0xC3, 0xFE, 0xFF }, 40, 2, 20, 10, 133, 80 },
[F_MX64] = { NOR_QE_S1B6, NOR_P_B | NOR_P_FAILB, 0, 0, SEC(NOR_SEC_OTP, 2, 9), 0, NOR_M_PP38, { 0xC3, 0xFE, 0xFF }, 40, 2, 20, 10, 133, 80 },
[F_MXR]  = { NOR_QE_S1B6 | NOR_R3_CR2, NOR_P_B | NOR_P_FAILB, 0, 0, SEC(NOR_SEC_OTP, 2, 9), 0, NOR_M_PP38, { 0xC3, 0xFF, 0xFD }, 30, 10, 24, 35, 33, 8 },
};
#define SH NOR_PF_SHARED_ID
#define SB (NOR_PF_SHARED_ID | NOR_PF_SUBSET)
static const struct spi_nor_part nor_parts[] = {
    { { 0xEF, 0x40, 0x16 }, 1, F_WB, 0 }, { { 0xEF, 0x70, 0x16 }, 2, F_WB, 0 }, /* W25Q32JV -IQ, -IM */
    { { 0xEF, 0x40, 0x17 }, 3, F_WB, 0 }, { { 0xEF, 0x70, 0x17 }, 4, F_WB, 0 }, /* W25Q64JV */
    { { 0xEF, 0x40, 0x18 }, 5, F_WB, 0 }, { { 0xEF, 0x70, 0x18 }, 6, F_WB, 0 }, /* W25Q128JV */
    { { 0xEF, 0x80, 0x17 }, 7, F_WB, 0 }, /* W25Q64JW-IM */
    { { 0xC8, 0x40, 0x16 }, 17, F_GDE, 0 }, /* GD25Q32E, GD25B32E */
    { { 0xC8, 0x40, 0x17 }, 18, F_GDE, SB }, { { 0xC8, 0x40, 0x17 }, 19, F_GDH, SH }, /* GD25Q64E, GD25Q64H */
    { { 0xC8, 0x40, 0x18 }, 20, F_GDE, 0 }, { { 0xC8, 0x60, 0x18 }, 21, F_GDL, 0 }, /* GD25Q128E, GD25LQ128E */
    { { 0xC8, 0x40, 0x15 }, 22, F_GD16, 0 }, /* GD25Q16E */
    { { 0x85, 0x60, 0x15 }, 33, F_P16, 0 }, { { 0x85, 0x60, 0x14 }, 34, F_P16, 0 }, /* P25Q16H = P25Q16LE, P25Q80H */
    { { 0x85, 0x60, 0x16 }, 35, F_P32, SB }, { { 0x85, 0x60, 0x16 }, 36, F_P32S, SH }, /* P25Q32H, P25Q32SH */
    { { 0x85, 0x60, 0x16 }, 41, F_P32D, SH }, /* P25Q32H, ordering option "D" */
    { { 0x85, 0x60, 0x18 }, 37, F_P32, 0 }, /* P25Q128H */
    { { 0x85, 0x20, 0x16 }, 38, F_PY, 0 }, { { 0x85, 0x20, 0x17 }, 39, F_PY, 0 }, { { 0x85, 0x20, 0x18 }, 40, F_PY, 0 },
    { { 0xC2, 0x20, 0x16 }, 49, F_MX32, 0 }, { { 0xC2, 0x20, 0x17 }, 50, F_MX64, 0 }, /* MX25L3233F, MX25L6433F */
    { { 0xC2, 0x20, 0x18 }, 51, F_MX35, SB }, { { 0xC2, 0x20, 0x18 }, 52, F_MXF, SH }, /* MX25L12835F, MX25L12833F */
    { { 0xC2, 0x25, 0x37 }, 53, F_MXF, 0 }, { { 0xC2, 0x25, 0x38 }, 54, F_MXF, 0 }, /* MX25U6432F, MX25U12832F */
    { { 0xC2, 0x28, 0x17 }, 55, F_MXR, 0 }, /* MX25R6435F */
};
```

What the groups stand for: WB Winbond JV / JW; GDE, GDH, GDL, GD16 GigaDevice E, H, LQ and the 2 MiB chip; P16 small Puya P25Q, P32 P25Q32H and 128H, P32S with failure bit, P32D ordering option "D" (31h invalid, two-byte 01h; its configure register is read by 45h, so no unit locks);
PY PY25Q; MXF / MX35 Macronix with 68h, OTP 2 x 512 / 1 x 512; MX32 / MX64 without 68h, the same two sizes; MXR MX25R. P25Q40U and smaller are not in the table: their protection tables are others and were not checked.

The four mandatory makers have an entry for each of 4, 8 and 16 MiB. **Id:** candidate parts and size. **Devicetree:** the exact part where the id cannot tell (C8 40 17, 85 60 16, C2 20 18), lines and clock of the board, what the board allows (4.2). Without `kw,part` the entry marked
SUBSET is used. **A board with P25Q32H option "D" must name the part:** without it 15h is no command of the chip, so the register that selects the lock scheme reads as noise, and the probe or every write may fail (nothing is damaged: the wrong 31h is ignored [V]). **Entry:** everything a maker does differently. **SFDP:** only size and 4 KiB erase of a chip
without entry. **Unknown chip:** one line as in bus-class (03h, 02h, 20h, times of the node), `CAP_UNKNOWN`, all else `KW_ENOTSUP`; nothing maker-specific is sent to it. An entry is written only from a data sheet that was read (section 12).

## 7. Locks and several users

> **Changed 2026-12-24 16:10 (question of the owner: what if two flash chips are fitted; `decisions/shared.md` section 21, entry 16:20 point 7; it wins over the lines below).** Two chips are two devices (`nor0`, `nor1`), on two chip
> selects of one bus or on two controllers, of any two makers; each has its own table entry, protection, security registers, partitions and state. **An erase does not hold the bus while the chip works:** under the bus lock the driver
> tests `d->busy`, sends write enable and the erase command, sets `d->busy` and unlocks; it then sleeps and looks at the status in short bus holds (every 2 ms at first, later every tick up to 10 ms), clears `d->busy` in the hold that finds the
> chip ready and evaluates the failure bits there. Every other operation on the SAME chip that finds `d->busy` set under the bus lock unlocks, sleeps one tick and tries again, at most `10 x` the longest erase time of the entry, then
> `KW_ETIMEOUT`; the other chip and every other device of the bus go on meanwhile. A page program (at most a few milliseconds) and a status write keep the bus as below. Where the caller cannot sleep (before the scheduler) the driver
> polls and holds the bus. A caller that is killed during the sleep holds no mutex: it holds `d->busy`, so the state byte says who set it, and the next user finishes the wait itself (reads the status and clears the mark when the chip is ready): no
> owner is needed. Suspend waits until the chip is ready. Cost for a read: one load and one compare; no second lock. Probe treats each chip on its own; the pair 66h/99h goes to one chip select only.
> Tests added to section 10: two chips of different makers on one bus and on two controllers; erase of one while the other is read, programmed and protected (the other waits less than 5 ms); two threads on one chip; kill during an
> erase and use by another thread; suspend during an erase; a slow device beside the chips on the same bus.

- Every operation: checks, `kw_spi_lock()`, `kw_dev_is_ready()`, the pieces through `kw_spi_mem_held()`, `kw_spi_unlock()`. No second lock and no copy of the protection in RAM (`struct spi_nor_data`: 16 → 32 B: entry pointer, `erase_min`,
  the read and program command, part, and the three STORED register values of 3.2, which only the one writer changes under this lock), so nothing goes stale between users.
- Held without a gap: write enable + command + wait; the read-modify-write-verify of a status register; 50h + write; B1h .. C1h.
- Released and taken again between two erase commands and at every 4 KiB border of a program; after taking it again the driver tests `kw_dev_is_ready()`, the busy mark and the protection anew (if the bus cannot be locked again the operation ends with that code and must NOT unlock). So a reader, another program or another device of the bus waits at most `ms_erase_64k` (typically 0.15-0.3 s). The chip cannot read while it
  erases; suspend (75h) is not built. The driver never sends one, and a suspended erase left by other software ends with the reset pair of the probe. Two writers of one range are ordered per piece, never inside a command; who needs more has a lock of its own (partitions, file system). A read is one cycle of any length.
- Power cut in a status write: never write a value that is there; prefer the volatile form; quad enable once; nothing is remembered across a start (probe and `kw_flash_protection()` read the chip, `kw,protect-at-start` writes what
  differs). A cut that leaves the registers locked or a lock bit set cannot be repaired: section 12.
- `kw_pm_suspend()` waits for the piece that runs; an erase of several pieces then ends with `KW_ENODEV`. A resume is a probe (4.3): volatile settings of a program are gone, `kw,protect-at-start` is in force.

## 8. Isolation and modules

`KW_CFG_USERSPACE=1`: `drivers/flash/flash.gates` (form: posix-isolation 3.8; a bad pointer or device is `KW_EINVAL` there):

```text
kw_flash_read        gate:kw  kw_user_flash_read        dev:flash val wbuf:3 val
kw_flash_geometry    gate:kw  kw_flash_geometry         dev:flash out:4
kw_flash_info        gate:kw  kw_flash_info             dev:flash out:6
kw_flash_write       gate:kw  kw_user_flash_write       dev:flash val rbuf:3 val
kw_flash_erase       gate:kw  kw_user_flash_erase       dev:flash val val
kw_flash_protect     gate:kw  kw_user_flash_protect     dev:flash ptr val
kw_flash_protection  gate:kw  kw_user_flash_protection  dev:flash ptr
kw_flash_sreg        gate:kw  kw_user_flash_sreg        dev:flash val val ptr
kw_flash_sec_read    gate:kw  kw_user_flash_sec_read    dev:flash val wbuf:3 val
kw_flash_sec_write   gate:kw  kw_user_flash_sec_write   dev:flash val rbuf:3 val
kw_flash_sec_erase   gate:kw  kw_user_flash_sec_erase   dev:flash val val
kw_flash_uid         gate:kw  kw_user_flash_uid         dev:flash wbuf:2 val
kw_flash_cmd         gate:kw  kw_user_flash_cmd         dev:flash in:4
deny kw_flash_seal kw_flash_driver_register
```

The eleven services `kw_user_*` (`drivers/flash/flash_gate.c`, built only then) apply **the rule of the board**, then jump. Three have a `ptr` that they check with `kw_user_ok()` themselves, because it is read AND written or need not be a multiple of 4: `protect` (NULL allowed), `protection`, `sreg`; the
structure is copied to the kernel stack, used there and copied back. `cmd` comes copied (`in:4`); the service checks `data`, `len` with the direction of `flags`. The pointer comes from `kw_dev_find("nor0")` (gated already: `kw_dev_find_class`). The rule: `kw,user-access` on the node with bits
1 READ (read, uid), 2 WRITE (write, erase), 4 PROT (protect, sreg), 8 SEC_READ, 16 SEC_WRITE, 32 CMD (names `KW_NOR_USER_*` in the header of `KW_NOR_<part>`, 4.2; default 0; `info`, `geometry`, `protection` always), and `kw,user-range = <off len>`, the window for read, write and erase of programs (PROT is not limited by it: there is one range per chip). The rights hold for all programs. Default 0 means that a board has to say it: the reference boards set READ, WRITE, PROT, SEC_READ and SEC_WRITE, so the order holds on them with isolation on. Refusal:
`KW_EPERM`. Export groups (an image has ALL unless it picks; an image that is meant for user programs keeps the first three, points 1, 2 and 4 of the order): `flash` (read, geometry, info, write, erase, uid), `flash_prot` (protect, protection, sreg, seal), `flash_sec`, `flash_cmd`; `spi` gains `kw_spi_mem`, `kw_spi_mem_held`, which `drivers/spi/spi.gates` denies like the transfer: they would go around everything here.

## 9. Bytes (`-Os`; Cortex-M3 first, Cortex-M0 in brackets)

[T, sketch `check/nor_sketch.c`, complete but for detection and SFDP; `size.sh`] driver with its tables (families 240, parts 174, operations 56) 7,150 (7,184); of it on the M0: probe with quad enable and line choice 950, protection by range and by units 910, the one writer of the status
registers with read, compare and enable 870, chip and unit check 290, info 300, the frame with read, program, erase, security, seals, sreg, cmd about 2,500. Range rules 302 (300). SPI core 298 (304). Detection 200, SFDP 200 [E]. **Together about 8.2 KB, 3.1-6.2 % of the code RAM, about 7.2 KB of it new**;
+ 16 B of RAM per chip. (The first estimate, 3.2 KB, was half of it.) The Macronix paths are about 760 B of code. Cuts: `KW_CFG_SPI_NOR_MAKERS` (bit per maker, default all four; without Macronix about -0.9 KB [T], another maker only its table lines), `KW_CFG_SPI_NOR_SFDP=0` (-0.2), `KW_CFG_SPI_NOR_READ_ONLY` (about -4 [E]).
**Out:** QPI, 4-byte addresses, DTR, continuous read and execute in place, suspend, dual program, dummy-clock bits for a higher clock, the automatic MX25R power switch, passwords, entries for ISSI, Micron, Zbit, XMC, Boya. `kw_spinor_t` gets nothing of this.

## 10. Model and tests

**Model** (`spi_nor_model`, host; written from the data sheets, not from the driver's table). Personalities: W25Q32JV, W25Q64JV, W25Q128JV, GD25Q32E, GD25Q64E, GD25Q64H, GD25Q128E, GD25LQ128E, GD25Q16E, P25Q16H, P25Q32H, P25Q32H "D", P25Q32SH, P25Q128H, PY25Q64HA, MX25L3233F, MX25L6433F, MX25L12833F, MX25L12835F, MX25R6435F
(`check/model.c` is a start: 37,724 checks, 0 failed; it runs a part of each row marked *). It decodes only the opcodes of its personality (35h on Macronix enters QPI and the one-line side goes dead; 31h on P25Q16H writes the configure register; a one-byte 01h clears SR2 where the
maker says so; a two-byte 01h is ignored by GigaDevice E and H and by P25Q32H; E0h, E1h need four address bytes; stored and volatile registers are kept apart, the reset pair returns the stored ones); applies rule A or B and ignores a program or erase of a protected address in silence, with the failure bit where the part has one; sets all WPS locks at power-up; has 50h, the power lock, the one-time bits with a
counter **`one_time_sets`**, counters `sr_writes` and `violations`; security registers with holes and wrap; the OTP mode as a state; quad phases with lines and dummy clocks checked, ignored without quad enable, the mode byte recorded
(not FFh: a violation; A5h enters continuous read); the times of the part; a chosen status read answers wrong bits; a cut of power or bus at a chosen position with a torn status write (old, new, garbage, or one register new and the other old), with chip select released or held low.

| Case | Expected |
|---|---|
| 4 makers x 3 sizes: probe, info, read, program, erase at 0, at size - 256, across a 64 KiB border | data right; `info` matches the personality; erase(0, 132 KiB) = 2 x D8h + 1 x 20h; P25Q: erase(256, 256) one 81h, erase(0, size) one C7h |
| board with four lines (`xspi`, `xqspi`); with one; width 2; controller refuses 1-4-4 | EBh + 32h (Macronix 38h); 0Bh + 02h; 3Bh; 6Bh; the same data everywhere; mode byte FFh on every EBh |
| quad enable: first probe; second; delivered as 1; status locked | * 1 status write; 0; 0; no quad: `lines_rd` 2 (dual needs no enable), `lines_wr` 1, results unchanged. Dummy bit of GigaDevice set: 6Bh, no EBh. P25Q16H: 01h with two bytes, no 31h. GD25Q16E: CMP and lock bits as before. Macronix: bit 6, no 35h ever |
| protection: every code of both rules on each size; inexact range; volatile then model reset; equal value; Macronix volatile | * read-back equals the request; `KW_ERANGE`, `sr_writes` unchanged, the handed-back range then gives `KW_OK`; stored setting returns; 0 writes; `KW_ENOTSUP` |
| * a volatile range in force, then: seal of register 0; the SAME range stored; `kw_flash_sreg()` stored; power cycle after each | the volatile range stays in force and is not stored; it is written although the chip shows it already; the stored range returns |
| Macronix, bottom bit 0: `[0, 0x100000)`; `[0, 0x90000)`; whole chip | `KW_EPERM`, `*r` unchanged; the same; `KW_OK` |
| program and erase inside, across and just outside the protected range | `KW_EPROT` with no 06h on the bus; outside `KW_OK`; model failure on a part with failure bits: `KW_EIO` |
| unit scheme: after power-up; exact range; ADD, REMOVE; `kw,protect-at-start`; GigaDevice; Macronix before the seal | all hit; exactly the units of the range; only those; set at probe; `KW_ENOTSUP`; `KW_EPERM` |
| seals: wrong key; no `kw,permanent-locks`; shared id without `kw,part`; each kind; again; after `SR_POWER`; `SR_POWER` with SRP0 = 1 before | * `KW_EINVAL` and no bus traffic; `KW_EPERM`; `KW_EPERM`; never 1,1; `one_time_sets` + 1 (power kind: 0) and read back; 0 writes; protect `KW_EPROT` until the model's power cycle |
| every other test at its end; 100,000 random calls of all functions, seal with random keys, random arguments, one status read in ~100 with wrong bits | * `one_time_sets == 0`, quad enable unchanged |
| sreg: guarded bit; drive strength; volatile; register absent | `KW_EPERM`; written, read back; gone after reset; `KW_ENOTSUP` |
| security, each form: read across registers; program 300 B at 200; erase; locked register; Macronix with an error injected at each cycle, C1h included; a second thread reading the array meanwhile | split, no wrap; pieces 56, 244 (register and page ends); whole registers only; `KW_EPROT`; the next read of the array returns the array (*); never between B1h and C1h. Macronix erase `KW_ENOTSUP`. GD25Q16E: two registers, S12 untouched. id 8 / 16 / `KW_ENOTSUP` |
| cmd: unlisted; listed 5Ah; 31h, 77h, 99h listed; with WREN; with WREN on a read-only node; opcode changed by another thread between check and use | `KW_EPERM`; passes; `KW_EPERM`; 06h before, wait after; `KW_EPERM`; the checked opcode is sent |
| wrong use: beyond the chip, erase off 100, len 0, NULL, read-only node, unknown id, 32 MiB chip, `kw,part` with another id, shared id without `kw,part` | `KW_EINVAL` x4 without traffic, `KW_EPERM`, `CAP_UNKNOWN` with basic work, probe `KW_ENOTSUP`, `KW_ENODEV`, subset entry + `CAP_AMBIGUOUS` |
| cut at every bus position of: quad read, quad program, erase, quad enable write, stored protect, seal, security program; then the ROM's sequence of contract 3.2 written in the test, then a probe | the ROM sequence reads the image bytes, also with chip select held low until its first cycle ends (except a cut status write, 4.5); probe `KW_OK`; status old or new; torn: reported by `protection()`, repaired by at-start unless locked; `one_time_sets` never above the request |
| thread A erases 1 MiB, B reads on another core, C sets a range over the rest of it; a second device on the bus; suspend; the bus refuses the lock between two pieces | B waits one erase command at most; A ends with `KW_EPROT` at the first protected piece; the other device gets the bus between pieces; suspend returns after the piece; one lock and one unlock each |
| stored range over slot 4 on a board with trials: the `tried` write of BL1 (contract 2.5) done by the test | no effect: the case that 3.6 forbids is shown |
| isolation: a program with `kw_dev_find("nor0")` and each right alone; a bad pointer; `kw_flash_seal` imported | each call allowed exactly with its right; `KW_EINVAL`; load refused with `KW_ENOSYM` |
| * seal `SR_POWER` / `SR_PERM` with a protected slot, `UNITS` on a board with slots: plain key; key for slots; `SR_POWER` with a protected range outside the slots | `KW_EPERM`, nothing written; done; done |
| derivatives: `ref_m3` (four lines, W25Q128JV) and `ref_m3_py`, whose overlay holds only `kw,part = <KW_NOR_P25Q32SH>`; `ref_m0` with one line and MX25L3233F; a part added in `boards/x/nor_parts.c`; a chip revision whose controller instance has one line | the same test source passes on all; no shared file differs; the revision falls to one line by the controller's answer alone |

**Path budget, read of 256 bytes, built in, four lines:** 1 bus-lock round trip, 2 indirect calls (`read`, `mem`), 1 chip-select cycle, 0 status reads, 0 copies of the data, a 16-byte command on the stack; driver and SPI core at most
150 instructions on M3 and 450 cycles on M0 without mutex and controller [E: measured on `emu_m3` as soon as it runs, then frozen as a limit test]. Clocks: EBh 8 + 6 + 6 + 512 = 532, 6Bh 552, 0Bh 2,088, 03h 2,080. A stored protection change on the 31h kind: 2 status writes at most, 1 when only one register changes (P25Q32H, 32SH, 128H: always 2).

## 11. Changes to other documents

**bus-class.md.** D16: the rejections of status register writes, quad and SFDP are withdrawn; options `KW_CFG_SPI_NOR_FAST_READ`, `_ERASE_64K` go, `KW_CFG_SPI_NOR_SFDP` (1), `KW_CFG_SPI_NOR_MAKERS` (0x0F) come. 3.7: + 4.1 here. 3.8: `flash.h` = section 2; class line `"flash"`: `mandatory-ops` 3;
`struct spi_nor_data` 32 B; `spinor.h` unchanged. 3.10: `KW_EPROT` passes through; `erase_units` stays 4096. 3.13: binding = 4.2; `kw,erase-64k` removed. 3.14: export lines of section 8. 3.15: three rows (another maker's chip, a part not in the table, fewer lines). 4.5: `xspi` gets `mem`; `xqspi` added. 4.6: `nor_io()` is one `kw_spi_mem_held()`; opcodes, dummy clocks, limits
from the entry; pieces with release; check before each piece; probe = 4.3. 6.4: rows for `mem` (fall-back, CHECK, a memory-only controller). 6.5: one lock round trip "per piece"; fast-read and 64 KiB rows replaced by section 10.
7: section 9.
**thin-layers.md.** 2.2 kind 1: the fourteen flash names; 6.2: the release between pieces.
**dt-driver-model.md.** `KW_API_NONE_OPS` is 16 there already: nothing.
**posix-isolation.md.** 3.8: `flash.gates` and its services as in section 8 here; D24 and 3.8 have the form already.
**boot-firmware.md.** 4.2 asks before it changes anything (there already). New: a stored range over a state record stops BL1's trials (3.6); request (3) of section 8 there is answered (3.4); tests: a row "slot protected", the storage model is a personality of section 10; board notes: on Macronix a protected
area at address 0 needs the one-time bottom bit and there is no volatile form, and CS# has a pull-up (4.5).
**shared.md 7.** `KW_EPROT` -17, `KW_ERANGE` -18; if refused, `KW_EPERM` and `KW_EINVAL`.

## 12. Needs confirmation, risks

1. Permanent seals need `kw,permanent-locks` on the node and an exactly known part, and are denied to isolated programs.
2. Quad enable is stored once; a volatile write at every start has no wear but is not stated for every part.
3. Width 4 in the devicetree is the board's permission to set quad enable (WP#, HOLD#, RESET# of the chip stop working).
4. Which parts are fitted? The data sheet of GD25Q32E was not found (id and family from GD25B32E, whose quad enable is fixed at 1).
5. The board must pull CS# up and the SoC must release the pin at a reset (4.5): else a reset inside one status write can set one-time bits. The window is about 10 clocks, open only while a stored status write is sent.
6. Size: about 8.2 KB with all four makers, not 4.1 as first estimated (section 9). Default stays "all makers"; a board that fits one maker can cut.
7. [A] FFh FFh and C1h at probe are no-ops outside the modes they end; the reset pair during a status write does not corrupt it (ROM only: kw-rtos sends the pair to an idle chip).
8. A power cut during a stored status write can leave wrong or locked bits: such writes are near zero, the risk is not. No chip was measured.
9. A chip of another maker with an id of the table (older generations such as W25Q128FV or GD25Q64C, copies) gets that entry. The steps of 3.2 (SR2 read again, read-back, gate) hold for both ways a one-byte 01h is known to act; protection ranges, lock kinds and OTP of such a part were not checked.
