/* lib/libc and kw/heap_impl.h with other names, so that they stand beside the C library of the host.
 * 호스트의 C 라이브러리와 함께 쓸 수 있도록 lib/libc와 kw/heap_impl.h의 이름을 바꾼다. */
#define memcpy  kwl_memcpy
#define memmove kwl_memmove
#define memset  kwl_memset
#define memcmp  kwl_memcmp
#define memchr  kwl_memchr
#define strlen  kwl_strlen
#define strnlen kwl_strnlen
#define strcmp  kwl_strcmp
#define strncmp kwl_strncmp
#define strcpy  kwl_strcpy
#define strncpy kwl_strncpy
#define strchr  kwl_strchr
#define strrchr kwl_strrchr
#define strspn  kwl_strspn
#define strcspn kwl_strcspn
#define strtol  kwl_strtol
#define strtoul kwl_strtoul
#define atoi    kwl_atoi
#define malloc  kwl_malloc
#define free    kwl_free
#define calloc  kwl_calloc
#define realloc kwl_realloc

#include <limits.h>
#ifdef KWL_DEFECT                       /* for the negative control: a wrong limit, a lock that is never opened
                                         * 음성 대조군용으로 잘못된 한도와 풀리지 않는 잠금을 쓴다. */
#undef LONG_MAX
#define LONG_MAX (__LONG_MAX__ - 1)
#endif

#include "../../../lib/libc/string.c"
#include "../../../lib/libc/stdlib.c"

int kwl_locked, kwl_lock_calls;
#define KW_HEAP_BYTES       512
#define KW_HEAP_LOCK()      (kwl_locked++, kwl_lock_calls++)
#ifdef KWL_DEFECT
#define KW_HEAP_UNLOCK()    ((void)0)
#else
#define KW_HEAP_UNLOCK()    (kwl_locked--)
#endif
#include <kw/heap_impl.h>

const char *const kwl_heap = (const char *)kw_heap_w;
