/**
 * @file
 * \~english @brief kw-rtos: which functions and variables of a firmware a loadable module may use.
 *
 *           Two parts. The export lines KW_EXPORT...() stand in the C sources beside what they export; they cost nothing. The
 *           export table is made from the lines of one image by scripts/kwmod.py; a module finds an address in it by its key.
 * \~korean  @brief kw-rtos에서 동적으로 불러오는 모듈이 사용할 수 있는 펌웨어 함수와 변수를 정한다.
 *           두 부분으로 구성된다. KW_EXPORT...() 행은 내보내는 대상 옆의 C 소스에 두며 추가 비용이 없다. scripts/kwmod.py가 한
 *           이미지의 이 행들로 내보내기 테이블을 만들고 모듈은 키로 주소를 찾는다.
 */
#ifndef KW_EXPORT_H
#define KW_EXPORT_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- the table of an image ------------------------------------------------------------------------
 * 이미지의 내보내기 테이블 */
/**
 * \~english @brief One exported symbol.
 * \~korean  @brief 내보낸 심볼 하나다.
 */
typedef struct kw_export {
    uint32_t key;           /**<
         * \~english @brief hash of the name and of its C declaration; bit 0 is always 1
         * \~korean  @brief 이름과 C 선언의 해시다.
         *           비트 0은 항상 1이다.
         */
    const void *addr;       /**<
         * \~english @brief as the linker gives it: bit 0 set for Thumb code
         * \~korean  @brief 링커가 준 주소 그대로이며 Thumb 코드면 비트 0이 설정된다
         */
} kw_export_t;

/**
 * \~english @brief The table, in ascending order of the keys.
 *           An image without exports has one unused entry, because C has no empty arrays: only kw_export_count says how many
 *           entries count. Read-only, any context.
 * \~korean  @brief 키 오름차순 테이블이다.
 *           C에는 빈 배열이 없어 내보내는 심볼이 없는 이미지에도 쓰지 않는 항목 하나가 있다. 유효한 항목 수는 kw_export_count로만
 *           판단한다. 읽기 전용이며 모든 환경에서 사용할 수 있다.
 */
extern const kw_export_t kw_export_table[];

/**
 * \~english @brief Number of exports in kw_export_table.
 * \~korean  @brief kw_export_table에서 내보낸 심볼 수다.
 */
extern const uint32_t kw_export_count;

/**
 * \~english @brief Address of the export with this key, or 0 if the firmware does not export it.
 *           key    a key with bit 0 set The address is truncated to 32 bits, which matters only on the host. Any context.
 * \~korean  @brief 이 키로 내보낸 심볼의 주소다.
 *           펌웨어가 내보내지 않으면 0을 반환한다. key는 비트 0이 설정된 키다. 주소는 32비트로 잘리며 호스트에서만 차이가 있다.
 *           모든 환경에서 호출할 수 있다.
 */
uint32_t kw_export_find(uint32_t key);

/* ---- groups ---------------------------------------------------------------------------------------
 * 그룹 */
/**
 * \~english @brief Every export belongs to a group; an image chooses groups with EXPORTS of kw_add_image(): ALL, or their names
 *           without KW_XG_.
 *           A group is in an image exactly when the code of its lines is, so an option or a board that leaves the code out leaves
 *           the group out.
 *
 *           scripts/kwmod.py reads this enum: one group per line, and the comment is the owner that the reports print. A group
 *           whose comment ends in "(by name)" costs so much that ALL does not contain it: an image names it.
 * \~korean  @brief 모든 내보내기 항목은 그룹에 속한다.
 *           이미지는 kw_add_image()의 EXPORTS에 ALL 또는 KW_XG_를 뺀 이름을 지정해 그룹을 선택한다. 해당 행의 코드가 이미지에
 *           있을 때만 그룹이 포함되므로 옵션이나 보드에 따라 코드가 빠지면 그룹도 빠진다. scripts/kwmod.py가 이 enum을 읽는다. 한
 *           줄에 그룹 하나를 쓰고 주석에는 보고서에 표시할 소유자를 적는다. 주석이 "(by name)"으로 끝나는 그룹은 비용이 커서
 *           ALL에 포함되지 않는다. 이미지에서 이름을 지정해야 한다.
 */
enum kw_export_group {
    KW_XG_kernel = 1,       /* arch-locks */
    KW_XG_ipc,              /* arch-locks */
    KW_XG_trig,             /* arch-locks */
    KW_XG_libc,             /* tree-build */
    KW_XG_libgcc,           /* tree-build */
    KW_XG_libgcc64,         /* tree-build (by name) */
    KW_XG_libgcc64s,        /* tree-build (by name) */
    KW_XG_device,           /* dt-driver-model */
    KW_XG_device_drv,       /* dt-driver-model */
    KW_XG_clock,            /* bus-class */
    KW_XG_clock_drv,        /* bus-class */
    KW_XG_timer,            /* bus-class */
    KW_XG_timer_drv,        /* bus-class */
    KW_XG_serial,           /* bus-class */
    KW_XG_serial_drv,       /* bus-class */
    KW_XG_i2c,              /* bus-class */
    KW_XG_i2c_drv,          /* bus-class */
    KW_XG_i2c_map,          /* bus-class */
    KW_XG_spi,              /* bus-class */
    KW_XG_spi_drv,          /* bus-class */
    KW_XG_spmi,             /* bus-class */
    KW_XG_spmi_drv,         /* bus-class */
    KW_XG_dma,              /* dma */
    KW_XG_dma_drv,          /* dma */
    KW_XG_mmc,              /* emmc */
    KW_XG_flash,            /* bus-class */
    KW_XG_flash_prot,       /* bus-class */
    KW_XG_flash_sec,        /* bus-class */
    KW_XG_flash_cmd,        /* bus-class */
    KW_XG_flash_drv,        /* bus-class */
    KW_XG_block,            /* bus-class */
    KW_XG_block_drv,        /* bus-class */
    KW_XG_watchdog,         /* bus-class */
    KW_XG_watchdog_drv,     /* bus-class */
    KW_XG_hwlock,           /* bus-class */
    KW_XG_hwlock_drv,       /* bus-class */
    KW_XG_storage,          /* bus-class */
    KW_XG_fs,               /* file system */
    KW_XG_text,             /* native-apps */
    KW_XG_shell,            /* shell */
    KW_XG_module,           /* modules-symbols */
    KW_XG_boot,             /* boot-firmware */
    KW_XG_diag,             /* systems */
    KW_XG_app               /* the application of the firmware */
};

/* ---- export lines ---------------------------------------------------------------------------------
 * 내보내기 행 */
/**
 * \~english @brief A line stands in a C source at file scope, inside the same #if as what it exports: directly behind the
 *           function, or in the block of lines at the end of the file.
 *           Never in a header, and never in the source of a driver: a module calls the functions of the class. Each line ends
 *           with a semicolon and is a declaration without code or data in every build.
 *
 *             KW_EXPORT(group, sym)                  a function under its own name
 *             KW_EXPORT_AS(group, name, sym)         the function `sym` under the name `name`: modules call `name`. Both are
 *             declared
 *                                                    with the same prototype
 *             KW_EXPORT_ATTR(group, name, sym, attr) `attr`: a string with words from this list:
 *                                                      data         a variable nodecl       no declaration is looked for:
 *                                                                   assembly, helpers of the compiler, functions with a va_list.
 *                                                                   The key then sees the name only v=N          manual version,
 *                                                                   0 if absent: raise it when the meaning changes and the
 *                                                                   declaration does not uses=T,...   the key also covers these
 *                                                                   types (structure tag or typedef name), an opaque one as well:
 *                                                                   for the function that sets up such an object in memory of the
 *                                                                   module
 *             KW_EXPORT_THIN(group, sym)             a function that built-in code has inline (KW_THIN): makes this file hold the
 *                                                    real function, too, and exports it
 *             KW_EXPORT_HEADER(group, file)          the header, a string, that declares exports of the group
 *             KW_EXPORT_RULE(group, text)            a string, one of
 *                                                      const NAME...     integer constants that modules compile in: their values
 *                                                      are
 *                                                                        part of every key of the group. All in one file per
 *           group
 *                                                      opaque TYPE...    modules do not see the layout of these types
 *                                                      nofollow TYPE...  modules never follow a pointer to these types that
 *                                                      another
 *                                                                        structure holds (answers the note abi-link)
 *
 *           The compiler refuses a group that does not exist and a name that is not declared. scripts/kwmod.py refuses the rest.
 *
 *           A key sees declarations and no meaning: a flag, an error code or an option that a module compiles in is seen only
 *           where a const line names it. So a group names every constant of its header that callers or drivers use, and
 *           KW_CFG_TICK_HZ if one of its functions takes a time in ticks (tests/tools/test_export_rules.py).
 * \~korean  @brief C 소스의 파일 범위에서 내보내는 대상과 같은 #if 안에 둔다.
 *           함수 바로 뒤나 파일 끝의 내보내기 행 모음에 넣는다. 헤더나 드라이버 소스에는 두지 않는다. 모듈은 클래스 함수를
 *           호출한다. 각 행은 세미콜론으로 끝나며 모든 빌드에서 코드나 데이터를 생성하지 않는 선언이다. KW_EXPORT(group, sym)은
 *           함수를 원래 이름으로 내보낸다. KW_EXPORT_AS(group, name, sym)은 함수 `sym`을 `name`으로 내보내므로 모듈은 `name`을
 *           호출한다. 두 함수는 같은 원형으로 선언한다. KW_EXPORT_ATTR(group, name, sym, attr)의 `attr`은 다음 단어를 담은
 *           문자열이다. data는 변수를 뜻한다. nodecl은 선언을 찾지 않고 키에 이름만 반영한다. 어셈블리, 컴파일러 보조 함수,
 *           va_list를 쓰는 함수에 사용한다. v=N은 수동 버전이며 생략하면 0이다. 선언은 그대로인데 의미가 바뀔 때 올린다.
 *           uses=T,...는 나열한 타입(구조체 태그 또는 typedef 이름)을 키에 포함한다. 모듈의 메모리에 객체를 구성하는 함수라면
 *           불투명 타입도 포함한다. KW_EXPORT_THIN(group, sym)은 내장 코드에서 인라인으로 쓰는 함수(KW_THIN)의 실제 구현도 이
 *           파일에 두고 내보낸다. KW_EXPORT_HEADER(group, file)은 그룹의 내보내기 항목을 선언한 헤더를 문자열로 지정한다.
 *           KW_EXPORT_RULE(group, text)는 다음 중 하나를 문자열로 지정한다. const NAME...은 모듈이 컴파일할 때 넣는 정수 상수로
 *           그 값을 그룹의 모든 키에 반영한다. 그룹별로 모두 한 파일에 둔다. opaque TYPE...은 모듈에서 내부 배치를 볼 수 없는
 *           타입이다. nofollow TYPE...은 다른 구조체에 들어 있는 해당 타입의 포인터를 모듈이 절대 따라가지 않음을 뜻한다(abi-link
 *           알림에 대한 답이다). 존재하지 않는 그룹과 선언되지 않은 이름은 컴파일러가 거부한다. 나머지 오류는 scripts/kwmod.py가
 *           거부한다. 키에는 선언만 반영되므로 모듈이 컴파일할 때 넣는 플래그, 오류 코드, 옵션은 const 행에 적어야 반영된다.
 *           그룹에는 호출자나 드라이버가 쓰는 헤더의 모든 상수를 적고 tick 단위 시간을 받는 함수가 있으면 KW_CFG_TICK_HZ도
 *           적는다(tests/tools/test_export_rules.py).
 */

/**
 * \~english @brief For the text of KW_EXPORT_RULE(group, "const " KW_EXPORT_CODES " ..."): the error codes that the functions of
 *           drivers, file system, shell and loader return.
 *           A word more changes the key of every function of these groups: name a code that is new in the group that returns it.
 * \~korean  @brief KW_EXPORT_RULE(group, "const " KW_EXPORT_CODES " ...")의 문자열에 넣는 드라이버, 파일 시스템, 셸, 로더 함수의
 *           반환 오류 코드다.
 *           단어 하나만 늘어도 이 그룹들의 모든 함수 키가 달라진다. 새 코드는 이를 반환하는 그룹에 적는다.
 */
#define KW_EXPORT_CODES \
    "KW_OK KW_ETIMEOUT KW_EAGAIN KW_EINVAL KW_EISR KW_EPERM KW_ENOMEM KW_EBUSY KW_EEXIST KW_ENOENT KW_ENOSPC KW_EIO KW_ENODEV " \
    "KW_ENOTSUP KW_EPROT KW_ERANGE KW_EGUARD"
#ifdef KW_EXPORT_SCAN                   /* set by the export step, which only preprocesses the sources of an image
                                         * 이미지의 소스만 전처리하는 내보내기 단계에서 설정한다 */
#define KW_EXPORT(group, sym)                   __kw_export__ __FILE__ __LINE__ #group " " #sym ;
#define KW_EXPORT_AS(group, name, sym)          __kw_export__ __FILE__ __LINE__ #group " " #name " = " #sym ;
#define KW_EXPORT_ATTR(group, name, sym, attr)  __kw_export__ __FILE__ __LINE__ #group " " #name " = " #sym " " attr ;
#define KW_EXPORT_THIN(group, sym)              __kw_export__ __FILE__ __LINE__ #group " " #sym ;
#define KW_EXPORT_HEADER(group, file)           __kw_export__ __FILE__ __LINE__ #group " include " file ;
#define KW_EXPORT_RULE(group, text)             __kw_export__ __FILE__ __LINE__ #group " " text ;
#else
#define KW_EXPORT(group, sym)                   _Static_assert(sizeof(&sym) != 0 && KW_XG_##group != 0, "export")
#define KW_EXPORT_AS(group, name, sym)          _Static_assert(sizeof(&sym) != 0 && KW_XG_##group != 0, "export")
#define KW_EXPORT_ATTR(group, name, sym, attr)  _Static_assert(KW_XG_##group != 0, "export")
#define KW_EXPORT_THIN(group, sym)              extern inline __typeof__(sym) sym; KW_EXPORT(group, sym)
#define KW_EXPORT_HEADER(group, file)           _Static_assert(KW_XG_##group != 0, "export")
#define KW_EXPORT_RULE(group, text)             _Static_assert(KW_XG_##group != 0, "export")
#endif

#ifdef __cplusplus
}
#endif
#endif /* KW_EXPORT_H / KW_EXPORT_H 끝 */
