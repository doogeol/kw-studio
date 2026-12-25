/* kw-rtos result codes: 0 = success, negative = error.
 * This header depends on nothing; kw/kw.h includes it.
 * A function that returns a result returns 0 or a count on success and one of these codes on failure, unless its
 * comment says otherwise.
 * New numbers are assigned here and only here, with a text in lib/utils/kw_err.c; the next free one is -21. */
#ifndef KW_ERR_H
#define KW_ERR_H

#define KW_OK        0
#define KW_ETIMEOUT (-1)    /* timeout expired while waiting */
#define KW_EAGAIN   (-2)    /* would block and KW_NO_WAIT was given */
#define KW_EINVAL   (-3)    /* bad argument */
#define KW_EISR     (-4)    /* blocking is not allowed here: interrupt handler, interrupts masked, or a spinlock held */
#define KW_EPERM    (-5)    /* caller does not own the object */
#define KW_ENOMEM   (-6)    /* pool exhausted */
#define KW_EBUSY    (-7)    /* object is in use */
#define KW_EEXIST   (-8)    /* already exists */
#define KW_ENOEXEC  (-9)    /* not a valid module image */
#define KW_EVERSION (-10)   /* module built for a different interface */
#define KW_ENOENT   (-11)   /* no such file or directory */
#define KW_ENOSPC   (-12)   /* no space left on the device */
#define KW_EIO      (-13)   /* device error or corrupted file system */
#define KW_ENODEV   (-14)   /* no such device: not fitted, unbound, failed, suspended; driver id mismatch */
#define KW_ENOTSUP  (-15)   /* operation not supported by this device or driver */
#define KW_ENOSYM   (-16)   /* module imports a symbol this firmware does not export */
#define KW_EPROT    (-17)   /* write-protected in the device itself */
#define KW_ERANGE   (-18)   /* not possible exactly as asked; the call hands back the nearest that is */
#define KW_ELATE    (-19)   /* the frame asked for has already started; nothing was posted (kw/kw_trig.h) */
#define KW_EGUARD   (-20)   /* a storage guard has stopped a request that a layer above should have refused (kw/guard.h) */

#ifndef __ASSEMBLER__
#ifdef __cplusplus
extern "C" {
#endif

/* English text of a result code: "ok", "timeout", "no such device", ...; "failed" for a number that is no code. A constant
 * string, never NULL. Any context. Component err. */
const char *kw_err_text(int code);

#ifdef __cplusplus
}
#endif
#endif

#endif /* KW_ERR_H */
