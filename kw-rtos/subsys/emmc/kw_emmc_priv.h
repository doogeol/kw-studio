/* Private to subsys/emmc: numbers of the eMMC standard (JESD84-B51), time limits, and what the sources share. */
#ifndef KW_EMMC_PRIV_H
#define KW_EMMC_PRIV_H

#include <kw/emmc.h>
#include <kw/guard.h>
#include "mmc/mmc_owner.h"

/* Commands. */
#define EMMC_GO_IDLE        0u
#define EMMC_SEND_OP_COND   1u
#define EMMC_ALL_SEND_CID   2u
#define EMMC_SET_RCA        3u
#define EMMC_SLEEP          5u
#define EMMC_SWITCH         6u
#define EMMC_SELECT         7u
#define EMMC_SEND_EXT_CSD   8u
#define EMMC_SEND_CSD       9u
#define EMMC_STOP           12u
#define EMMC_SEND_STATUS    13u
#define EMMC_READ_ONE       17u
#define EMMC_READ_MANY      18u
#define EMMC_BLOCK_COUNT    23u
#define EMMC_WRITE_ONE      24u
#define EMMC_WRITE_MANY     25u
#define EMMC_ERASE_FIRST    35u
#define EMMC_ERASE_LAST     36u
#define EMMC_ERASE          38u             /* its argument is KW_EMMC_ERASE_* */
#define EMMC_RCA_ARG        0x00010000u     /* the host gives the address, always 1 */
#define EMMC_OCR_ARG        0x40FF8080u     /* CMD1: all voltages, and the host knows sector addresses */
#define EMMC_SLEEP_BIT      0x00008000u     /* CMD5: go to sleep */
#define EMMC_RELIABLE_BIT   0x80000000u     /* CMD23: a reliable write follows */

/* Bytes of EXT_CSD. Written with CMD6 are only those marked W, all of them volatile: CMD0 or a loss of power takes them
 * back. There is no function that writes a byte given by a caller, so a byte that can be programmed only once is out of
 * reach; and the door in drivers/mmc/mmc_core.c has a list of its own of the commands, bytes and values that it lets through: what
 * is new here needs a row there. */
#define EXT_FLUSH_CACHE     32u     /* W */
#define EXT_CACHE_CTRL      33u     /* W */
#define EXT_POWER_OFF       34u     /* W */
#define EXT_DATA_SECTOR     61u
#define EXT_RST_N           162u
#define EXT_WR_REL_PARAM    166u
#define EXT_BOOT_WP         173u    /* W, bit 0 only; goes with the power or RST_n, not with CMD0 */
#define EXT_ERASE_GROUP     175u    /* W */
#define EXT_PARTITION       179u    /* bits 2:0 only, see emmc_area_set() */
#define EXT_BUS_WIDTH       183u    /* W, reads as 0 */
#define EXT_HS_TIMING       185u    /* W */
#define EXT_POWER_CLASS     187u    /* W */
#define EXT_REV             192u
#define EXT_DEVICE_TYPE     196u
#define EXT_PART_SWITCH     199u
#define EXT_PWR_CL          200u    /* 200, 201: at 1.95 V, 52 and 26 MHz; 202, 203: at 3.6 V */
#define EXT_SEC_COUNT       212u
#define EXT_SLEEP_NOTIFY    216u
#define EXT_BOOT_MULT       226u
#define EXT_SEC_FEATURE     231u
#define EXT_TRIM_MULT       232u
#define EXT_CMD6_TIME       248u
#define EXT_CACHE_SIZE      249u

/* Device status, the response R1. */
#define ST_STATE(st)        (((st) >> 9) & 15u)
#define ST_TRAN             4u
#define ST_DATA             5u
#define ST_RCV              6u
#define ST_READY            0x00000100u     /* READY_FOR_DATA */
#define ST_ADDRESS          0xC0000000u     /* out of range, misaligned */
#define ST_WRITE_PROTECT    0x04008000u     /* bit 15: an erase has left out protected blocks */
#define ST_COM_CRC          0x00800000u     /* the command before was damaged on its way and not executed */
#define ST_UNREADABLE       0x00380000u     /* CARD_ECC_FAILED, CC_ERROR, ERROR: a read that ended without data was the fault of the block */
#define ST_ERRORS           0xFDF90080u     /* every error bit but 15, which is above, and 13: an erase sequence was given up */

#define ST_SWITCH_ERROR     0x00000080u     /* one of them: the CMD6 before was refused */

/* Time limits in milliseconds, constants because the device states the others in EXT_CSD. */
#define EMMC_RAMP_MS        50u             /* no answer to CMD1 at all: the supply may rise for 35 ms */
#define EMMC_READY_MS       1000u           /* the device answers and is not ready */
#define EMMC_CMD6_MS        2600u           /* before EXT_CSD is known */
#define EMMC_CMD6_MIN_MS    500u            /* what a device states is taken as at least this */
#define EMMC_FLUSH_MS       30000u
#define EMMC_SLEEP_MS       1000u           /* S_A_TIMEOUT is at most 0.84 s */
#define EMMC_BUSY_MAX_MS    60000u          /* no wait for the device is longer, but for an erase */
#define EMMC_ERASE_UNIT_MS  300u            /* TRIM_MULT counts these; the longest limit is 2 x 255 of them */
/* A limit in ticks is computed in 32 bits: at most 153,000 ms. */
_Static_assert(KW_CFG_TICK_HZ <= 10000, "an eMMC needs KW_CFG_TICK_HZ of at most 10000");

#define EMMC_ERASE_BLOCKS   1024u           /* most blocks of one erase sequence: 512 KiB */
#define EMMC_BYTE_BLOCKS    0x800000u       /* 32 bits of byte address reach no further, whatever size is stored */
#define EMMC_BLOCK_SHIFT    9u              /* kw_emmc_card.shift of a device with byte addresses: blocks of 512 bytes */
#define EMMC_AREA_UNSURE    0xFFu           /* kw_emmc_card.area */

/* What a call does. The first three: kw_emmc_transfer(). */
#define EMMC_OP_READ        0u
#define EMMC_OP_WRITE       1u
#define EMMC_OP_WRITE_REL   2u              /* with the reliable-write request */
#define EMMC_OP_ERASE       3u              /* no buffer */

static inline struct kw_emmc_card *emmc_card(const struct kw_device *dev)
{
    return &((struct kw_mmc_host *)dev->data)->card;
}

/* The start of every call of a user: asks for the arguments and the state of the device, takes the lock and makes the checks of
 * kw_emmc_enter(). op: EMMC_OP_*; all but READ are refused after a guard has tripped (KW_EGUARD), and
 * where nobody has opened the area for writing (KW_EPERM, kw_guard_write()). buf: count blocks, or for an erase
 * anything but NULL. KW_OK: the caller owns the lock and the card is ready. Otherwise nobody does. */
int kw_emmc_begin(const struct kw_device *dev, uint32_t area, uint32_t block, const void *buf, uint32_t count, uint32_t op);

/* May this be done with count blocks now? KW_OK, always for a read; KW_EGUARD: a guard has tripped; KW_EPERM: a part of it is closed
 * for writing. Asked behind the lock, for which the caller may have waited, and again between two pieces. */
int kw_emmc_may(const struct kw_device *dev, uint32_t area, uint32_t block, uint32_t count, uint32_t op);

/* All functions below: thread, with the lock of the host held. Those that send a command return the result of the host, or
 * what the status of the device says: KW_EPERM, KW_EINVAL or KW_EIO.
 *
 * What holds whenever the lock is free and the card state is READY: the device is in transfer state and not busy, with the
 * modes that struct kw_emmc_card names and the user area selected. In every other state the next command is CMD0. */

/* The checks behind the lock: device ready, card in use, [block, block + count) inside the area. Sets a stale card up again. */
int kw_emmc_enter(const struct kw_device *dev, uint32_t area, uint32_t block, uint32_t count);
/* The issue check, on its own copy of the size: [block, block + count), count not 0, lies in the area and within the reach of the
 * addresses of the device. KW_EGUARD: it does not, or the copy is damaged. Once for a whole request before its first command, so that
 * none stops half-way, and by kw_emmc_issue() for every piece. */
int kw_emmc_guard(const struct kw_device *dev, uint32_t area, uint32_t block, uint32_t count);
/* The last thing before a command with an address: kw_emmc_guard(), and `area` is the one that is selected now, and count is at most
 * `most`. KW_OK: *arg is what the command says for `block`. KW_EGUARD: nothing may be sent. */
int kw_emmc_issue(const struct kw_device *dev, uint32_t area, uint32_t block, uint32_t count, uint32_t most, uint32_t *arg);
/* r, the answer of the device to a range that kw_emmc_issue() has accepted. KW_EINVAL means that what is known of its size is
 * wrong: it is recorded as a trip. */
int kw_emmc_judged(int r, uint32_t block, uint32_t count);
/* One command without data. resp: NULL, or gets the 32 bits of the response, 0 if there is none. */
int kw_emmc_cmd(const struct kw_device *dev, uint32_t opcode, uint32_t arg, uint32_t flags, uint32_t *resp);
/* KW_OK, or the error that a device status names. */
int kw_emmc_status_error(uint32_t st);
/* Asks for the status: KW_OK if it names no error and the device is in transfer state, ready for data. */
int kw_emmc_check(const struct kw_device *dev);
/* Waits until the device lets DAT0 go. KW_ETIMEOUT: not before limit_ms, at most 4 ticks after it. */
int kw_emmc_wait_busy(const struct kw_device *dev, uint32_t limit_ms);
/* After a failed command: the device back in transfer state, its latched errors dropped. */
int kw_emmc_recover(const struct kw_device *dev);
/* kw_emmc_recover() for a caller that ends here: a device that does not come back makes the card stale. */
void kw_emmc_settle(const struct kw_device *dev);
/* Behind an attempt that failed: 1: the caller tries once more. *left is KW_CFG_EMMC_RETRIES at first: so many repeats, then the
 * device from CMD0 and one more, for which *left is EMMC_RENEWED. 0: that was the last one, and the card is stale or failed. */
#define EMMC_RENEWED 0xFFFFFFFFu
int kw_emmc_again(const struct kw_device *dev, uint32_t *left);
/* Selects a boot area, or returns with the user area selected and the error. */
int kw_emmc_area_begin(const struct kw_device *dev, uint32_t area);
/* Selects the user area again. r: result of the work in between, returned unless it is KW_OK and this fails. */
int kw_emmc_area_end(const struct kw_device *dev, int r);
/* Moves count (not 0) blocks between buf and a range that kw_emmc_enter() has accepted. op: EMMC_OP_*. */
int kw_emmc_transfer(const struct kw_device *dev, uint32_t area, uint32_t block, void *buf, uint32_t count, uint32_t op);
/* Reads the 512 bytes of EXT_CSD. */
int kw_emmc_read_ext_csd(const struct kw_device *dev, void *buf);
/* Everything that was acknowledged is on the medium. KW_EIO also once after a loss. */
#if KW_CFG_EMMC_CACHE
int kw_emmc_flush(const struct kw_device *dev);
#else
static inline int kw_emmc_flush(const struct kw_device *dev) { (void)dev; return KW_OK; }
#endif

#endif /* KW_EMMC_PRIV_H */
