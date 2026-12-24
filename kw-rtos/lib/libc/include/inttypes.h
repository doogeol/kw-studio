/* <inttypes.h> without its functions and macros: littlefs includes the header, and a bare-metal clang has
 * none. The PRI and SCN macros are missing on purpose, because there is no printf() or scanf(). */
#ifndef KW_LIBC_INTTYPES_H
#define KW_LIBC_INTTYPES_H

#include <stdint.h>

#endif /* KW_LIBC_INTTYPES_H */
