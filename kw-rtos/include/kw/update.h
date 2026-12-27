/* kw-rtos: firmware update in the field. Component boot, KW_CFG_UPDATE=1.
 *
 * A board has two slots for the firmware (3 and 4) and two for its loader, the BL1 (1 and 2): partitions of the devicetree with
 * the number kw,index, all on one storage device, at the places that the boot contract fixes; the compiler checks that. The
 * updater writes an image file (IMAGE.img, scripts/kwimg.py) into the slot that the system does not run from. The way of an
 * update, every step a call of the application:
 *
 *     kw_update_init()                          at every start, once the storage device is ready
 *     kw_update_begin(), _write()..., _finish()     the image lies in the other slot, marked for one trial
 *     kw_update_trial(slot, seconds)            right behind it: resets; the new image is started on trial, under a watchdog
 *     kw_update_init(), kw_update_result()      in the new image: KW_UPD_R_TRIAL; now it tests itself
 *     kw_update_confirm()                       it is accepted. Without this every later reset starts the old image, whose
 *                                               kw_update_result() is KW_UPD_R_RETURNED
 *
 * Behind a BL1 an installed firmware is armed: the next reset of any cause starts it on trial, also without kw_update_trial(), and
 * then without its seconds. So call kw_update_trial() at once, or take the installation back with kw_update_revoke(). A BL1, and a
 * firmware that the ROM loads, starts through kw_update_trial() only, as long as the pair has a confirmed image.
 *
 * "Once" below is the number of trial starts of a common BL1. One that was built for N > 1 of them starts the image N times before
 * the old one comes back, the later times without the seconds of kw_update_trial().
 *
 * A device whose firmware carries no confirm word from the factory starts it as KW_UPD_R_LAST_RESORT. That firmware confirms
 * itself in the same way: until it has, updates are refused, and there is nothing to come back to.
 *
 * Confirm first, then start what feeds a watchdog: one that runs in a trial start is the deadline of the trial.
 * The power may fail at any point: the running slot is never written, but for its confirm word.
 *
 * The slots are closed for writing (KW_PART_GUARDED, kw/guard.h). Every call below that writes opens the one slot that it has
 * chosen and closes it before it returns, also with an error. Nobody else has to open one; who does finds all four closed behind
 * a call of the updater.
 *
 * Write protection of a flash chip is never changed here. An application that protects the slots opens the range
 * (kw_flash_protect() with KW_FLASH_PROT_VOLATILE) before kw_update_begin(), kw_update_trial(), kw_update_revoke() and, after
 * the restart, before kw_update_init() and kw_update_confirm(), and closes it afterwards.
 *
 * Context of all functions, where nothing else is said: thread. They block for as long as the storage device needs: erasing a
 * slot of a NOR flash takes seconds. Calls of several threads wait for each other. Results that every call may give besides its
 * own: KW_ENODEV if kw_update_init() has not returned KW_OK yet, if the board does not have the slot, or if the storage device is
 * not ready; and any other error of the storage device, unchanged. */
#ifndef KW_UPDATE_H
#define KW_UPDATE_H

#include <stdint.h>
#include <kw/kw_config.h>
#include <kw/kw_err.h>
#include <kw/partition.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Types of an image, as in its header. */
#define KW_UPDATE_BL1      1u
#define KW_UPDATE_FIRMWARE 2u

/* kw_update_slot.state: what a slot holds. */
enum kw_update_state {
    KW_UPD_EMPTY,       /* the first block is all 0x00 or all 0xFF */
    KW_UPD_INVALID,     /* no loader of this device would start it: see reject */
    KW_UPD_NEW,         /* usable, without a mark: a tool has placed it, or nothing can try it (kw_update_finish()). Nothing starts
                         * it by itself while the pair has a confirmed image. Without one the next reset starts the highest version,
                         * this one too, as last resort */
    KW_UPD_PENDING,     /* marked for a trial, and none is recorded yet: what kw_update_finish() leaves. A BL1 tries a firmware in
                         * this state at the next reset */
    KW_UPD_TRIED,       /* a trial has started and has not ended with a confirmation. It gets no other one: install it again */
    KW_UPD_CONFIRMED    /* ran and was accepted */
};

/* One slot as it is on the medium: 24 bytes. */
struct kw_update_slot {
    uint8_t  slot;          /* 1 to 4 */
    uint8_t  type;          /* KW_UPDATE_*, from the header; 0: no intact header */
    uint8_t  state;         /* enum kw_update_state */
    uint8_t  reject;        /* KW_UPD_INVALID: which check failed, a code of the boot contract, 2.3 (0x10: the header cannot be read;
                             * 0x11 to 0x1B: what it says). KW_UPD_NEW with 0x10: the state record cannot be read, so nobody knows
                             * whether the image was confirmed or has had its trial. Else 0 */
    uint8_t  running;       /* 1: this start came from the slot */
    uint8_t  tried;         /* trial starts that were recorded, 0 to 4 */
    uint8_t  pad[2];
    uint32_t version;       /* the four below: from the header, 0 without an intact one */
    uint32_t payload_size;  /* bytes */
    uint32_t hdr_crc;       /* tells two images of the same version apart */
    uint32_t rollback;      /* anti-rollback level */
};

/* What this start was. */
enum kw_update_result {
    KW_UPD_R_NONE,          /* a start like any other */
    KW_UPD_R_TRIAL,         /* the first start of a new firmware or a new BL1: test, then kw_update_confirm(). Behind a BL1 also
                             * without a call of kw_update_trial(): a reset came behind kw_update_finish() */
    KW_UPD_R_LAST_RESORT,   /* a running image is not confirmed and was started because there is no confirmed one: as above */
    KW_UPD_R_RETURNED       /* kw_update_trial() was called before the last reset, and the new image did not start or did not
                             * confirm itself. Its slot is KW_UPD_TRIED now (KW_UPD_INVALID with tried > 0, if this
                             * firmware would refuse an image that a loader has tried). Not reported without such a slot:
                             * then the reset came just behind the confirm word. A trial that a BL1 began by itself, or one
                             * that ended with a loss of power, shows in the state of its slot only */
};

/* Flags of kw_update_begin(). */
#define KW_UPDATE_F_DOWNGRADE 0x01u     /* accept a version that is not above the running one. The confirmation of that image
                                         * destroys the header of the other one if that would win at the next reset */
#define KW_UPDATE_F_FORCE     0x02u     /* write although the running slot is not confirmed; never into the last confirmed slot
                                         * of a pair. DANGER: without a confirmed image in the pair there is no way back. The next
                                         * reset, whatever its cause, starts the new image without a watchdog (the ROM: if its
                                         * version is the higher one), and every reset after a trial that failed starts the higher
                                         * version again. Where the running image works, call kw_update_confirm() instead */
#define KW_UPDATE_F_CONFIRMED 0x04u     /* the image is confirmed in advance, without a trial and without a way back: for a chip
                                         * with KW_CFG_BOOT_NO_RETAINED_RAM=1 and an image that the ROM loads (a BL1; a firmware
                                         * when no BL1 runs). Not together with KW_UPDATE_F_DOWNGRADE */

/* One update at work: 660 bytes, supplied by the caller (static, not on a small stack), valid from kw_update_begin() to the end
 * of the update. */
struct kw_update {
    const struct kw_partition *part;    /* private, like all that carries no remark */
    uint32_t pos;                       /* read only: bytes of the image file that were taken */
    uint32_t total;                     /* read only: bytes of the image file, 0 until the first 512 are there */
    uint32_t flags;
    uint8_t  slot;                      /* read only: the slot that is written */
    uint8_t  type;
    uint8_t  reject;                    /* read only: after KW_ENOEXEC of kw_update_write() the check that failed, as in struct
                                         * kw_update_slot */
    uint8_t  pad;
    uint8_t  head[128];                 /* the header, held back until kw_update_finish() */
    uint8_t  buf[512];                  /* the block of the file that is being collected */
};

/* Looks at how the system was started. If a trial came back, its slot is marked (KW_UPD_TRIED), so nobody repeats it by
 * mistake. Call it at every start, before all other functions and after the storage device has become ready. As long as it
 * has not returned KW_OK, nothing is remembered and it may be called again.
 *   KW_OK
 *   KW_ENODEV  no valid information block (kw_boot_info()); or it names a medium that this updater does not know (another value
 *              than KW_BOOT_MEDIUM_*) or a slot that its pair does not have, so no slot could be protected; or the storage
 *              device is not ready
 *   KW_EPROT   the slot of the trial that came back is write-protected and cannot be marked
 *   KW_EIO */
int kw_update_init(void);

/* Reads the state of slot 1 to 4 from the medium into *out. A slot that cannot be read (KW_EIO of the device) is no error: it has
 * reject 0x10, and is KW_UPD_INVALID if that is the header, KW_UPD_NEW if it is the state record behind a good header.
 *   KW_OK
 *   KW_EINVAL  no such number, or out NULL */
int kw_update_slot(uint32_t slot, struct kw_update_slot *out);

/* What this start was: KW_UPD_R_*. KW_UPD_R_NONE before kw_update_init() has returned KW_OK. Any context. */
enum kw_update_result kw_update_result(void);

/* Prepares writing an image of `type` (KW_UPDATE_*) into the slot of its pair that the system does not run from. If it runs
 * from none, because it was started by stream or from another medium: into the slot that is not confirmed, else into the one with
 * the lower version. A slot that cannot be read counts as confirmed. Nothing on the medium changes yet. flags: KW_UPDATE_F_*.
 *   KW_OK      *u is the open update; there is one at a time
 *   KW_EINVAL  unknown type or flag; or the erase block of the flash does not divide 4096
 *   KW_EPERM   the running slot is not confirmed (without KW_UPDATE_F_FORCE); the target is the last confirmed slot of its pair;
 *              the partition or its device is read-only; or KW_UPDATE_F_CONFIRMED is not allowed here
 *   KW_EBUSY   an update is open already (see kw_update_abort(NULL) if its holder is gone), or a slot of the other pair waits for
 *              its trial (KW_UPD_PENDING), which begins with its kw_update_finish(), or runs on trial: try, confirm or revoke
 *              that one first
 *   KW_EPROT   a byte of the slot is write-protected in the flash chip
 *   KW_EIO     the target cannot be read and may hold the last confirmed image of its pair */
int kw_update_begin(struct kw_update *u, uint32_t type, uint32_t flags);

/* Takes the next `len` bytes of the image file, in pieces of any size. With byte 512 the header is checked: everything that a
 * loader of this device would refuse is refused here. An error up to this point leaves the slot as it was. Then the old header is
 * destroyed and, on a NOR flash, the slot is erased as far as the image reaches: that one call takes seconds. Every later error
 * leaves a slot without a header. Any error ends the update.
 *   KW_OK
 *   KW_ENOEXEC   the header is not good for this device, or is of another type than kw_update_begin() was told: u->reject. Code
 *                0x13 also for a header CRC with which an erased state record would read as "confirmed", "trial" or "tried"
 *                (contract 2.5; scripts/kwimg.py makes none)
 *   KW_ENOSPC    the image is larger than the slot
 *   KW_EVERSION  the version is not above the running one of its pair (without KW_UPDATE_F_DOWNGRADE); the anti-rollback level is
 *                too low; a firmware needs a higher BL1 than one of the BL1 slots holds (kw_update_mirror_bl1()); or a BL1 is
 *                lower than a firmware in the slots needs it
 *   KW_EINVAL    more bytes than the header has announced; or *u is not the open update
 *   KW_EPROT, KW_EIO */
int kw_update_write(struct kw_update *u, const void *data, uint32_t len);

/* The file is complete: reads the payload back, compares its CRC, writes the mark for a trial and, last of all, the header. So
 * the power may fail at any point, and no image without its mark is left. The slot is KW_UPD_PENDING then, with
 * KW_UPDATE_F_CONFIRMED it is KW_UPD_CONFIRMED. KW_UPD_NEW, without a mark, only if nothing can try the image: with
 * KW_CFG_BOOT_NO_RETAINED_RAM=1 one that the ROM loads. Behind a BL1 the next reset starts a firmware on trial, see above. If no
 * image of the pair is confirmed (KW_UPDATE_F_FORCE), the ROM may start it without kw_update_trial(), too. In any case the update is
 * over; after an error the slot has no header, or the one it had if fewer than 512 bytes were taken.
 *   KW_OK
 *   KW_EINVAL  bytes are missing; or *u is not the open update
 *   KW_EIO     what the medium holds is not what the header says */
int kw_update_finish(struct kw_update *u);

/* Gives up the open update. The slot has no header then, or the one it had if fewer than 512 bytes were taken. Without effect if
 * *u is not the open update. u NULL: gives up the open update whoever holds it. For an application whose policy ends threads
 * (KW_RECOVER_KILL): the thread that held the update is gone, and nobody else has its pointer. A holder that is still alive gets
 * KW_EINVAL from its next call. */
void kw_update_abort(struct kw_update *u);

/* Asks for one start of the image in `slot` and resets. An installed image has its mark already, and nothing is written to the
 * medium; one in the state KW_UPD_NEW gets it here. wdt_s: seconds of the watchdog that the loader starts with it, where the
 * chip has one, 0 to 255; 0: none. They must cover the way to kw_update_confirm(). They are lost with the power: if it fails
 * between the state on the medium and the reset, a BL1 tries the image at the next start without that watchdog, and an image that
 * hangs then stands until the power is switched off and on. Returns only with an error:
 *   KW_EINVAL  slot outside 1 to 4, wdt_s above 255
 *   KW_ENOENT  no usable image in the slot
 *   KW_EPERM   the system runs from the slot; its image is confirmed or has had its trial (install it again); or the ROM loads it and
 *              the chip cannot keep the request over a reset (KW_CFG_BOOT_NO_RETAINED_RAM); or the partition is read-only
 *   KW_EBUSY   another slot waits for its trial or runs on trial (confirm, revoke or try that one first), or an update is open
 *   KW_EPROT   the first 4 KiB of the slot are write-protected
 *   KW_EIO     the mark could not be written; or the state record of the slot cannot be read: the image may have had its trial, install
 *              it again */
int kw_update_trial(uint32_t slot, uint32_t wdt_s);

/* Accepts what runs, the BL1 first, then the firmware, as far as they were started from the slots of this board. Ends the state
 * kw_boot_trial_pending(), raises the anti-rollback floors (KW_CFG_BOOT_ROLLBACK), and destroys the header of the other slot of a
 * pair if its image is confirmed and would win over the one just accepted; not in a start that found the running image confirmed.
 * A state record that a power cut has left unreadable is written anew. It may be repeated; what is done is not written again.
 *   KW_OK      also if nothing was left to do
 *   KW_EPERM   the BL1 is not confirmed and its partition is read-only. The firmware is confirmed all the same
 *   KW_EPROT   the first 4 KiB of a running slot that is to be confirmed are write-protected: nothing was changed. Or those of the
 *              other slot whose header has to go: the running image is confirmed; open the range and repeat the call
 *   KW_EIO     a word could not be written, or the medium no longer holds what runs. Of a running slot only header and state are
 *              looked at, not whether this image would take it for its own: a loader has started it */
int kw_update_confirm(void);

/* Destroys the header of a slot, so nothing starts it any more.
 *   KW_OK
 *   KW_EINVAL  no such number
 *   KW_EPERM   the system runs from the slot, it is the last confirmed one of its pair, or its partition is read-only
 *   KW_EBUSY   an update is open
 *   KW_EPROT   the first 4 KiB of the slot are write-protected
 *   KW_EIO     the slot cannot be read and may be the last confirmed one of its pair.
 *              Or its header is still there: repeat the call */
int kw_update_revoke(uint32_t slot);

/* Copies the BL1 that runs into the other BL1 slot, confirmed: the step between the confirmation of a new BL1 and a firmware that
 * needs it. Needs about 250 bytes of stack beside those of the storage calls.
 *   KW_OK      also if that slot holds the same image already
 *   KW_EPERM   the system does not run a confirmed BL1 from a slot of this board, or the partition is read-only
 *   KW_EBUSY   an update is open
 *   KW_EPROT   a byte of the other slot is write-protected
 *   KW_EIO     the running slot has decayed or cannot be read: the other one is as it was. Or the copy is not good: it has no
 *              header then */
int kw_update_mirror_bl1(void);

/* Hook of the board: the board id of the board that this image runs on, against which the headers of new images are checked.
 * 0: unknown, an image for any board of the chip passes. The weak default is the id that the image was built with,
 * KW_BOOT_BOARD_ID; an image for several boards replaces it, for example by reading a strap. Any context. */
uint32_t kw_board_boot_id(void);

#if KW_CFG_BOOT_ROLLBACK
/* Hooks of the chip for KW_CFG_BOOT_ROLLBACK=1: the anti-rollback floors, one per image type (KW_UPDATE_*), in cells that
 * software cannot lower. No chip of this tree defines them, because none names such cells yet. Thread. */
/* The lowest level that is accepted for images of this type. */
uint32_t kw_soc_rollback_get(uint32_t type);
/* Raises that floor to `level`, which is above it. KW_OK or a negative code, which kw_update_confirm() returns. */
int kw_soc_rollback_raise(uint32_t type, uint32_t level);
#endif

#if KW_CFG_UPDATE_SHELL
struct kw_fs;

/* Registers the shell commands boot (how the system was started) and update (every function above); doc/boot.md has their
 * words. fs: the mounted file system (kw/kw_fs.h) that "update file" reads image files from; NULL, or an image without
 * KW_CFG_FS: that word is refused. The commands work before kw_update_init() has returned KW_OK, too: they say KW_ENODEV.
 * Once, in any order with kw_shell_init(). KW_OK; KW_EEXIST: another command has one of the names. Thread or boot. */
int kw_update_shell_init(struct kw_fs *fs);
#endif

#ifdef __cplusplus
}
#endif
#endif /* KW_UPDATE_H */
