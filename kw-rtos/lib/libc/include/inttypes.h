/**
 * @file
 * \~english @brief <inttypes.h> without its functions, for littlefs and for formats of kw/fmt.h: a bare-metal clang has no such
 *           header.
 *           Of the macros it has those for 32 bits, whose letter depends on the compiler: with GCC for Arm and RISC-V int32_t is
 *           long. There are none for smaller types, which "%d" and "%u" take, none for 64 bits ("%llu", with KW_CFG_FMT_LL=1),
 *           and no SCN: there is no scanf().
 * \~korean  @brief 베어메탈 clang에 없는 <inttypes.h>를 littlefs와 kw/fmt.h의 서식용으로 제공한다.
 *           함수는 없고 컴파일러에 따라 서식 문자가 달라지는 32비트용 매크로만 있다. Arm과 RISC-V용 GCC에서는 int32_t가 long이다.
 *           더 작은 형식은 "%d"와 "%u", 64비트는 KW_CFG_FMT_LL=1에서 "%llu"를 쓰므로 매크로가 없다. scanf()가 없어 SCN도 없다.
 */
#ifndef KW_LIBC_INTTYPES_H
#define KW_LIBC_INTTYPES_H

#include <stdint.h>

#ifdef __UINT32_FMTu__                  /* clang / clang 컴파일러 */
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

#endif /* KW_LIBC_INTTYPES_H / KW_LIBC_INTTYPES_H 끝 */
