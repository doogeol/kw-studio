/* <assert.h> for programs. */
#include <kw/posix_abi.h>
#include "stdio.h"
#include <stdlib.h>

/* assert(e): if e is 0, write "assert <file>:<line>" to descriptor 2 and end the program with abort(). Nothing at all when
 * NDEBUG is defined where this header is included. No include guard: C allows to include the header again with the other
 * setting of NDEBUG. Threads only. */
#undef assert
#ifdef NDEBUG
#define assert(e) ((void)0)
#else
#define assert(e) ((e) ? (void)0 : (dprintf(2, "assert %s:%d\n", __FILE__, __LINE__), abort()))
#endif
