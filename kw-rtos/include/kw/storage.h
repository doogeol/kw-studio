/* kw-rtos: storage devices behind one call each, whatever their class. Component storage, KW_CFG_STORAGE. The calls of the
 * partition layer (kw_part_*) come into this header together with that component. */
#ifndef KW_STORAGE_H
#define KW_STORAGE_H

#include <kw/kw_config.h>
#include <kw/kw_err.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Before a reset or a power-off that the firmware asks for: everything that was written to a storage device is on the medium
 * when it returns, and an eMMC is quiesced: from then on its calls answer KW_ENODEV until the reset. A device that is not
 * ready is skipped, one that fails does not keep the others from their turn.
 * KW_OK, or the first error; KW_OK and no code at all without KW_CFG_STORAGE or without the driver model, so that a caller
 * needs no #if. Thread. */
#if KW_CFG_STORAGE && KW_CFG_DRIVER_MODEL
int kw_storage_sync_all(void);
#else
static inline int kw_storage_sync_all(void) { return KW_OK; }
#endif

#ifdef __cplusplus
}
#endif
#endif /* KW_STORAGE_H */
