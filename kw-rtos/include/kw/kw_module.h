/**
 * @file
 * \~english @brief kw-rtos loadable modules: file format 2, macros for module sources, loader and registry.
 *
 *           A module file (.kwm) is a small relocatable binary, not an ELF. It is linked at address 0, runs at any address, and
 *           names the firmware symbols it uses by 32-bit keys that the loader looks up in the export table of the firmware
 *           (kw/kw_export.h). A key covers the name of the symbol and its C declaration with the structures it uses, so a module
 *           keeps loading into rebuilt firmware as long as what it uses is unchanged.
 *
 *             KW_MOD_DRIVER  resident module: init() at load, exit() at unload.
 *             KW_MOD_APP     program: main(argc, argv) runs in a thread of its own.
 *
 *           Modules are built with kw_add_module() (cmake/module.cmake).
 *
 *           Of the functions below a module can call kw_mod_ref(), kw_mod_list(), kw_mod_free_bytes() and, by the name
 *           kw_app_exit(), kw_mod_exit(). All others are for the firmware: no thread of a module may be inside the loader.
 *
 *           The loader checks every field of a file before it uses it, and runs nothing of a file whose CRC-32 is wrong. The CRC
 *           finds damage, not intent: there is no signature, so whoever can write a module file can run code.
 * \~korean  @brief kw-rtos의 동적 모듈을 위한 파일 형식 2, 모듈 소스용 매크로, 로더와 등록부다.
 *           모듈 파일(.kwm)은 ELF가 아닌 작은 재배치 가능 바이너리다. 주소 0으로 링크하며 어디서든 실행할 수 있다. 사용하는
 *           펌웨어 심볼은 32비트 키로 지정하며 로더가 펌웨어의 내보내기 테이블(kw/kw_export.h)에서 찾는다. 키에는 심볼 이름과 C
 *           선언, 그 선언에서 쓰는 구조체가 반영된다. 따라서 사용하는 부분이 바뀌지 않으면 펌웨어를 다시 빌드해도 모듈을 계속
 *           불러올 수 있다. KW_MOD_DRIVER는 상주 모듈로 로드할 때 init(), 언로드할 때 exit()를 실행한다. KW_MOD_APP은 전용
 *           스레드에서 main(argc, argv)를 실행하는 프로그램이다. 모듈은 kw_add_module()(cmake/module.cmake)로 빌드한다. 아래 함수
 *           중 모듈에서 호출할 수 있는 함수는 kw_mod_ref(), kw_mod_list(), kw_mod_free_bytes()와 kw_app_exit()라는 이름으로
 *           부르는 kw_mod_exit()다. 나머지는 펌웨어 전용이며 모듈 스레드는 로더에 진입하면 안 된다. 로더는 파일의 필드를 쓰기
 *           전에 모두 검사하며 CRC-32가 틀린 파일의 코드는 전혀 실행하지 않는다. CRC는 손상을 감지할 뿐 의도적인 변경은 가려내지
 *           못한다. 서명이 없어 모듈 파일을 쓸 수 있으면 누구나 코드를 실행할 수 있다.
 */
#ifndef KW_MODULE_H
#define KW_MODULE_H

#include <kw/kw.h>
#include <kw/cpu_kind.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- file format 2, little endian ------------------------------------------------------------------
 * 파일 형식 2, 리틀 엔디언 */
/**
 * \~english @brief kw_mod_header_t, char name[KW_MOD_NAME_LEN], the image, the fix-up units (16 bits each), and the CRC-32 of all
 *           of that.
 *           A unit: bits 0 to 14 are the index of a 32-bit word of the image. Bit 15 clear: the current addend, at first the load
 *           address, is added to the word. Bit 15 set: the word holds the key of an import; the address of the export becomes the
 *           current addend and the value of the word. Bit 0 of the word clear: a weak import, address 0 if the firmware does not
 *           have it.
 * \~korean  @brief kw_mod_header_t, char name[KW_MOD_NAME_LEN], 이미지, 보정 단위(각 16비트), 앞 내용 전체의 CRC-32 순서다.
 *           각 단위의 비트 0~14는 이미지 안의 32비트 워드 인덱스다. 비트 15가 0이면 현재 가산값(초기에는 로드 주소)을 워드에
 *           더한다. 비트 15가 1이면 워드가 가져올 심볼의 키를 담고 내보낸 심볼의 주소가 새 가산값과 워드 값이 된다. 워드의 비트
 *           0이 0이면 약한 참조이므로 펌웨어에 없는 심볼은 주소가 0이다.
 */
#define KW_MOD_ABI          2u          /**<
     * \~english @brief byte 2 of the file
     * \~korean  @brief 파일의 바이트 2
     */
#define KW_MOD_NAME_LEN     16          /**<
     * \~english @brief 1 to 15 characters, padded with NUL
     * \~korean  @brief 1~15자이며 나머지는 NUL로 채움
     */
#define KW_MOD_HDR_SIZE     24u         /**<
     * \~english @brief bytes of kw_mod_header_t
     * \~korean  @brief kw_mod_header_t의 바이트 수
     */
#define KW_MOD_MAX_WORDS    0x8000u     /**<
     * \~english @brief limit of image_words: 128 KiB
     * \~korean  @brief image_words의 상한은 128 KiB
     */
#define KW_MOD_NO_EXIT      0xFFFFu     /**<
     * \~english @brief kw_mod_header_t.exit: the driver cannot be unloaded
     * \~korean  @brief kw_mod_header_t.exit에서 드라이버를 언로드할 수 없다는 뜻
     */
#define KW_MOD_PRIO_DEFAULT 0xFFu       /**<
     * \~english @brief priority of a program that leaves it to KW_CFG_MOD_APP_PRIO of the firmware
     * \~korean  @brief 펌웨어의 KW_CFG_MOD_APP_PRIO 설정을 따르는 프로그램 우선순위
     */
#define KW_MOD_MIN_STACK    256u        /**<
     * \~english @brief least stack of a program, bytes
     * \~korean  @brief 프로그램의 최소 스택 크기(바이트)
     */
#define KW_MOD_CRC_GOOD     0x2144DF1Cu /**<
     * \~english @brief kw_crc32() of a whole valid file, its own CRC included
     * \~korean  @brief 자체 CRC까지 포함한 정상 파일 전체의 kw_crc32() 값
     */

/**
 * \~english @brief Type of a module: KW_MOD_DRIVER stays until it is unloaded, KW_MOD_APP ends with its main thread.
 * \~korean  @brief 모듈 종류다.
 *           KW_MOD_DRIVER는 언로드할 때까지 남고 KW_MOD_APP은 메인 스레드가 종료되면 함께 끝난다.
 */
enum { KW_MOD_DRIVER = 1, KW_MOD_APP = 2 };

/**
 * \~english @brief The first 24 bytes of a module file.
 * \~korean  @brief 모듈 파일의 첫 24바이트다.
 */
typedef struct kw_mod_header {
    uint8_t  magic[2];      /**<
         * \~english @brief 'K', 'W'
         * \~korean  @brief 식별 문자 'K', 'W'
         */
    uint8_t  abi;           /**<
         * \~english @brief KW_MOD_ABI
         * \~korean  @brief KW_MOD_ABI 값
         */
    uint8_t  cpu;           /**<
         * \~english @brief KW_CPU_KIND_xxx of kw/cpu_kind.h; must be that of the firmware
         * \~korean  @brief kw/cpu_kind.h의 KW_CPU_KIND_xxx 값으로 펌웨어와 같아야 한다
         */
    uint16_t image_words;   /**<
         * \~english @brief size of the image / 4: 1 to KW_MOD_MAX_WORDS
         * \~korean  @brief 이미지 크기 / 4로 1부터 KW_MOD_MAX_WORDS까지
         */
    uint16_t text_words;    /**<
         * \~english @brief leading part of it that is not written after loading
         * \~korean  @brief 로드 후 쓰지 않는 이미지 앞부분
         */
    uint16_t bss_words;     /**<
         * \~english @brief zeroed words behind the image in memory
         * \~korean  @brief 메모리에서 이미지 뒤에 0으로 채우는 워드
         */
    uint16_t unit_count;    /**<
         * \~english @brief number of fix-up units
         * \~korean  @brief 보정 단위 수
         */
    uint16_t entry;         /**<
         * \~english @brief init() or main(): offset in the image / 2, without the Thumb bit
         * \~korean  @brief init() 또는 main()의 이미지 내 오프셋 / 2이며 Thumb 비트는 뺀다
         */
    uint16_t exit;          /**<
         * \~english @brief exit() of a driver: offset / 2, or KW_MOD_NO_EXIT
         * \~korean  @brief 드라이버 exit()의 오프셋 / 2 또는 KW_MOD_NO_EXIT
         */
    uint16_t stack_words;   /**<
         * \~english @brief program: size of its stack / 4, a multiple of 4; driver: 0
         * \~korean  @brief 프로그램은 스택 크기 / 4로 4의 배수이며 드라이버는 0
         */
    uint8_t  type;          /**<
         * \~english @brief KW_MOD_DRIVER or KW_MOD_APP
         * \~korean  @brief KW_MOD_DRIVER 또는 KW_MOD_APP
         */
    uint8_t  prio;          /**<
         * \~english @brief program: thread priority or KW_MOD_PRIO_DEFAULT; driver: 0
         * \~korean  @brief 프로그램은 스레드 우선순위 또는 KW_MOD_PRIO_DEFAULT, 드라이버는 0
         */
    uint16_t version;       /**<
         * \~english @brief only reported, by kw_mod_list()
         * \~korean  @brief kw_mod_list()에서 보고할 때만 사용
         */
    uint8_t  align;         /**<
         * \~english @brief log2 of the alignment of the image in memory: 3, 4 or 5
         * \~korean  @brief 메모리 내 이미지 정렬 단위의 log2 값으로 3, 4, 5 중 하나
         */
    uint8_t  flags;         /**<
         * \~english @brief 0.
         *           An older firmware must refuse a file that means more by it
         * \~korean  @brief 값은 0이다.
         *           여기에 추가 의미를 부여한 파일은 이전 펌웨어에서 거부해야 한다.
         */
} kw_mod_header_t;

/* ---- for the source of a module --------------------------------------------------------------------
 * 모듈 소스용 매크로 */
/**
 * \~english @brief What a module says about itself.
 *           The packer reads it from section .kwm.info; it is not in the loaded image.
 * \~korean  @brief 모듈이 자신을 설명하는 정보다.
 *           패커가 .kwm.info 섹션에서 읽으며 로드된 이미지에는 포함되지 않는다.
 */
typedef struct kw_mod_info {
    char name[KW_MOD_NAME_LEN];             /**<
         * \~english @brief 1 to 15 characters
         * \~korean  @brief 1~15자
         */
    uint32_t version;                       /**<
         * \~english @brief 0 to 65535
         * \~korean  @brief 0부터 65535까지
         */
    uint16_t type;                          /**<
         * \~english @brief KW_MOD_DRIVER or KW_MOD_APP
         * \~korean  @brief KW_MOD_DRIVER 또는 KW_MOD_APP
         */
    uint16_t prio;                          /**<
         * \~english @brief program: priority of its main thread
         * \~korean  @brief 프로그램의 메인 스레드 우선순위
         */
    uint32_t stack_size;                    /**<
         * \~english @brief program: bytes, a multiple of 16, at least KW_MOD_MIN_STACK
         * \~korean  @brief 프로그램은 바이트 단위로 16의 배수이며 최소 KW_MOD_MIN_STACK
         */
    int (*init)(void);                      /**<
         * \~english @brief driver
         * \~korean  @brief 드라이버
         */
    void (*exit)(void);                     /**<
         * \~english @brief driver: 0 = cannot be unloaded
         * \~korean  @brief 드라이버에서 0이면 언로드할 수 없음
         */
    int (*main)(int argc, char **argv);     /**<
         * \~english @brief program
         * \~korean  @brief 프로그램
         */
} kw_mod_info_t;

/**
 * \~english @brief KW_MODULE("name", version, init, exit); at file scope, once: this module is a driver.
 *             int init(void)     runs in the thread that loads the module. 0: loaded; a negative KW_E... value: the load fails
 *             with
 *                                it. What it has registered or started by then is removed by the loader.
 *             void exit(void)    runs in the thread that unloads it: gives back what init() took and stops timers, work and
 *                                hardware. 0 instead of a function: the module stays until the next reset.
 *           Neither may unload its own module or wait for it.
 * \~korean  @brief 파일 범위에 KW_MODULE("name", version, init, exit);를 한 번 써서 이 모듈을 드라이버로 지정한다.
 *           int init(void)는 모듈을 로드하는 스레드에서 실행된다. 0이면 성공하며 음수 KW_E... 값이면 그 오류로 로드가 실패한다.
 *           그때까지 등록하거나 시작한 항목은 로더가 제거한다. void exit(void)는 언로드하는 스레드에서 실행되며 init()이 확보한
 *           자원을 돌려주고 타이머, 작업과 하드웨어를 멈춘다. 함수 대신 0을 지정하면 다음 리셋까지 모듈이 남는다. 두 함수 모두
 *           자기 모듈을 언로드하거나 기다리면 안 된다.
 */
#define KW_MODULE(name_, version_, init_, exit_) \
    const kw_mod_info_t kwm_info \
    __attribute__((used, section(".kwm.info"))) = { \
        name_, version_, KW_MOD_DRIVER, 0, 0, init_, exit_, 0 }

/**
 * \~english @brief KW_APP("name", version, main, stack_size, prio); at file scope, once: this module is a program.
 *           The same line in a source that includes kw/app.h also makes an application of the firmware.
 *             int main(int argc, char **argv)   its thread; argv[0] is the name of the module, argv[argc] is NULL. The return
 *             value,
 *                                or that of kw_app_exit(), is the exit code. When it ends, the other threads of the program are
 *                                ended.
 *             stack_size         bytes, a multiple of 16, at least KW_MOD_MIN_STACK
 *           prio               a constant below KW_CFG_PRIO_LEVELS, or KW_MOD_PRIO_DEFAULT A program can do without it: with a
 *                              plain main() these values are arguments of kw_add_module().
 * \~korean  @brief 파일 범위에 KW_APP("name", version, main, stack_size, prio);를 한 번 써서 이 모듈을 프로그램으로 지정한다.
 *           kw/app.h를 포함한 소스에 같은 행을 쓰면 펌웨어의 애플리케이션도 된다. int main(int argc, char **argv)는 프로그램
 *           스레드에서 실행되며 argv[0]은 모듈 이름이고 argv[argc]는 NULL이다. 반환값 또는 kw_app_exit()에 넘긴 값이 종료 코드다.
 *           이 스레드가 끝나면 프로그램의 다른 스레드도 종료된다. stack_size는 바이트 단위로 16의 배수이며 최소
 *           KW_MOD_MIN_STACK이다. prio는 KW_CFG_PRIO_LEVELS보다 작은 상수 또는 KW_MOD_PRIO_DEFAULT다. 이 매크로 없이 일반
 *           main()을 쓰면 해당 값들은 kw_add_module()의 인자가 된다.
 */
#ifdef KW_MODULE_BUILD
#define KW_APP(name_, version_, main_, stack_size_, prio_) \
    _Static_assert(sizeof(name_) > 1 && sizeof(name_) <= KW_MOD_NAME_LEN, "KW_APP: a name has 1 to 15 characters"); \
    _Static_assert((prio_) == KW_MOD_PRIO_DEFAULT || ((prio_) >= 0 && (prio_) < KW_CFG_PRIO_LEVELS), \
                   "KW_APP: the firmware has no such priority"); \
    const kw_mod_info_t kwm_info \
    __attribute__((used, section(".kwm.info"))) = { \
        name_, version_, KW_MOD_APP, prio_, stack_size_, 0, 0, main_ }
#endif

/**
 * \~english @brief KW_IMPORTED(fn): non-zero if the firmware provides the function fn, which the module declares with
 *           __attribute__((weak)): it then loads without it, too.
 *           The portable form of `if (fn)`.
 * \~korean  @brief KW_IMPORTED(fn)은 펌웨어가 함수 fn을 제공하면 0이 아닌 값이다.
 *           모듈이 __attribute__((weak))로 선언하면 함수가 없어도 로드된다. `if (fn)`의 이식 가능한 형태다.
 */
#define KW_IMPORTED(fn) \
    (__extension__({ extern void *const __kwi_##fn __attribute__((weak)); \
                     __kwi_##fn != (void *)0; }))

/**
 * \~english @brief Portable access to a variable of the firmware: KW_IMPORT_DATA(int, fw_var); at file scope, then
 *           KW_DATA(fw_var) wherever `fw_var` would be written.
 *           On Arm a plain `extern int fw_var;` works as well; on RISC-V the packer refuses it.
 * \~korean  @brief 펌웨어 변수에 이식성 있게 접근하려면 파일 범위에서 KW_IMPORT_DATA(int, fw_var);로 선언한 뒤 `fw_var`를 쓸
 *           곳마다 KW_DATA(fw_var)를 쓴다.
 *           Arm은 일반 `extern int fw_var;`도 동작하지만 RISC-V에서는 패커가 거부한다.
 */
#define KW_IMPORT_DATA(type, sym)   extern type *const __kwi_##sym
#define KW_DATA(sym)                (*__kwi_##sym)

/**
 * \~english @brief The address that the firmware itself has for the imported function `fn`, for use in code; in an initialiser
 *           write plain `fn`.
 *           On RISC-V the packer refuses plain `&fn` in code.
 * \~korean  @brief 가져온 함수 `fn`에 대해 펌웨어 자체에서 사용하는 주소다.
 *           코드에서 쓰며 초기화 식에는 `fn`을 그대로 적는다. RISC-V의 패커는 코드에서 `&fn`을 직접 쓰면 거부한다.
 */
#if defined(__riscv)
#define KW_IMPORT_ADDR(fn) \
    (__extension__({ extern void *const __kwi_##fn; (__typeof__(&fn))(uintptr_t)__kwi_##fn; }))
#else
#define KW_IMPORT_ADDR(fn)          (&(fn))
#endif

/* ---- loader and registry ---------------------------------------------------------------------------
 * 로더와 등록부 */
/**
 * \~english @brief kw_mod_status_t.state.
 *             LIVE     loaded; a program runs
 *             EXITED   a program whose main thread has ended; it stays until somebody has read its exit code
 *             STUCK    unloaded, but something of it may still run: its memory is kept until kw_mod_reap() or kw_mod_unload() can
 *                      free it
 *             BUSY     a thread is loading or unloading it right now
 * \~korean  @brief kw_mod_status_t.state의 상태다.
 *           LIVE는 로드된 상태로 프로그램이면 실행 중이다. EXITED는 메인 스레드가 끝난 프로그램으로 누군가 종료 코드를 읽을
 *           때까지 남는다. STUCK은 언로드했지만 일부 코드가 아직 실행될 수 있어 kw_mod_reap()이나 kw_mod_unload()가 해제할 수
 *           있을 때까지 메모리를 유지한다. BUSY는 스레드가 로드 또는 언로드 중인 상태다.
 */
enum { KW_MOD_STATE_LIVE = 1, KW_MOD_STATE_EXITED = 2, KW_MOD_STATE_STUCK = 3, KW_MOD_STATE_BUSY = 4 };

/**
 * \~english @brief Exit code of a program whose main thread ended without returning from main() or calling kw_app_exit().
 * \~korean  @brief 메인 스레드가 main()에서 반환하거나 kw_app_exit()을 호출하지 않고 종료된 프로그램의 종료 코드다.
 */
#define KW_MOD_KILLED       (-128)

/**
 * \~english @brief One module in the list of kw_mod_list().
 * \~korean  @brief kw_mod_list() 목록의 모듈 하나다.
 */
typedef struct kw_mod_status {
    char name[KW_MOD_NAME_LEN];
    void *base;             /**<
         * \~english @brief address of the image
         * \~korean  @brief 이미지 주소
         */
    uint32_t size;          /**<
         * \~english @brief bytes of its block: registry entry, image, bss; of a program also thread and stack
         * \~korean  @brief 등록 항목, 이미지, bss를 합친 블록의 바이트 수다.
         *           프로그램이면 스레드와 스택도 포함한다.
         */
    int32_t exit_code;      /**<
         * \~english @brief program: result of main() or kw_app_exit(); KW_MOD_KILLED until then
         * \~korean  @brief 프로그램에서는 main() 또는 kw_app_exit()의 결과이며 그전에는 KW_MOD_KILLED
         */
    uint16_t version;       /**<
         * \~english @brief of the file
         * \~korean  @brief 파일의 값
         */
    uint16_t refs;          /**<
         * \~english @brief pins: kw_mod_ref(), threads in kw_mod_wait()
         * \~korean  @brief kw_mod_ref()와 kw_mod_wait()에서 기다리는 스레드의 고정 참조 수
         */
    uint8_t type;           /**<
         * \~english @brief KW_MOD_DRIVER or KW_MOD_APP
         * \~korean  @brief KW_MOD_DRIVER 또는 KW_MOD_APP
         */
    uint8_t state;          /**<
         * \~english @brief KW_MOD_STATE_xxx
         * \~korean  @brief KW_MOD_STATE_xxx 상태
         */
} kw_mod_status_t;

/**
 * \~english @brief Give the loader its RAM.
 *           Every module gets one block of it, for its image, bss, stack and bookkeeping.
 *             mem, size   bytes; the region must be writable and executable, and belongs to the loader from now on. NULL and 0,
 *             with
 *                         KW_CFG_SYS_HEAP: the block of each module comes from the system heap, and there is no fixed share of
 *                         the
 *                         RAM for modules; all RAM of that heap must be executable then
 *           KW_OK; KW_EBUSY: modules are loaded; KW_EINVAL: the region is too small. Boot or thread context, after
 *           kw_kernel_init(), before every other call and while no load is in progress.
 * \~korean  @brief 로더에 RAM을 제공한다.
 *           각 모듈은 블록 하나를 받아 이미지, bss, 스택, 관리 정보에 쓴다. mem에서 시작하는 size 바이트 영역은 쓰기와 실행이
 *           가능해야 하며 이제부터 로더가 소유한다. KW_CFG_SYS_HEAP에서 NULL과 0을 넘기면 각 모듈이 시스템 힙에서 블록을 받아
 *           모듈용 RAM을 따로 고정하지 않는다. 이때 힙의 모든 RAM에서 실행할 수 있어야 한다. 성공하면 KW_OK, 모듈이 로드돼 있으면
 *           KW_EBUSY, 영역이 너무 작으면 KW_EINVAL을 반환한다. 부팅 중이나 스레드에서 kw_kernel_init() 뒤 다른 모든 호출보다
 *           먼저, 진행 중인 로드가 없을 때 호출한다.
 */
int kw_mod_init(void *mem, uint32_t size);

/**
 * \~english @brief State of one load in progress.
 *           The caller owns it and may read `miss`; the other fields are private.
 * \~korean  @brief 진행 중인 로드 한 건의 상태다.
 *           호출자가 소유하며 `miss`만 읽을 수 있다. 다른 필드는 내부용이다.
 */
struct kw_mod;
typedef struct kw_mod_loader {
    kw_mod_header_t hdr;
    struct kw_mod *mod;     /**<
         * \~english @brief block being filled; NULL before the header is complete
         * \~korean  @brief 채우는 중인 블록으로 헤더가 완성되기 전에는 NULL
         */
    uint32_t pos;           /**<
         * \~english @brief bytes of the file consumed
         * \~korean  @brief 지금까지 처리한 파일의 바이트 수
         */
    uint32_t crc;           /**<
         * \~english @brief of these bytes
         * \~korean  @brief 이 바이트들에 대한 값
         */
    uint32_t cur;           /**<
         * \~english @brief current addend of the fix-up units
         * \~korean  @brief 보정 단위의 현재 가산값
         */
    uint32_t miss;          /**<
         * \~english @brief key of the first import that this firmware does not have, or 0
         * \~korean  @brief 이 펌웨어에 없는 첫 번째 가져오기 심볼의 키 또는 0
         */
    int16_t error;          /**<
         * \~english @brief the first error; it stays
         * \~korean  @brief 처음 발생한 오류를 유지함
         */
    uint8_t half;           /**<
         * \~english @brief low byte of a unit that is split over two pieces
         * \~korean  @brief 두 조각에 걸친 보정 단위의 하위 바이트
         */
} kw_mod_loader_t;

/**
 * \~english @brief Streaming load, for files that arrive in pieces: the file is never stored, every byte goes to its final place.
 *           kw_mod_load_begin(), kw_mod_load_write() for the pieces in their order, kw_mod_load_end(). Several loads may be in
 *           progress at once, each with a loader object of its own.
 *
 *           Prepare `ld`, whatever it held. Any context.
 * \~korean  @brief 조각 단위로 도착하는 파일을 스트리밍 방식으로 로드한다.
 *           파일을 따로 저장하지 않고 각 바이트를 최종 위치에 바로 쓴다. kw_mod_load_begin(), 조각 순서대로 kw_mod_load_write(),
 *           마지막에 kw_mod_load_end()를 호출한다. 각각 별도의 로더 객체를 쓰면 여러 로드를 동시에 진행할 수 있다. 이전 내용과
 *           관계없이 `ld`를 준비한다. 모든 환경에서 호출할 수 있다.
 */
void kw_mod_load_begin(kw_mod_loader_t *ld);

/**
 * \~english @brief The next `len` bytes of the file, any number.
 *           KW_OK or the first error, see kw_mod_load_end(), which must be called in either case; after an error the data is
 *           ignored. The call that completes the header takes the memory of the module and answers KW_ENOMEM if there is none: it
 *           releases nothing, so call kw_mod_reap() before the load if programs that have ended are to make room. It does not
 *           wait. Thread context.
 * \~korean  @brief 파일의 다음 `len` 바이트를 넘긴다.
 *           길이는 자유다. KW_OK 또는 첫 오류를 반환한다. 결과와 무관하게 kw_mod_load_end()를 호출해야 하며 자세한 오류는 해당
 *           함수를 참고한다. 오류 뒤의 데이터는 무시한다. 헤더를 완성한 호출에서 모듈 메모리를 확보하며 없으면 KW_ENOMEM을
 *           반환한다. 메모리를 해제하지 않으므로 종료된 프로그램을 정리해 공간을 확보하려면 로드 전에 kw_mod_reap()을 호출한다.
 *           대기하지 않는다. 스레드에서 호출한다.
 */
int kw_mod_load_write(kw_mod_loader_t *ld, const void *data, uint32_t len);

/**
 * \~english @brief Flags of kw_mod_load_end().
 * \~korean  @brief kw_mod_load_end()의 플래그다.
 */
#define KW_MOD_COMMIT   1u  /**<
     * \~english @brief start the module; without it the load is abandoned
     * \~korean  @brief 모듈을 시작한다.
     *           없으면 로드를 포기한다.
     */
#define KW_MOD_DETACH   2u  /**<
     * \~english @brief program: nobody will call kw_mod_wait(); kw_mod_reap() releases it when it has ended
     * \~korean  @brief 프로그램에 kw_mod_wait()를 호출할 주체가 없으므로 종료 후 kw_mod_reap()이 해제한다.
     */

/**
 * \~english @brief End a load: check the file and start the module.
 *           `ld` is used up afterwards.
 *             flags        KW_MOD_COMMIT, with KW_MOD_DETACH or without
 *             argc, argv   arguments of a program behind its name, copied to its stack; argv may be NULL if argc is 0
 *           KW_OK: the module is LIVE. Otherwise nothing of it stays loaded, except as noted for init():
 *             KW_ENOEXEC   not a module file, truncated or damaged
 *             KW_EVERSION  built for another CPU kind or module format
 *             KW_ENOSYM    undamaged, but it needs a symbol that this firmware does not export with that declaration; ld->miss is
 *                          the key, which `kwmod.py info` and the key files of the firmware list
 *             KW_ENOMEM    no block of that size is free
 *             KW_EEXIST    a module of this name is loaded
 *             KW_EINVAL    abandoned; the arguments do not fit the stack, or leave less than the firmware needs for a thread
 *                          (KW_ARCH_STACK_MIN_WORDS: with FPU and stack guard more than KW_MOD_MIN_STACK); the firmware has no
 *                          such priority; init() returned a positive value
 *           other        the negative value of init(). If something that the failed init() started cannot be ended, the block
 *                        stays listed as STUCK A program is LIVE before main() starts, even if main() runs before this call
 *                        returns; it cannot be unloaded until then. Thread context, no lock is held while init() runs. A module
 *                        whose loading thread is killed in this call cannot be unloaded before the next reset; the same holds for
 *                        kw_mod_unload().
 * \~korean  @brief 파일을 검사하고 모듈을 시작해 로드를 끝낸다.
 *           이후 `ld`는 다시 쓸 수 없다. flags는 KW_MOD_COMMIT이며 KW_MOD_DETACH를 추가할 수 있다. argc와 argv는 프로그램 이름
 *           뒤에 올 인자로 스택에 복사한다. argc가 0이면 argv는 NULL이어도 된다. KW_OK이면 모듈은 LIVE다. 그 밖에는 init()에 관한
 *           예외를 빼고 로드된 내용이 남지 않는다. KW_ENOEXEC는 모듈 파일이 아니거나 잘리거나 손상된 경우다. KW_EVERSION은 다른
 *           CPU 종류 또는 모듈 형식으로 빌드한 경우다. KW_ENOSYM은 정상 파일이지만 필요한 심볼을 이 펌웨어가 해당 선언으로
 *           내보내지 않는 경우다. ld->miss가 그 키이며 `kwmod.py info`와 펌웨어 키 파일에도 표시된다. KW_ENOMEM은 해당 크기의 빈
 *           블록이 없는 경우다. KW_EEXIST는 같은 이름의 모듈이 로드돼 있는 경우다. KW_EINVAL은 로드를 포기했거나, 인자가 스택에
 *           들어가지 않거나, 남은 공간이 펌웨어에서 스레드에 필요한 크기(KW_ARCH_STACK_MIN_WORDS, FPU와 스택 가드를 쓰면
 *           KW_MOD_MIN_STACK보다 큼)에 못 미치거나, 해당 우선순위가 없거나, init()이 양수를 반환한 경우다. 그 밖에는 init()이
 *           반환한 음수다. 실패한 init()이 시작한 작업을 종료할 수 없으면 블록이 STUCK으로 남는다. 프로그램은 main() 전에 LIVE가
 *           되며 그때까지 언로드할 수 없다. main()이 이 호출의 반환 전에 실행돼도 마찬가지다. 스레드에서 호출하며 init()이
 *           실행되는 동안에는 잠금을 잡지 않는다. 이 호출 도중 로드하는 스레드가 강제 종료되면 해당 모듈은 다음 리셋까지 언로드할
 *           수 없다. kw_mod_unload()에도 같은 규칙이 적용된다.
 */
int kw_mod_load_end(kw_mod_loader_t *ld, uint32_t flags, int argc, char *const argv[]);

/**
 * \~english @brief kw_mod_reap(), then the three calls above for a complete file of `size` bytes in memory, with KW_MOD_COMMIT.
 *           The file is not needed afterwards.
 * \~korean  @brief 메모리에 있는 `size` 바이트의 완전한 파일에 대해 kw_mod_reap()을 호출하고 위 세 함수를 KW_MOD_COMMIT으로
 *           실행한다.
 *           이후에는 파일이 필요 없다.
 */
int kw_mod_load(const void *file, uint32_t size, int argc, char *const argv[]);

/**
 * \~english @brief Unload the module `name`.
 *           A driver: its device drivers are unregistered, then exit() is called; a program: its threads are ended. Then
 *           everything that still leads into its block is removed: device drivers, callbacks, timers, jobs and lists of triggers,
 *           work, shell commands, threads, device references, open files. The same goes for the blocks that it has from
 *           kw_malloc(), which gives it no more from here on. Then all its memory is freed.
 *             KW_EINVAL    no such module, or the caller is a thread of it
 *             KW_EBUSY     it is pinned, or being loaded or unloaded, or a driver without exit(), or one of its devices is in
 *                          use. Nothing has changed. Or a thread has the lock of the class of a device longer than
 *                          KW_CFG_MOD_KILL_WAIT_MS: the module stays, its devices have stopped (kw_driver_unregister()); call
 *                          again
 *           KW_ETIMEOUT  a thread, a work handler or a function of a trigger of it did not end within KW_CFG_MOD_KILL_WAIT_MS,
 *                        for example because the thread holds a mutex. The module is STUCK: call again later Thread context.
 * \~korean  @brief 모듈 `name`을 언로드한다.
 *           드라이버는 장치 드라이버 등록을 해제한 뒤 exit()을 호출하고 프로그램은 스레드를 종료한다. 이어서 해당 블록을 계속
 *           참조하는 장치 드라이버, 콜백, 타이머, 트리거의 작업과 목록, 큐 작업, 셸 명령, 스레드, 장치 참조, 열린 파일을 모두
 *           제거한다. kw_malloc()으로 받은 블록도 같은 방식으로 처리하며 이때부터 새 블록을 주지 않는다. 그런 다음 메모리를 모두
 *           해제한다. 모듈이 없거나 호출자가 해당 모듈의 스레드이면 KW_EINVAL이다. 고정 참조가 있거나 로드 또는 언로드 중이거나
 *           exit()이 없는 드라이버이거나 소속 장치가 사용 중이면 아무것도 바꾸지 않고 KW_EBUSY를 반환한다. 스레드가 장치 클래스
 *           잠금을 KW_CFG_MOD_KILL_WAIT_MS보다 오래 잡아도 KW_EBUSY다. 이때는 모듈이 남고 장치는
 *           정지했으므로(kw_driver_unregister()) 다시 호출한다. 스레드가 mutex를 잡고 있는 등의 이유로 스레드, 작업 핸들러,
 *           트리거 함수가 KW_CFG_MOD_KILL_WAIT_MS 안에 끝나지 않으면 KW_ETIMEOUT이다. 모듈이 STUCK 상태이므로 나중에 다시
 *           호출한다. 스레드에서 호출한다.
 */
int kw_mod_unload(const char *name);

/**
 * \~english @brief The same for the module whose block starts at `base` (kw_mod_base()), which the caller has pinned once with
 *           kw_mod_ref(base, 1), so that the block cannot be released and used again meanwhile.
 *           This call gives the pin back, whatever the result. For the recovery after a crash (kw/recovery.h). A program is ended
 *           although somebody waits for it: its threads are ended, and kw_mod_wait() stores KW_MOD_KILLED. Results of
 *           kw_mod_unload(); KW_EBUSY also if another pin was not given back within KW_CFG_MOD_KILL_WAIT_MS. Thread context.
 * \~korean  @brief `base`(kw_mod_base())에서 블록이 시작되는 모듈을 같은 방식으로 언로드한다.
 *           그사이에 블록이 해제되어 재사용되지 않도록 호출자가 kw_mod_ref(base, 1)로 한 번 고정해 두어야 한다. 이 호출은 결과와
 *           무관하게 해당 고정을 해제한다. 비정상 종료 후 복구용이다(kw/recovery.h). 기다리는 주체가 있어도 프로그램의 스레드를
 *           종료하고 kw_mod_wait()에 KW_MOD_KILLED를 기록한다. 반환값은 kw_mod_unload()와 같으며 KW_CFG_MOD_KILL_WAIT_MS 안에
 *           다른 고정 참조가 해제되지 않아도 KW_EBUSY를 반환한다. 스레드에서 호출한다.
 */
int kw_mod_unload_base(const void *base);

/**
 * \~english @brief Wait until the program `name` has ended, and release it.
 *             code      receives its exit code; may be NULL
 *           timeout   ticks, KW_NO_WAIT or KW_FOREVER KW_OK; KW_EINVAL: no such program, or the caller is a thread of it;
 *                     KW_ETIMEOUT; KW_EAGAIN: it still runs (KW_NO_WAIT). If the call that loads it has not returned yet,
 *                     kw_mod_reap() releases it later. Several threads may wait, and all get the code. While somebody waits the
 *                     program is pinned: a waiting thread must not be killed. Thread context.
 * \~korean  @brief 프로그램 `name`이 끝날 때까지 기다린 뒤 해제한다.
 *           code는 종료 코드를 받으며 NULL이어도 된다. timeout은 tick 수, KW_NO_WAIT 또는 KW_FOREVER다. 성공하면 KW_OK,
 *           프로그램이 없거나 호출자가 해당 프로그램의 스레드이면 KW_EINVAL, 시간이 다 되면 KW_ETIMEOUT, KW_NO_WAIT에서 아직 실행
 *           중이면 KW_EAGAIN을 반환한다. 로드하는 호출이 아직 반환하지 않았으면 나중에 kw_mod_reap()이 해제한다. 여러 스레드가
 *           기다려도 되며 모두 종료 코드를 받는다. 대기자가 있는 동안 프로그램이 고정되므로 대기 스레드를 강제 종료하면 안 된다.
 *           스레드에서 호출한다.
 */
int kw_mod_wait(const char *name, int *code, uint32_t timeout);

/**
 * \~english @brief Copy the state of the loaded modules, newest first, at most `max`.
 *           Returns the number of entries written to `buf`. Any context; interrupts are masked meanwhile.
 * \~korean  @brief 로드된 모듈의 상태를 최신순으로 최대 `max`개 복사한다.
 *           `buf`에 쓴 항목 수를 반환한다. 모든 환경에서 호출할 수 있고 복사하는 동안 인터럽트를 막는다.
 */
uint32_t kw_mod_list(kw_mod_status_t *buf, uint32_t max);

/**
 * \~english @brief Release detached programs that have ended, and try once more to release every STUCK block.
 *           A block in which the calling thread lives is left alone. kw_mod_load(), kw_fs_load_module() and the shell command
 *           insmod call it first, and the shell before each prompt. Thread context; it may wait KW_CFG_MOD_KILL_WAIT_MS per
 *           program.
 * \~korean  @brief 분리된 프로그램 중 종료된 것을 해제하고 모든 STUCK 블록의 해제를 한 번 더 시도한다.
 *           호출 스레드가 있는 블록은 건드리지 않는다. kw_mod_load(), kw_fs_load_module()과 셸 명령 insmod는 먼저 이 함수를
 *           호출하고 셸은 프롬프트를 표시하기 전에 매번 호출한다. 스레드에서 호출하며 프로그램마다 KW_CFG_MOD_KILL_WAIT_MS만큼
 *           기다릴 수 있다.
 */
void kw_mod_reap(void);

/**
 * \~english @brief Pin (delta 1) or unpin (delta -1) the module whose memory contains `addr`.
 *           A pinned module is neither unloaded nor released: for code of the firmware that uses an object or a function of a
 *           module without being registered with anybody. KW_OK; KW_EINVAL: `addr` is not in the memory of a module, there is no
 *           pin to remove, or another delta; KW_EBUSY: the module is starting or going, or has 65535 pins. Any context.
 * \~korean  @brief 메모리에 `addr`가 속한 모듈의 고정 참조를 추가(delta 1)하거나 제거(delta -1)한다.
 *           고정된 모듈은 언로드하거나 해제하지 않는다. 별도 등록 없이 모듈의 객체나 함수를 쓰는 펌웨어 코드에서 사용한다.
 *           성공하면 KW_OK다. `addr`가 모듈 메모리 안에 없거나 제거할 고정 참조가 없거나 delta가 다른 값이면 KW_EINVAL이다.
 *           모듈이 시작 또는 종료 중이거나 고정 참조가 65535개면 KW_EBUSY다. 모든 환경에서 호출할 수 있다.
 */
int kw_mod_ref(const void *addr, int delta);

/**
 * \~english @brief Address of the block of the module whose memory contains `addr`, or NULL.
 *           It identifies a module: the purge functions get the same address as `lo`. It is a multiple of 8, and the answer is
 *           the same from before init() until the block is freed, whatever the state of the module. Any context.
 * \~korean  @brief 메모리에 `addr`가 속한 모듈의 블록 주소 또는 NULL을 반환한다.
 *           이 주소는 모듈을 식별하며 정리 함수는 같은 주소를 `lo`로 받는다. 주소는 8의 배수로 init() 전부터 블록이 해제될 때까지
 *           모듈 상태와 관계없이 같다. 모든 환경에서 호출할 수 있다.
 */
const void *kw_mod_base(const void *addr);

/**
 * \~english @brief The block of the module that the thread belongs to: its object or its stack lies in the memory of the module,
 *           the blocks of kw_malloc() included.
 *           NULL: a thread of the firmware. The entry function does not tell: the main thread of a program starts in the loader.
 *           Any context.
 * \~korean  @brief 스레드가 속한 모듈의 블록이다.
 *           스레드 객체나 스택이 모듈 메모리(kw_malloc() 블록 포함)에 있어야 한다. 펌웨어 스레드면 NULL이다. 프로그램의 메인
 *           스레드는 로더에서 시작하므로 진입 함수로 소속을 알 수 없다. 모든 환경에서 호출할 수 있다.
 */
const void *kw_mod_thread_base(const kw_thread_t *t);

/**
 * \~english @brief End the calling thread.
 *           In the main thread of a program, `code` becomes the exit code of the program, which ends with this thread; in any
 *           other thread, only that thread ends and `code` is not looked at. Modules call it by the name kw_app_exit()
 *           (kw/app.h). Does not return. Thread context.
 * \~korean  @brief 호출한 스레드를 종료한다.
 *           프로그램의 메인 스레드이면 `code`가 프로그램의 종료 코드가 되고 이 스레드와 함께 프로그램이 끝난다. 다른 스레드에서는
 *           해당 스레드만 끝나고 `code`는 무시한다. 모듈은 kw_app_exit()라는 이름으로 호출한다(kw/app.h). 반환하지 않는다.
 *           스레드에서 호출한다.
 */
void kw_mod_exit(int code);

/**
 * \~english @brief Bytes that are free for modules; one block may get less.
 *           Any context.
 * \~korean  @brief 모듈에 쓸 수 있는 빈 바이트 수다.
 *           한 블록에 할당 가능한 크기는 더 작을 수 있다. 모든 환경에서 호출할 수 있다.
 */
uint32_t kw_mod_free_bytes(void);
#if KW_CFG_MEM_STATS
/**
 * \~english @brief The heap made of the memory that kw_mod_init() was given, for kw_heap_marks().
 *           NULL before that call, and when modules live in the system heap. For the firmware only: nobody else may allocate
 *           there. Any context.
 * \~korean  @brief kw_heap_marks()용으로 kw_mod_init()에 넘긴 메모리로 만든 힙이다.
 *           그 호출 전이나 모듈이 시스템 힙에 있을 때는 NULL이다. 펌웨어 전용이며 다른 곳에서 이 힙에 할당하면 안 된다. 모든
 *           환경에서 호출할 수 있다.
 */
kw_heap_t *kw_mod_arena(void);
#endif

/* ---- modules in files (KW_CFG_FS) ------------------------------------------------------------------
 * 파일로 저장된 모듈(KW_CFG_FS) */
struct kw_fs;
/**
 * \~english @brief Called for a file that could not be loaded.
 *             ctx     from the caller of kw_fs_load_modules()
 *             path    of the file, only valid during the call
 *             error   KW_E... value of the file system or of the loader
 *             key     the missing import if error is KW_ENOSYM, else 0
 * \~korean  @brief 로드하지 못한 파일에 대해 호출한다.
 *           ctx는 kw_fs_load_modules() 호출자가 넘긴 값이다. path는 파일 경로로 호출 중에만 유효하다. error는 파일 시스템 또는
 *           로더의 KW_E... 값이다. key는 error가 KW_ENOSYM이면 누락된 가져오기 심볼의 키이며 아니면 0이다.
 */
typedef void (*kw_mod_report_fn)(void *ctx, const char *path, int error, uint32_t key);

/**
 * \~english @brief Load the module file `path`, as the calls above do.
 *           kw_mod_reap() runs before the file is opened.
 *             flags, argc, argv   see kw_mod_load_end()
 *           key                 receives the missing import for KW_ENOSYM, else 0; may be NULL KW_OK, or the error of the file
 *                               system or of the loader. Thread context; the file object is on the caller's stack
 *                               (KW_CFG_FS_CACHE and about 250 bytes).
 * \~korean  @brief 위 함수들과 같은 방식으로 모듈 파일 `path`를 로드한다.
 *           파일을 열기 전에 kw_mod_reap()을 실행한다. flags, argc, argv는 kw_mod_load_end()를 참고한다. key는 KW_ENOSYM이면
 *           누락된 심볼의 키를, 아니면 0을 받으며 NULL이어도 된다. KW_OK 또는 파일 시스템이나 로더의 오류를 반환한다. 스레드에서
 *           호출한다. 파일 객체는 호출자의 스택에 둔다(KW_CFG_FS_CACHE에 약 250바이트 추가).
 */
int kw_fs_load_module(struct kw_fs *fs, const char *path, uint32_t flags, int argc, char *const argv[], uint32_t *key);

/**
 * \~english @brief Load every *.kwm of the directory `dir`, for example at start-up; programs are started detached, without
 *           arguments.
 *           A file that is refused does not stop the others.
 *             report, ctx   report(ctx, ...) is called for each refused file; report may be NULL
 *           Nothing is loaded, and the result is 0, when the request for this start says KW_BOOT_REQ_NO_MODULES (kw/boot.h) or
 *           kw_recovery_level() is not KW_RECOVERY_NORMAL (kw/recovery.h): a loaded module may be why the system does not stay
 *           up. Returns the number of refused files, or a negative KW_E... value if the directory cannot be read. Thread context;
 *           about 200 bytes and 2 * KW_CFG_FS_NAME_MAX of stack more than kw_fs_load_module().
 * \~korean  @brief 시작할 때 등 디렉터리 `dir`의 모든 *.kwm 파일을 로드한다.
 *           프로그램은 인자 없이 분리된 상태로 시작한다. 한 파일이 거부돼도 다른 파일은 계속 처리한다. 거부된 파일마다
 *           report(ctx, ...)를 호출한다. report는 NULL이어도 된다. 이번 부팅 요청에 KW_BOOT_REQ_NO_MODULES(kw/boot.h)가 있거나
 *           kw_recovery_level()이 KW_RECOVERY_NORMAL(kw/recovery.h)이 아니면 아무것도 로드하지 않고 0을 반환한다. 로드한 모듈
 *           때문에 시스템이 계속 멈출 수 있기 때문이다. 거부된 파일 수를 반환하며 디렉터리를 읽을 수 없으면 음수 KW_E... 값을
 *           반환한다. 스레드에서 호출하며 kw_fs_load_module()보다 스택이 약 200바이트와 2 * KW_CFG_FS_NAME_MAX만큼 더 필요하다.
 */
int kw_fs_load_modules(struct kw_fs *fs, const char *dir, kw_mod_report_fn report, void *ctx);

/* ---- shell commands (KW_CFG_SHELL) -----------------------------------------------------------------
 * 셸 명령(KW_CFG_SHELL) */
/**
 * \~english @brief Add the shell commands insmod, rmmod and lsmod and, with a file system, load and run.
 *           fs   where `load` and `run` find their files, or NULL It may be called again, for example when the file system has
 *                been mounted: only the missing commands are added. KW_OK, or KW_EEXIST: the name of a command is taken; those
 *                before it are there. Thread or boot context, one caller at a time.
 * \~korean  @brief 셸 명령 insmod, rmmod, lsmod를 추가하며 파일 시스템이 있으면 load와 run도 추가한다.
 *           fs는 `load`와 `run`이 파일을 찾을 파일 시스템 또는 NULL이다. 파일 시스템을 마운트한 뒤처럼 다시 호출해도 되며 없는
 *           명령만 추가한다. 성공하면 KW_OK다. 명령 이름이 이미 쓰이면 KW_EEXIST를 반환하며 그 앞의 명령은 추가된 상태다. 스레드
 *           또는 부팅 중에 한 번에 한 호출자만 사용한다.
 */
int kw_mod_shell_init(struct kw_fs *fs);

#ifdef __cplusplus
}
#endif
#endif /* KW_MODULE_H / KW_MODULE_H 끝 */
