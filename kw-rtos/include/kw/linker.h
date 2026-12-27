/**
 * @file
 * \~english @brief What the link does with functions, objects and sections: KW_THIN for functions that are one jump, the
 *           attributes that place an object in a section of arch/common/image.ld.in, and the symbols that this script
 *           defines.
 *           The last two are for architecture code, start code and an application that hands unused memory to an allocator or to
 *           the module loader.
 * \~korean  @brief 링크 과정에서 함수, 객체, 섹션을 처리하는 방법을 정의한다.
 *           한 번 점프하는 함수용 KW_THIN, 객체를 arch/common/image.ld.in의 섹션에 배치하는 속성, 이 스크립트가 정의하는 심볼을
 *           제공한다. 뒤의 두 가지는 아키텍처 코드, 시작 코드, 남는 메모리를 할당기나 모듈 로더에 넘기는 앱에서 쓴다.
 */
#ifndef KW_LINKER_H
#define KW_LINKER_H

#include <stdint.h>
#include <kw/kw_config.h>

/**
 * \~english @brief Keep although no C code refers to it: a function that only assembly calls, an object that only a test or a
 *           debugger reads.
 *           Without it link-time optimisation removes the object. Goes in front of the definition. The linker may still drop the
 *           section of an object that nothing refers to; the build (scripts/kwcheck.py) stops when that happens.
 * \~korean  @brief 어셈블리에서만 호출하는 함수나 테스트 또는 디버거만 읽는 객체처럼 C 코드에서 참조하지 않아도 유지한다.
 *           없으면 링크 시간 최적화가 객체를 제거한다. 정의 앞에 붙인다. 그래도 링커가 아무도 참조하지 않는 객체의 섹션을 버릴 수
 *           있으며 이때는 빌드가 중단된다(scripts/kwcheck.py).
 */
#define KW_USED __attribute__((used))

/**
 * \~english @brief KW_THIN: in front of a function that does nothing but one jump or a few instructions, such as the class
 *           functions that jump through the table of the device (kw/drivers/<class>.h).
 *           Built-in code gets the body in place: no call, no frame. A loadable module calls the real function, so that it
 *           compiles no table of the firmware into its code. The header has the prototype once for both views, and the body for
 *           built-in code:
 *
 *               KW_THIN int kw_x_go(const struct kw_device *dev);
 *               #ifndef KW_MODULE_BUILD
 *               KW_THIN int kw_x_go(const struct kw_device *dev) { return KW_API(dev, struct kw_x_ops)->go(dev); }
 *               #endif
 *
 *           One source file of the firmware makes the real function out of the same text (C11 6.7.4p7), with
 *
 *               extern inline __typeof__(kw_x_go) kw_x_go;
 *
 *           Without that line an image where somebody takes the address of the function does not link.
 * \~korean  @brief KW_THIN은 장치 테이블을 통해 점프하는 클래스 함수(kw/drivers/<class>.h)처럼 점프 한 번 또는 명령어 몇 개만
 *           실행하는 함수 앞에 붙인다.
 *           내장 코드에서는 본문이 그 자리에 들어가 호출이나 스택 프레임이 없다. 동적 로드 모듈은 실제 함수를 호출하므로 펌웨어
 *           테이블을 자기 코드에 넣지 않는다. 헤더에는 두 경우에 공통으로 쓰는 원형을 한 번 선언하고 내장 코드용 본문을 둔다.
 *           KW_THIN int kw_x_go(const struct kw_device *dev)를 선언한 뒤 #ifndef KW_MODULE_BUILD와 #endif 사이에 KW_THIN int
 *           kw_x_go(const struct kw_device *dev) { return KW_API(dev, struct kw_x_ops)->go(dev); }를 둔다. 펌웨어 소스 파일
 *           하나에서 extern inline __typeof__(kw_x_go) kw_x_go;로 같은 코드에서 실제 함수를 만든다(C11 6.7.4p7). 이 줄이 없으면
 *           함수 주소를 가져가는 이미지가 링크되지 않는다.
 */
#ifdef KW_MODULE_BUILD
#define KW_THIN
#else
#define KW_THIN inline __attribute__((always_inline))
#endif

#if KW_CFG_SIM_BUS                      /* host: the object format has its own section rules
                                         * 호스트에서는 객체 파일 형식 자체의 섹션 규칙을 따른다. */
#define KW_NOINIT
#define KW_RETAINED
#define KW_ARCH_SHARED_DATA
#else

/**
 * \~english @brief A section without contents.
 *           The compiler would mark it as one with contents, and the linker would drop an initial value without a word. The text
 *           ends the .section directive of the compiler early, with the type "nobits", and turns the rest of the line into a
 *           comment: now the assembler refuses a value other than 0.
 * \~korean  @brief 내용이 없는 섹션이다.
 *           그대로 두면 컴파일러가 내용 있는 섹션으로 표시하고 링커가 초기값을 경고 없이 버린다. 이 텍스트는 컴파일러의 .section
 *           지시문을 "nobits" 타입으로 일찍 끝내고 줄의 나머지를 주석으로 바꾼다. 이제 어셈블러가 0 이외의 값을 거부한다.
 */
#if defined(__riscv)
#define KW_NOBITS(name)      __attribute__((section(name ",\"aw\",@nobits#")))
#else
#define KW_NOBITS(name)      __attribute__((section(name ",\"aw\",%nobits@")))
#endif

/**
 * \~english @brief Start code neither loads nor clears the object: stacks, module arena, bounce buffers.
 *           Its first contents are whatever the RAM holds. Goes in front of a definition without an initial value; with one the
 *           assembler stops ("attempt to store non-zero value").
 * \~korean  @brief 시작 코드가 객체를 로드하거나 지우지 않는다.
 *           스택, 모듈 메모리 영역, 바운스 버퍼에 쓴다. 처음에는 RAM에 있던 내용이 그대로 남는다. 초기값 없는 정의 앞에 붙인다.
 *           초기값이 있으면 어셈블러가 "attempt to store non-zero value"로 중단한다.
 */
#define KW_NOINIT            KW_NOBITS(".kw_noinit")

/**
 * \~english @brief Like KW_NOINIT, for what the program wants to find again after a reset without loss of power, if the chip
 *           keeps its RAM then.
 *           The linker keeps it out of the last KW_BOOT_LOADER_DATA_SIZE bytes of data RAM, which every start overwrites. The
 *           object needs a check value of its own: after power-on it holds random bits, and another image may have had something
 *           else at its address.
 * \~korean  @brief KW_NOINIT처럼 동작한다.
 *           전원이 끊기지 않은 리셋에서 칩이 RAM을 유지할 때 프로그램이 다시 찾을 데이터에 쓴다. 링커는 부팅할 때마다 덮어쓰는
 *           데이터 RAM 끝의 KW_BOOT_LOADER_DATA_SIZE바이트를 피해서 배치한다. 전원을 켠 직후에는 임의의 비트가 들어 있고 다른
 *           이미지가 같은 주소에 다른 것을 뒀을 수도 있으므로 객체 자체에 검증값이 필요하다.
 */
#define KW_RETAINED          KW_NOBITS(".kw_noinit.retained")

/**
 * \~english @brief Architecture code only: words that all cores see uncached.
 *           Zeroed by core 0 before another core runs. Goes in front of a definition without an initial value; the assembler
 *           refuses one other than 0.
 * \~korean  @brief 아키텍처 코드 전용이다.
 *           모든 코어가 캐시를 거치지 않고 보는 워드다. 다른 코어가 실행되기 전에 코어 0이 0으로 지운다. 초기값 없는 정의 앞에
 *           붙이며 0 이외의 초기값은 어셈블러가 거부한다.
 */
#define KW_ARCH_SHARED_DATA  KW_NOBITS(".kw_shared")

/**
 * \~english @brief Only the ADDRESSES of these symbols mean something; none may be read as a variable.
 *           An end is the first address behind the range. They are fixed by the link, so they may be used in any context.
 * \~korean  @brief 이 심볼들은 주소만 의미가 있으므로 변수처럼 읽으면 안 된다.
 *           끝은 범위 바로 다음의 첫 주소다. 링크할 때 정해져 어떤 실행 문맥에서도 쓸 수 있다.
 */
extern const uint8_t  __kw_image_start[], __kw_image_end[];   /**<
     * \~english @brief raw load image
     * \~korean  @brief 가공하지 않은 로드 이미지
     */
extern const uint32_t __kw_data_load[];                       /**<
     * \~english @brief initial values of .data in the load image
     * \~korean  @brief 로드 이미지에 있는 .data 초기값
     */
extern uint32_t __kw_data_start[], __kw_data_end[];           /**<
     * \~english @brief .data at run time
     * \~korean  @brief 실행 시점의 .data
     */
extern uint32_t __kw_bss_start[], __kw_bss_end[];             /**<
     * \~english @brief cleared by core 0 at start
     * \~korean  @brief 시작할 때 코어 0이 지운다.
     */
extern uint32_t __kw_shared_start[], __kw_shared_end[];       /**<
     * \~english @brief KW_ARCH_SHARED_DATA, cleared by core 0 at start
     * \~korean  @brief 시작할 때 코어 0이 지우는 KW_ARCH_SHARED_DATA
     */
extern uint8_t  __kw_hstack_start[], __kw_hstack_end[];       /**<
     * \~english @brief handler stacks of all cores, core 0 first
     * \~korean  @brief 코어 0부터 순서대로 놓인 모든 코어의 핸들러 스택
     */
#if !KW_CFG_SYS_HEAP                    /* else the system heap has it: kw_malloc()
                                         * 그 외에는 시스템 힙이 사용한다(kw_malloc()). */
extern uint8_t  __kw_code_free_start[], __kw_code_free_end[]; /**<
     * \~english @brief rest of code RAM, area of the loader included
     * \~korean  @brief 로더 영역을 포함한 나머지 코드 RAM
     */
extern uint8_t  __kw_data_free_start[], __kw_data_free_end[]; /**<
     * \~english @brief rest of data RAM, below the crash record if there is one
     * \~korean  @brief 나머지 데이터 RAM으로 크래시 기록이 있으면 그 아래에 있다.
     */
/**
 * \~english @brief With KW_CFG_CRASH_RECORD a second piece of free data RAM, the last KW_BOOT_LOADER_DATA_SIZE bytes; empty
 *           without it.
 *           Every start overwrites it: not for anything that must survive a reset. Nothing uses it unless the application does,
 *           for example as a heap of its own (kw_heap_init()) or as the memory of the module loader.
 * \~korean  @brief KW_CFG_CRASH_RECORD를 켜면 두 번째 빈 데이터 RAM 구간이 생긴다.
 *           마지막 KW_BOOT_LOADER_DATA_SIZE바이트이며 옵션을 끄면 빈 범위다. 매번 부팅할 때 덮어쓰므로 리셋 뒤에 유지할 데이터는
 *           두면 안 된다. 앱에서 자체 힙(kw_heap_init())이나 모듈 로더 메모리 등으로 쓰지 않는 한 아무도 사용하지 않는다.
 */
extern uint8_t  __kw_data_top_start[], __kw_data_top_end[];
#ifdef KW_DT_SHARED_RAM_BASE
extern uint8_t  __kw_shared_free_start[], __kw_shared_free_end[]; /**<
     * \~english @brief rest of the uncached RAM, a region of its own
     * \~korean  @brief 독립 영역인 비캐시 RAM의 나머지 부분
     */
#endif
#endif
extern uint8_t  __kw_boot_share[];                            /**<
     * \~english @brief boot share block: the base of data RAM
     * \~korean  @brief 데이터 RAM 시작에 있는 부팅 공유 블록
     */
#endif

#endif /* KW_LINKER_H / KW_LINKER_H 헤더 가드 끝. */
