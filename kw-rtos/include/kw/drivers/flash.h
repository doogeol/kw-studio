/* Class "flash" (KW_CLASS_FLASH): NOR flash memory. Read, program and erase by physical address, write protection, status
 * registers, security registers and the unique ID.
 *
 * Every call below is one jump to the driver of the device. It takes the lock that protects the chip, checks its arguments
 * and the state of the device and returns when the chip has finished. The names and numbers of the parts are in
 * kw/dt-bindings/spi_nor.h.
 *
 * Context of all calls: thread, or boot (before the scheduler starts, polling). Results that every call may give besides
 * its own:
 *
 *   KW_ENODEV    the device is not ready
 *   KW_ENOTSUP   this chip, this controller or this build of the driver cannot do it
 *   KW_EGUARD    the last check in front of the chip has stopped a command, or has done so before for any storage of the
 *                system: then nothing is written until the next reset (kw/guard.h), neither to the array nor to what a status
 *                register keeps without power; a volatile protection can still be changed. No mistake of the caller
 *   KW_ETIMEOUT  the chip stayed busy longer than its data sheet allows. The next call asks the chip first and gives the same
 *                result, without touching the data, as long as it is still busy
 *   other        an error of the bus controller, unchanged */
#ifndef KW_DRIVERS_FLASH_H
#define KW_DRIVERS_FLASH_H

#include <kw/device.h>
#include <kw/linker.h>
#include <kw/drivers/spi.h>
#include <kw/drivers/storage.h>

/* A range of the chip in bytes. len 0: nothing. */
struct kw_flash_range {
    uint32_t off;                   /* physical address of the first byte */
    uint32_t len;                   /* bytes */
};

/* What the chip is and can do: 24 bytes. From the table of the driver and from the start of the device: no bus traffic. */
struct kw_flash_info {
    uint32_t size;                  /* bytes */
    uint32_t caps;                  /* KW_FLASH_CAP_* */
    uint8_t  id[3];                 /* JEDEC ID: maker, type, capacity */
    uint8_t  part;                  /* KW_NOR_* of the entry in use; 0: none, an unknown chip */
    uint8_t  lines_rd, lines_wr;    /* data lines in use for reading and for programming: 1, 2 or 4 */
    uint8_t  sec_count;             /* security registers (OTP areas); 0: none */
    uint8_t  uid_len;               /* bytes of the unique ID: 0, 8 or 16 */
    uint16_t sec_size;              /* bytes of one security register: 256 to 1024; 0 without one */
    uint16_t erase_min;             /* smallest erase, and the alignment of kw_flash_erase(): 4096, or 256 with
                                     * KW_FLASH_CAP_ERASE_PAGE */
    uint16_t ms_erase_4k;           /* longest time of a 4 KiB erase command in milliseconds, */
    uint16_t ms_erase_64k;          /* and of a 64 KiB one: as long may another user of the same chip have to wait */
};
/* Bits of kw_flash_info.caps. */
#define KW_FLASH_CAP_ERASE_32K     0x0001u  /* erase command for 32 KiB */
#define KW_FLASH_CAP_ERASE_64K     0x0002u  /* erase command for 64 KiB */
#define KW_FLASH_CAP_ERASE_PAGE    0x0004u  /* erase command for 256 bytes (Puya P25Q) */
#define KW_FLASH_CAP_QUAD          0x0008u  /* the chip has commands on four lines; lines_rd and lines_wr: whether they are used */
#define KW_FLASH_CAP_PROT          0x0010u  /* a range can be write-protected (block protection bits) */
#define KW_FLASH_CAP_PROT_VOLATILE 0x0020u  /* ... also until the next reset or power-off, without wear */
#define KW_FLASH_CAP_UNITS         0x0040u  /* individual locks: 4 KiB units in the first and last 64 KiB, 64 KiB units between */
#define KW_FLASH_CAP_UNITS_ONEWAY  0x0080u  /* ... after a switch that cannot be taken back (Macronix): KW_FLASH_SEAL_UNITS */
#define KW_FLASH_CAP_BOTTOM_ONEWAY 0x0100u  /* a range that starts at 0 needs a switch that cannot be taken back (Macronix):
                                             * KW_FLASH_SEAL_BOTTOM */
#define KW_FLASH_CAP_FAIL_BITS     0x0200u  /* the chip reports a program or erase that failed; the driver asks after each */
#define KW_FLASH_CAP_SEC           0x0400u  /* security registers */
#define KW_FLASH_CAP_SEC_ERASE     0x0800u  /* ... that can be erased (not: the OTP area of Macronix) */
#define KW_FLASH_CAP_SEAL_POWER    0x1000u  /* the status registers can be locked until power-off (GD25Q64H: until a reset of the
                                             * chip) */
#define KW_FLASH_CAP_SEAL_PERM     0x2000u  /* ... and for ever */
#define KW_FLASH_CAP_AMBIGUOUS     0x4000u  /* several parts share this ID and the devicetree names none: what they have in common
                                             * is offered, and no permanent lock */
#define KW_FLASH_CAP_UNKNOWN       0x8000u  /* a chip without an entry: read, program and 4 KiB erase on one line only */
#define KW_FLASH_CAP_SIZE_DOUBT    0x10000u /* the ID of the chip and its own table (SFDP) tell different sizes: `size` is the
                                             * smaller one, the device is read-only, and protection and locks are refused */

/* The write protection in force: 20 bytes. */
struct kw_flash_prot {
    struct kw_flash_range ask;      /* in: a range to ask about; len 0: no question */
    struct kw_flash_range range;    /* out: the range that the block protection bits protect, len 0: none; 0, 0 with
                                     * individual locks */
    uint8_t scheme;                 /* out: KW_FLASH_SCHEME_* */
    uint8_t hit;                    /* out: 1 if at least one byte of `ask` is write-protected now, by either scheme, else 0 */
    uint8_t sr_lock;                /* out: KW_FLASH_SR_* */
    uint8_t sec_locked;             /* out: bit n = 1: security register n is read-only for ever */
};
/* kw_flash_prot.scheme: one range at an end of the chip, or a lock per unit. */
#define KW_FLASH_SCHEME_RANGE      0u
#define KW_FLASH_SCHEME_UNITS      1u
/* kw_flash_prot.sr_lock: who may change the status registers, and with them the protected range. */
#define KW_FLASH_SR_OPEN           0u       /* everybody */
#define KW_FLASH_SR_PIN            1u       /* the pin WP# of the chip decides (never while four lines are enabled) */
#define KW_FLASH_SR_POWER          2u       /* nobody until power-off */
#define KW_FLASH_SR_PERM           3u       /* nobody, for ever */

/* `how` of kw_flash_protect(): exactly one of the first two, and at most one of the others. */
#define KW_FLASH_PROT_VOLATILE     0x01u    /* until the next reset or power-off of the chip; the stored setting returns then */
#define KW_FLASH_PROT_STORED       0x02u    /* kept without power. One or two status writes of 12 to 50 ms, which wear the chip:
                                             * done only if the stored value differs */
#define KW_FLASH_PROT_ADD          0x04u    /* individual locks: protect the units of the range in addition */
#define KW_FLASH_PROT_REMOVE       0x08u    /* individual locks: open the units of the range, leave the others */
#define KW_FLASH_PROT_SCHEME_UNITS 0x10u    /* switch to individual locks; the range is not used. After power-up all units are
                                             * locked */
#define KW_FLASH_PROT_SCHEME_RANGE 0x20u    /* switch back to the block protection bits; the range is not used */

/* `what` of kw_flash_seal(). */
#define KW_FLASH_SEAL_SR_POWER     1u       /* status registers read-only until power-off: the protected range freezes. The
                                             * registers are stored as they are in force, a volatile range included: it is
                                             * there again after the power-off, and can be changed then */
#define KW_FLASH_SEAL_SR_PERM      2u       /* the same FOR EVER */
#define KW_FLASH_SEAL_UNITS        3u       /* KW_FLASH_CAP_UNITS_ONEWAY: individual locks FOR EVER */
#define KW_FLASH_SEAL_BOTTOM       4u       /* KW_FLASH_CAP_BOTTOM_ONEWAY: ranges count from address 0 FOR EVER */
#define KW_FLASH_SEAL_SEC(n)       (0x10u + (n))    /* security register n read-only FOR EVER (one OTP area: n = 0) */
/* `key` of kw_flash_seal(): says that this very lock is meant. */
#define KW_FLASH_SEAL_KEY(what)    (0x5EA1C0DEu ^ ((what) * 0x01010101u))
/* The key that seals although the lock freezes the protection of a boot slot and so ends updates. */
#define KW_FLASH_SEAL_KEY_SLOTS(what) (KW_FLASH_SEAL_KEY(what) ^ 0x00B00700u)

/* `key` of kw_flash_sec_unlock(): says that this very register is meant. Not a secret. */
#define KW_FLASH_SEC_KEY(reg)      (0x5EC0F1A5u ^ ((reg) * 0x01010101u))

/* One command that the class does not know: 16 bytes. The driver works on a copy, so another thread of the caller cannot
 * change a command between its check and its use. */
struct kw_flash_cmd {
    uint8_t  opcode;
    uint8_t  addr_len;              /* address bytes: 0, 3 or 4 */
    uint8_t  dummy;                 /* clocks between address and data */
    uint8_t  flags;                 /* KW_SPI_MEM_* of kw/drivers/spi.h, KW_FLASH_CMD_WREN */
    uint32_t addr;
    void    *data;                  /* read into, or with KW_SPI_MEM_OUT sent from */
    uint32_t len;                   /* bytes of data */
};
#define KW_FLASH_CMD_WREN          0x80u    /* in flags: send write enable first and wait afterwards until the chip is ready, at most
                                             * ms_erase_64k. KW_EPERM on a read-only device */
#define KW_FLASH_SREG_VOLATILE     0x100u   /* in `reg` of kw_flash_sreg(): change the register until the next reset only */

/* Operations of a flash driver. The mandatory ones come first: "mandatory-ops": 3 in classes.json. New operations are
 * appended; none is ever removed, moved or made to depend on an option. Contracts: the functions of the same names below.
 * All: thread or boot. */
struct kw_flash_ops {
    int (*read)(const struct kw_device *dev, uint32_t off, void *buf, uint32_t len);
    int (*geometry)(const struct kw_device *dev, struct kw_storage_geometry *g);
    int (*info)(const struct kw_device *dev, struct kw_flash_info *fi);
    int (*write)(const struct kw_device *dev, uint32_t off, const void *buf, uint32_t len);     /* this and all below: optional */
    int (*erase)(const struct kw_device *dev, uint32_t off, uint32_t len);
    int (*protect)(const struct kw_device *dev, struct kw_flash_range *r, uint32_t how);
    int (*protection)(const struct kw_device *dev, struct kw_flash_prot *p);
    int (*sreg)(const struct kw_device *dev, uint32_t reg, uint32_t mask_val, uint8_t *now);
    int (*seal)(const struct kw_device *dev, uint32_t what, uint32_t key);
    int (*sec_read)(const struct kw_device *dev, uint32_t off, void *buf, uint32_t len);
    int (*sec_write)(const struct kw_device *dev, uint32_t off, const void *buf, uint32_t len);
    int (*sec_erase)(const struct kw_device *dev, uint32_t off, uint32_t len);
    int (*uid)(const struct kw_device *dev, uint8_t *buf, uint32_t len);
    int (*cmd)(const struct kw_device *dev, const struct kw_flash_cmd *c);
    int (*sec_unlock)(const struct kw_device *dev, uint32_t reg, uint32_t key);
};

/* ---- the array ------------------------------------------------------------------------------------ */
/* Reads `len` bytes at the physical address `off` into buf (any alignment) in one chip-select cycle. KW_OK; KW_EINVAL: beyond
 * the end of the chip, len 0, buf NULL or inside the running firmware (kw_guard_dest(), here and below for every read). */
KW_THIN int kw_flash_read(const struct kw_device *dev, uint32_t off, void *buf, uint32_t len);
/* Size and rules for the partition layer: unit 1, count = bytes, erase_units 4096, KW_STORAGE_F_AND_WRITE and, on a
 * read-only device, KW_STORAGE_F_READ_ONLY. KW_OK. */
KW_THIN int kw_flash_geometry(const struct kw_device *dev, struct kw_storage_geometry *g);
/* What this chip is and can do. KW_OK. */
KW_THIN int kw_flash_info(const struct kw_device *dev, struct kw_flash_info *fi);
/* Programs `len` bytes of buf at `off`; any address, any length. Nothing is erased: each bit ends as old AND new. KW_OK;
 * KW_EINVAL as for read; KW_EPROT: a byte of the range is write-protected; nothing was sent for that piece of at most 4 KiB,
 * earlier pieces stay written; KW_EIO: the chip refused the write enable or reported a failure; KW_EPERM: read-only device, or
 * KW_FLASH_CAP_SIZE_DOUBT, or the range meets a boot slot or another partition that is closed for writing (kw_guard_open(),
 * kw/guard.h); nothing was sent. Other partitions do not matter here: every address of the chip can be reached. */
KW_THIN int kw_flash_write(const struct kw_device *dev, uint32_t off, const void *buf, uint32_t len);
/* Erases `len` bytes at `off`, both multiples of kw_flash_info.erase_min, with the largest command that fits at each address.
 * While the chip works the bus is free: other chips and devices on it go on. Another caller for the same chip waits for the
 * command that runs, and comes before the next one; he gives up with KW_ETIMEOUT after ten times the longest time of the chip.
 * A thread that is killed while it sleeps between two looks at the chip leaves nothing locked. One that is killed at another
 * moment takes the lock of the bus with it, as with every mutex (kw_thread_abort()): stop such a thread, do not kill it.
 * Before the scheduler starts the bus is held. Results as kw_flash_write().
 * Both calls ask for the permission again whenever the bus was free: KW_EPERM, KW_EINVAL or KW_EGUARD in the middle of a long range
 * means that the area was closed, another chip was found by a resume or a guard has tripped meanwhile. What was done stays done. */
KW_THIN int kw_flash_erase(const struct kw_device *dev, uint32_t off, uint32_t len);

/* ---- write protection ----------------------------------------------------------------------------- */
/* Makes *r the write-protected range; len 0 opens everything. how: KW_FLASH_PROT_*.
 *   KW_OK        exactly *r is protected, read back from the chip
 *   KW_ERANGE    the chip cannot protect exactly *r. Nothing was written, and *r now holds the smallest range it can protect
 *                that contains the wanted one
 *   KW_EINVAL    beyond the end of the chip, `how` malformed, or r NULL without a change of the scheme
 *   KW_ENOTSUP   no protection, no volatile form, STORED for individual locks, ADD or REMOVE without them, no such scheme
 *   KW_EPROT     the status registers are locked
 *   KW_EIO       two reads of the registers differ, the read-back shows something else, the chip did not take the write
 *                enable, or a bit that can be set once only reads other than the driver remembers. What is in force is not
 *                known: call again, with the same range or another one. Until a call succeeds the data of some chips
 *                go over one line only (kw_flash_info.lines_rd)
 *   KW_EPERM     possible only after kw_flash_seal() (individual locks, or a range from address 0, of Macronix), or
 *                KW_FLASH_CAP_SIZE_DOUBT; *r unchanged
 * With individual locks every range on the grid of the units is exact. The setting belongs to the chip, not to the caller:
 * there is one range for all users, and while it is open it is open for all. Allowed on a read-only device. A resume starts
 * the chip anew: then the stored setting and kw,protect-at-start are in force, not an earlier volatile one. */
KW_THIN int kw_flash_protect(const struct kw_device *dev, struct kw_flash_range *r, uint32_t how);
/* Reads the protection back from the chip, never from memory, and answers the question in p->ask. KW_OK; KW_EINVAL: p NULL, or
 * p->ask beyond the end of the chip; KW_ENOTSUP: also with KW_FLASH_CAP_SIZE_DOUBT, the ranges count from the true size. */
KW_THIN int kw_flash_protection(const struct kw_device *dev, struct kw_flash_prot *p);
/* A status register of the chip, for what the class does not cover, such as the drive strength.
 *   reg        1: read by 05h; 2: by 35h (Macronix: the configuration register, 15h); 3: the third one of the maker (15h; MX25R:
 *              the second byte of 15h). Or-ed KW_FLASH_SREG_VOLATILE: the change is lost at the next reset
 *   mask_val   (mask << 8) | value. mask 0: only read; else change the bits of the mask and read back
 *   now        receives the value at the end
 * KW_OK; KW_EINVAL: no such number, value bits outside the mask, now NULL; KW_EPERM: the mask holds a bit that only the other
 * calls may change or on which the commands of the driver depend (lock bits, quad enable, scheme, dummy clocks, page size,
 * reserved bits), or any change with KW_FLASH_CAP_SIZE_DOUBT; KW_ENOTSUP: no such register or no volatile form; KW_EPROT: locked; KW_EIO: the read-back differs, or a bit
 * that can be set once only reads other than the driver remembers. */
KW_THIN int kw_flash_sreg(const struct kw_device *dev, uint32_t reg, uint32_t mask_val, uint8_t *now);
/* Sets a lock that a program cannot take back: the only way to one. what: KW_FLASH_SEAL_*, key: KW_FLASH_SEAL_KEY(what).
 *   KW_OK        done and read back, or it was so already (then nothing was written)
 *   KW_EINVAL    wrong key or unknown `what`; nothing was sent
 *   KW_EPERM     the lock would freeze the protection of a boot slot (KW_FLASH_SEAL_KEY_SLOTS(what) says that this is meant),
 *                or it is a permanent one and the board does not allow it (kw,permanent-locks), the chip is not known exactly
 *                (KW_FLASH_CAP_AMBIGUOUS, KW_FLASH_CAP_SIZE_DOUBT) or the device is read-only, or the status registers would be locked with another
 *                range in force than that of kw,protect-at-start, which the next start could not set any more
 *   KW_ENOTSUP   the chip has no such lock
 *   KW_EPROT     the status registers are locked by something else
 *   KW_EIO       the bit did not set, or could not be read back: calling again is harmless
 * KW_FLASH_SEAL_SR_PERM: GigaDevice and Puya sell it "on special order"; whether another part obeys the bits is not stated. */
KW_THIN int kw_flash_seal(const struct kw_device *dev, uint32_t what, uint32_t key);

/* ---- security registers and unique ID ------------------------------------------------------------- */
/* The security registers are one area of sec_count * sec_size bytes: register n is [n * sec_size, (n + 1) * sec_size).
 * Reads any part of the area. KW_OK; KW_EINVAL: beyond the area, len 0, buf NULL. */
KW_THIN int kw_flash_sec_read(const struct kw_device *dev, uint32_t off, void *buf, uint32_t len);
/* The security registers are closed for writing. This opens register `reg` for the next call: that one may be a
 * kw_flash_sec_write() or a kw_flash_sec_erase() of this register. Any call of this device by any thread uses the permission up,
 * whatever comes of it, but for kw_flash_info() and kw_flash_geometry(): nothing stays open by mistake.
 *
 *     r = kw_flash_sec_unlock(dev, 1, KW_FLASH_SEC_KEY(1));
 *     if (r == KW_OK)
 *         r = kw_flash_sec_write(dev, fi.sec_size, buf, len);
 *
 * KW_OK; KW_EINVAL: wrong key; KW_ENOTSUP: no such register; KW_EPERM: read-only device. */
KW_THIN int kw_flash_sec_unlock(const struct kw_device *dev, uint32_t reg, uint32_t key);
/* Programs a part of one register; each bit ends as old AND new. KW_OK; KW_EINVAL as above; KW_EPERM: the call before this one was
 * not the kw_flash_sec_unlock() of this register (another thread that uses the chip can come between them: repeat both), the range
 * is in more than one register, or read-only device; KW_EPROT: the register is locked for ever; KW_EIO. Behind the first three
 * nothing was sent. */
KW_THIN int kw_flash_sec_write(const struct kw_device *dev, uint32_t off, const void *buf, uint32_t len);
/* Erases one register: off is a multiple of sec_size, len is sec_size. Results as kw_flash_sec_write(). */
KW_THIN int kw_flash_sec_erase(const struct kw_device *dev, uint32_t off, uint32_t len);
/* Reads the unique ID of the chip: uid_len bytes into buf, which has room for `len`. KW_OK; KW_EINVAL: len < uid_len, buf NULL;
 * KW_ENOTSUP: the chip has none (Macronix). */
KW_THIN int kw_flash_uid(const struct kw_device *dev, uint8_t *buf, uint32_t len);
/* Sends one command of this chip that the class does not know, between two complete operations of others. KW_OK; KW_EINVAL: c
 * NULL, data NULL with len != 0, address or address + len beyond the end of the chip, a program or erase command with another
 * number of address bytes than the chip takes or with its address on other lines, or an address on two or four lines in a command that the
 * driver does not know and that may change something; KW_EPERM: the board does not list the
 * opcode in kw,user-opcodes, it is one that the driver never passes on (it would change a mode, a lock, the protection or a
 * security register, erase the whole chip, or be a write enable), a program or erase command or KW_FLASH_CMD_WREN on a read-only
 * device, or a command that may change the array and whose 64 KiB block holds a part of an area that is closed for writing
 * (kw/guard.h); KW_EGUARD: a command that may change something, behind a trip. "May change something": a program or erase command,
 * KW_FLASH_CMD_WREN, data to the chip, or no data. An opcode that the driver does not know is judged by `addr` alone: list none
 * that takes its address in another form. */
KW_THIN int kw_flash_cmd(const struct kw_device *dev, const struct kw_flash_cmd *c);

#ifndef KW_MODULE_BUILD
/* Built-in code: one jump through the table of the device. */
KW_THIN int kw_flash_read(const struct kw_device *dev, uint32_t off, void *buf, uint32_t len)
{
    return KW_API(dev, struct kw_flash_ops)->read(dev, off, buf, len);
}
KW_THIN int kw_flash_geometry(const struct kw_device *dev, struct kw_storage_geometry *g)
{
    return KW_API(dev, struct kw_flash_ops)->geometry(dev, g);
}
KW_THIN int kw_flash_info(const struct kw_device *dev, struct kw_flash_info *fi)
{
    return KW_API(dev, struct kw_flash_ops)->info(dev, fi);
}
KW_THIN int kw_flash_write(const struct kw_device *dev, uint32_t off, const void *buf, uint32_t len)
{
    const struct kw_flash_ops *ops = KW_API(dev, struct kw_flash_ops);

    return ops->write != NULL ? ops->write(dev, off, buf, len) : KW_ENOTSUP;
}
KW_THIN int kw_flash_erase(const struct kw_device *dev, uint32_t off, uint32_t len)
{
    const struct kw_flash_ops *ops = KW_API(dev, struct kw_flash_ops);

    return ops->erase != NULL ? ops->erase(dev, off, len) : KW_ENOTSUP;
}
KW_THIN int kw_flash_protect(const struct kw_device *dev, struct kw_flash_range *r, uint32_t how)
{
    const struct kw_flash_ops *ops = KW_API(dev, struct kw_flash_ops);

    return ops->protect != NULL ? ops->protect(dev, r, how) : KW_ENOTSUP;
}
KW_THIN int kw_flash_protection(const struct kw_device *dev, struct kw_flash_prot *p)
{
    const struct kw_flash_ops *ops = KW_API(dev, struct kw_flash_ops);

    return ops->protection != NULL ? ops->protection(dev, p) : KW_ENOTSUP;
}
KW_THIN int kw_flash_sreg(const struct kw_device *dev, uint32_t reg, uint32_t mask_val, uint8_t *now)
{
    const struct kw_flash_ops *ops = KW_API(dev, struct kw_flash_ops);

    return ops->sreg != NULL ? ops->sreg(dev, reg, mask_val, now) : KW_ENOTSUP;
}
KW_THIN int kw_flash_seal(const struct kw_device *dev, uint32_t what, uint32_t key)
{
    const struct kw_flash_ops *ops = KW_API(dev, struct kw_flash_ops);

    return ops->seal != NULL ? ops->seal(dev, what, key) : KW_ENOTSUP;
}
KW_THIN int kw_flash_sec_read(const struct kw_device *dev, uint32_t off, void *buf, uint32_t len)
{
    const struct kw_flash_ops *ops = KW_API(dev, struct kw_flash_ops);

    return ops->sec_read != NULL ? ops->sec_read(dev, off, buf, len) : KW_ENOTSUP;
}
KW_THIN int kw_flash_sec_write(const struct kw_device *dev, uint32_t off, const void *buf, uint32_t len)
{
    const struct kw_flash_ops *ops = KW_API(dev, struct kw_flash_ops);

    return ops->sec_write != NULL ? ops->sec_write(dev, off, buf, len) : KW_ENOTSUP;
}
KW_THIN int kw_flash_sec_erase(const struct kw_device *dev, uint32_t off, uint32_t len)
{
    const struct kw_flash_ops *ops = KW_API(dev, struct kw_flash_ops);

    return ops->sec_erase != NULL ? ops->sec_erase(dev, off, len) : KW_ENOTSUP;
}
KW_THIN int kw_flash_sec_unlock(const struct kw_device *dev, uint32_t reg, uint32_t key)
{
    const struct kw_flash_ops *ops = KW_API(dev, struct kw_flash_ops);

    return ops->sec_unlock != NULL ? ops->sec_unlock(dev, reg, key) : KW_ENOTSUP;
}
KW_THIN int kw_flash_uid(const struct kw_device *dev, uint8_t *buf, uint32_t len)
{
    const struct kw_flash_ops *ops = KW_API(dev, struct kw_flash_ops);

    return ops->uid != NULL ? ops->uid(dev, buf, len) : KW_ENOTSUP;
}
KW_THIN int kw_flash_cmd(const struct kw_device *dev, const struct kw_flash_cmd *c)
{
    const struct kw_flash_ops *ops = KW_API(dev, struct kw_flash_ops);

    return ops->cmd != NULL ? ops->cmd(dev, c) : KW_ENOTSUP;
}
#endif

#if KW_CFG_DRIVER_MODULES
/* What a loadable flash driver calls instead of kw_driver_register(): same arguments, results and context. */
int kw_flash_driver_register(const struct kw_driver *drv, uint32_t compat);
#endif

#endif /* KW_DRIVERS_FLASH_H */
