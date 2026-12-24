/* <inttypes.h> without its functions, for littlefs and for formats of kw/fmt.h: a bare-metal clang has no such header. Of the
 * macros it has those for 32 bits, whose letter depends on the compiler: with GCC for Arm and RISC-V int32_t is long. There
 * are none for smaller types, which "%d" and "%u" take, none for 64 bits ("%llu", with KW_CFG_FMT_LL=1), and no SCN: there is
 * no scanf(). */
#ifndef KW_LIBC_INTTYPES_H
#define KW_LIBC_INTTYPES_H

#include <stdint.h>

#ifdef __UINT32_FMTu__                  /* clang */
#define PRId32 __INT32_FMTd__
#define PRIi32 __INT32_FMTi__
#define PRIu32 __UINT32_FMTu__
#define PRIx32 __UINT32_FMTx__
#define PRIX32 __UINT32_FMTX__
#else
#define PRId32 "ld"
#define PRIi32 "li"
#define PRIu32 "lu"
#define PRIx32 "lx"
#define PRIX32 "lX"
#endif

#endif /* KW_LIBC_INTTYPES_H */
