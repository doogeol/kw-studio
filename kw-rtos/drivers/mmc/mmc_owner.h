/* The door of the eMMC subsystem to a host controller, and what a host driver of this directory calls.
 *
 * An eMMC takes commands from subsys/emmc and from nobody else (kw/drivers/mmc.h). Three layers see to that:
 *
 *   build   this file is not under include/, none of its functions has an export line, and scripts/kwcheck.py and
 *           scripts/kwlint.py let only drivers/mmc and subsys/emmc name them: a loadable module or an application does not
 *           link against them
 *   door    kw_mmc_owner_request() judges every command as the device will get it, whoever sends it: a table of the commands
 *           that this system uses, the area that is selected, the size of the device, what is closed for writing
 *   issue   the host driver asks kw_mmc_pass() before it touches a register: a call that did not come through the door has no
 *           pass, also when it found its way by dev->api. In probe() and resume(), which reset the controller and identify the
 *           device anew, it asks kw_mmc_life(): a call that found its way by dev->drv does not come from the driver core
 *
 * What no eMMC of this system is ever sent has no row in the table and is refused for the subsystem, too: the RPMB and the
 * general purpose partitions, the boot source, every byte of EXT_CSD that can be programmed only once, sanitize, secure erase,
 * CMD26 to 29 and 42, the commands of the manufacturers. A command that the subsystem is to send in future needs its row there. */
#ifndef DRV_MMC_OWNER_H
#define DRV_MMC_OWNER_H

#include <kw/drivers/mmc.h>

#ifdef KW_MODULE_BUILD
#error "an eMMC is reached with the functions of kw/emmc.h: a loadable module has no way to its host controller"
#endif

/* ---- for subsys/emmc: the operations of struct kw_mmc_ops ---------------------------------------------------------- */
/* One command of the eMMC behind `host`. The caller holds the lock of the host (kw_mmc_host_lock()).
 *   KW_EPERM   host is no eMMC host of this image, or the caller does not hold its lock (a handler never does); or a write, trim or
 *              discard meets an area that is closed for writing (kw_guard_write()). Nothing was sent
 *   KW_EGUARD  no eMMC of this system is ever sent this command or argument, or its range leaves the area that is selected: a trip
 *              (kw/guard.h); or a guard has tripped before and this would write. Nothing was sent
 *   else       the result of struct kw_mmc_ops.request
 * Where nothing was sent, req->err is KW_MMC_ERR_HOST and req->resp[0] is 0. Thread. */
int kw_mmc_owner_request(const struct kw_device *host, struct kw_mmc_req *req);
/* The bus conditions and RST_n, for the same caller: KW_EPERM as above, else the result of the operation; KW_ENOTSUP also when the
 * driver has no hw_reset. Behind a reset or without power no address command passes before the next CMD0. Thread. */
int kw_mmc_owner_set_ios(const struct kw_device *host, const struct kw_mmc_ios *ios);
int kw_mmc_owner_hw_reset(const struct kw_device *host);
/* 1 while the device holds DAT0 low, else 0. It only reads, so there is no check. Thread. */
static inline __attribute__((always_inline)) int kw_mmc_owner_busy(const struct kw_device *host)
{
    return KW_API(host, struct kw_mmc_ops)->card_busy(host);
}

/* ---- for a host driver --------------------------------------------------------------------------------------------- */
/* The first statement behind the argument check of request(), set_ios() and hw_reset(), before the first register is written and
 * before an internal DMA gets the buffer. what: the opcode, or KW_MMC_PASS_*. KW_OK; KW_EGUARD: the call did not come through the
 * door, or not from the thread that is in it: a trip of KW_GUARD_SITE_MMC_PASS. The driver returns it and has touched nothing;
 * request() sets err = KW_MMC_ERR_HOST and resp[0] = 0. A pass is good for one answer KW_OK: what the operation calls (a clock
 * driver, a hook) cannot use it once more. Any context: a handler is refused. */
int kw_mmc_pass(const struct kw_device *host, uint32_t what);
#define KW_MMC_PASS_IOS     0x100u
#define KW_MMC_PASS_RESET   0x101u
/* The first statement of probe() and resume(), with KW_MMC_LIFE_START, before kw_mmc_host_init() and before a clock is switched on.
 * KW_OK: the driver core starts this device now (kw/device.h); KW_EGUARD: somebody has called the function by dev->drv: a trip of
 * KW_GUARD_SITE_MMC_PASS, and the driver returns it and has touched nothing. On a device in use the call would reset the controller in
 * the middle of a command, pulse RST_n and lose what the cache of the device holds. suspend() and remove() need no such line:
 * kw_emmc_detach() asks with KW_MMC_LIFE_STOP. Any context. */
int kw_mmc_life(const struct kw_device *host, uint32_t what);
#define KW_MMC_LIFE_START   0x102u
#define KW_MMC_LIFE_STOP    0x103u
/* Prepares the class part, struct kw_mmc_host at dev->data: the lock, card state "none", and 0 in every other member but
 * `stuck`, which keeps its value; the driver fills f_max, max_blocks and caps afterwards. In probe(), behind kw_mmc_life(). Thread. */
void kw_mmc_host_init(const struct kw_device *dev);
#if KW_CFG_MMC_DMA
/* For a host driver whose internal DMA did not confirm its stop, behind its clock disables. fenced: 1 if the bus clock of the
 * node is a clock that can be switched off and its disable returned KW_OK. flags: of the request. Latches host->stuck; from
 * then on the driver touches no register and switches no clock on: probe() and resume() answer KW_EIO.
 * Not fenced and a read: kw_fatal_hook(7), because the buffer of the request goes back to a caller while the controller may
 * still write it. Thread, the lock of the host held. */
void kw_mmc_host_stuck(const struct kw_device *dev, int fenced, uint32_t flags);
#endif
/* Takes the lock of the device, under which every command sequence runs. The driver takes it in suspend() and remove().
 * KW_OK; KW_EISR: NOT taken, the caller may not block (an interrupt handler, interrupts masked, a spinlock held, before the
 * scheduler runs). Thread. */
__attribute__((warn_unused_result)) int kw_mmc_host_lock(const struct kw_device *dev);
/* Releases it; the caller holds it. Thread. */
void kw_mmc_host_unlock(const struct kw_device *dev);
/* Identify and set up the device behind a host whose controller is initialised (end of probe and of
 * resume). Takes the lock itself. After an error it repeats the sequence from CMD0, up to
 * KW_CFG_EMMC_RETRIES times. Needs 950 bytes of stack. KW_OK: the card is ready; KW_ENODEV: no device
 * answers (the driver returns it from probe: "not fitted"); KW_ENOTSUP: SPEC_VERS < 4, a 4K-native
 * device, no capacity stated, or KW_CFG_EMMC_BOOT_WP and a device that does not protect its boot areas;
 * KW_EIO / KW_ETIMEOUT: a device answers but cannot be set up or states its size differently when it is
 * asked again, or the controller does not finish a command; KW_EINVAL: the host refuses the clock or the
 * width, or its max_blocks is 0; KW_EISR: the caller may not block; KW_EGUARD: the driver core is not starting this device
 * (kw_mmc_life()), which may be in use: nothing was sent. Thread. */
int kw_emmc_attach(const struct kw_device *dev);
/* Give the device up before the controller stops (suspend, remove). The caller HOLDS the lock.
 * park != 0 (suspend): flush the cache, send the power-off notification and the sleep command as
 * the options say; KW_OK, or the error of the flush: then the card stays usable and the driver
 * refuses the suspend. park == 0 (remove): KW_OK. Afterwards the card state is "none", and the
 * driver may stop the card clock at once. With either: KW_EGUARD: the driver core is not stopping this device (kw_mmc_life()):
 * nothing has changed, and the driver releases the lock and leaves the controller as it is. Thread. */
int kw_emmc_detach(const struct kw_device *dev, int park);

#if KW_CFG_SIM_BUS
/* Host builds only. */
extern const struct kw_device *kw_mmc_test_host;    /* one more eMMC host, for a test that makes its device at run time. NULL: none */
extern uint32_t kw_mmc_door_plain;                  /* 1: a test of a controller sends commands of its own: the door asks for the owner and
                                                     * opens the pass, and does not judge the command */
/* NULL, or called when the door refuses a command: the device has not seen it. */
extern void (*kw_mmc_door_refused)(const struct kw_device *host, const struct kw_mmc_req *req);
#endif

#endif /* DRV_MMC_OWNER_H */
