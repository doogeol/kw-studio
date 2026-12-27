/**
 * @file
 * \~english @brief kw-rtos log: messages of a running firmware, stored in a ring and output later by the system work queue.
 *
 *               KW_LOG_WRN("uart%u: %u bytes lost", index, count);
 *
 *           KW_LOG_ERR(), KW_LOG_WRN(), KW_LOG_INF(), KW_LOG_DBG(): record a message. The first argument is a string literal in
 *           the form of printf WITHOUT a line feed. 0 to 7 arguments follow, each an integer or a pointer of at most 32 bits; a
 *           wider one is a compile error. The conversions are %d %i %u %x %X %c %p %s %%, with NO length modifier: an argument of
 *           type long or unsigned long, which int32_t and uint32_t are on some compilers, is checked as int or unsigned, so one
 *           spelling compiles for target and host. %s is only for a string that lives as long as the image: the chip stores the
 *           pointer. The compiler checks the arguments against the format.
 *
 *           A call above the limit of the file compiles to nothing. Any other costs a function call and 8 + 4 x arguments bytes
 *           of the ring. The limit is the smaller of KW_CFG_LOG_LEVEL and KW_LOG_LEVEL, which a source may define before this
 *           include. In a module the limit is KW_LOG_LEVEL alone, default 0, and the texts are loaded with the module.
 *
 *           Context: any, on any core, also with interrupts masked or a spinlock held; it takes the log's own spinlock only,
 *           never the kernel lock, and never blocks. NOT in a fault handler, in a handler more urgent than
 *           KW_CFG_KERNEL_IRQ_PRIO, in kernel/ or in arch/. With KW_CFG_LOG_SYNC the call also outputs, where kw_drv_can_block()
 *           is 1.
 * \~korean  @brief kw-rtos 로그는 실행 중인 펌웨어의 메시지를 링에 저장했다가 시스템 작업 큐에서 출력한다.
 *           KW_LOG_WRN("uart%u: %u bytes lost", index, count)처럼 쓴다. KW_LOG_ERR(), KW_LOG_WRN(), KW_LOG_INF(), KW_LOG_DBG()로
 *           메시지를 기록한다. 첫 인자는 줄바꿈 없는 printf 형식의 문자열 리터럴이다. 뒤에 인자를 0~7개 붙이며 각각 최대 32비트
 *           정수 또는 포인터다. 더 넓으면 컴파일 오류다. 변환은 길이 지정자 없이 %d %i %u %x %X %c %p %s %%를 쓴다. 일부
 *           컴파일러에서 int32_t와 uint32_t에 해당하는 long, unsigned long 인자는 int, unsigned로 검사해 같은 표기로 타깃과
 *           호스트에서 컴파일된다. 칩은 포인터를 저장하므로 %s는 이미지 수명 내내 유효한 문자열에만 쓴다. 컴파일러가 서식과
 *           인자를 대조한다. 파일의 한도를 넘는 호출은 컴파일 결과에 남지 않는다. 그 외에는 함수 호출 한 번과 링의 8 + 4 × 인자
 *           수 바이트가 든다. 한도는 KW_CFG_LOG_LEVEL과 이 헤더를 포함하기 전에 소스가 정의할 수 있는 KW_LOG_LEVEL 중 작은
 *           값이다. 모듈에서는 KW_LOG_LEVEL만 적용하고 기본값은 0이며 텍스트는 모듈과 함께 로드된다. 모든 코어의 모든 문맥에서
 *           호출할 수 있으며 인터럽트를 마스킹했거나 스핀락을 잡고 있어도 된다. 로그 전용 스핀락만 잡고 커널 잠금은 잡지 않으며
 *           블록하지 않는다. 단, 폴트 핸들러, KW_CFG_KERNEL_IRQ_PRIO보다 긴급한 핸들러, kernel/ 및 arch/에서는 호출하지 않는다.
 *           KW_CFG_LOG_SYNC를 켜고 kw_drv_can_block()이 1이면 호출 시 출력도 한다.
 */
#ifndef KW_LOG_H
#define KW_LOG_H

#include <stdint.h>
#include <kw/kw_config.h>

#ifdef __cplusplus
extern "C" {
#endif

#define KW_LOG_ERR_LEVEL 1u         /**<
     * \~english @brief something failed
     * \~korean  @brief 작업 실패
     */
#define KW_LOG_WRN_LEVEL 2u         /**<
     * \~english @brief unexpected, handled
     * \~korean  @brief 예상하지 못했지만 처리한 상황
     */
#define KW_LOG_INF_LEVEL 3u         /**<
     * \~english @brief state changes worth a line
     * \~korean  @brief 기록할 만한 상태 변화
     */
#define KW_LOG_DBG_LEVEL 4u         /**<
     * \~english @brief for the developer
     * \~korean  @brief 개발자용
     */

/**
 * \~english @brief Address of the string section that is not loaded: a format word in [base, base + 1 MiB) is a dictionary
 *           number.
 * \~korean  @brief 로드하지 않는 문자열 섹션의 주소다.
 *           서식 워드가 [base, base + 1 MiB)에 있으면 사전 번호다.
 */
#define KW_LOG_DICT_BASE ((uintptr_t)KW_CFG_LOG_DICT_BASE)
/**
 * \~english @brief Formats that are numbers.
 * \~korean  @brief 숫자로 표현하는 서식이다.
 */
#define KW_LOG_FMT_GONE  1u         /**<
     * \~english @brief the string no longer exists: its module was unloaded, also before a warm reset
     * \~korean  @brief 모듈이 언로드돼 문자열이 사라졌다.
     *           웜 리셋 전에 언로드된 경우도 포함한다.
     */
#define KW_LOG_FMT_BOOT  2u         /**<
     * \~english @brief start marker; arguments: kw_build_word(), reset reason
     * \~korean  @brief 시작 표시다.
     *           인자는 kw_build_word()와 리셋 원인이다.
     */

/**
 * \~english @brief The limit of this file.
 * \~korean  @brief 이 파일의 한도다.
 */
#ifdef KW_MODULE_BUILD
#ifndef KW_LOG_LEVEL
#define KW_LOG_LEVEL 0
#endif
#define KW_LOG_LIMIT ((unsigned)(KW_LOG_LEVEL))
#elif defined(KW_LOG_LEVEL)
#define KW_LOG_LIMIT ((unsigned)((KW_LOG_LEVEL) < KW_CFG_LOG_LEVEL ? (KW_LOG_LEVEL) : KW_CFG_LOG_LEVEL))
#else
#define KW_LOG_LIMIT ((unsigned)KW_CFG_LOG_LEVEL)
#endif

/**
 * \~english @brief Where the texts go: into the section that is not loaded, or beside the other constants.
 *           The object format of a host may have no such section names.
 * \~korean  @brief 텍스트를 로드하지 않는 섹션이나 다른 상수 옆에 둔다.
 *           호스트의 객체 파일 형식에는 이런 섹션 이름이 없을 수 있다.
 */
#if KW_CFG_LOG_TEXT || defined(KW_MODULE_BUILD) || KW_CFG_SIM_BUS
#define KW_LOG_STR_ATTR
#else
#define KW_LOG_STR_ATTR __attribute__((section(".kw_logstr")))
#endif

#if KW_CFG_LOG_LEVEL > 0 || defined(KW_MODULE_BUILD)
#define KW_LOG_ERR(...) KW_LOG_CALL(KW_LOG_ERR_LEVEL, __VA_ARGS__)  /**<
     * \~english @brief record an error; see the head of this file
     * \~korean  @brief 오류를 기록한다.
     *           파일 맨 앞 설명을 참고한다.
     */
#define KW_LOG_WRN(...) KW_LOG_CALL(KW_LOG_WRN_LEVEL, __VA_ARGS__)  /**<
     * \~english @brief ...
     *           a warning
     * \~korean  @brief 경고를 기록한다.
     */
#define KW_LOG_INF(...) KW_LOG_CALL(KW_LOG_INF_LEVEL, __VA_ARGS__)  /**<
     * \~english @brief ...
     *           information
     * \~korean  @brief 정보를 기록한다.
     */
#define KW_LOG_DBG(...) KW_LOG_CALL(KW_LOG_DBG_LEVEL, __VA_ARGS__)  /**<
     * \~english @brief ...
     *           something for the developer
     * \~korean  @brief 개발자용 내용을 기록한다.
     */
#else
/**
 * \~english @brief No code, no text; the arguments are still checked and count as used.
 * \~korean  @brief 코드와 텍스트는 남지 않아도 인자를 검사하고 사용한 것으로 처리한다.
 */
#define KW_LOG_ERR(...) KW_LOG_NONE(__VA_ARGS__)
#define KW_LOG_WRN(...) KW_LOG_NONE(__VA_ARGS__)
#define KW_LOG_INF(...) KW_LOG_NONE(__VA_ARGS__)
#define KW_LOG_DBG(...) KW_LOG_NONE(__VA_ARGS__)
#endif

/* ---- private to the macros above ------------------------------------------------------------------
 * 위 매크로 내부용 */
/**
 * \~english @brief N: number of arguments.
 *           W: an argument as it is stored; one that is wider than a word is an array of negative size. A: an argument as the
 *           format check sees it. K<n>, C<n>: all of them, checked or stored.
 * \~korean  @brief N은 인자 수다.
 *           W는 저장할 형태의 인자이며 한 워드보다 넓으면 음수 크기의 배열이 된다. A는 서식 검사에 쓰는 형태의 인자다. K<n>과
 *           C<n>은 각각 검사하거나 저장할 전체 인자다.
 */
#define KW_LOG_N_(a1, a2, a3, a4, a5, a6, a7, n, ...) n
#define KW_LOG_N(...)   KW_LOG_N_(__VA_ARGS__ __VA_OPT__(,) 7, 6, 5, 4, 3, 2, 1, 0)
#define KW_LOG_W(x)     ((uintptr_t)(x) + 0u * sizeof(char[sizeof(0 ? (x) : (x)) <= sizeof(uintptr_t) ? 1 : -1]))
#define KW_LOG_A(x)     _Generic((x), long: (int)(uintptr_t)(x), unsigned long: (unsigned)(uintptr_t)(x), default: (x))
#define KW_LOG_K0()
#define KW_LOG_K1(a) , KW_LOG_A(a)
#define KW_LOG_K2(a, b) , KW_LOG_A(a), KW_LOG_A(b)
#define KW_LOG_K3(a, b, c) , KW_LOG_A(a), KW_LOG_A(b), KW_LOG_A(c)
#define KW_LOG_K4(a, b, c, d) , KW_LOG_A(a), KW_LOG_A(b), KW_LOG_A(c), KW_LOG_A(d)
#define KW_LOG_K5(a, b, c, d, e) , KW_LOG_A(a), KW_LOG_A(b), KW_LOG_A(c), KW_LOG_A(d), KW_LOG_A(e)
#define KW_LOG_K6(a, b, c, d, e, f) , KW_LOG_A(a), KW_LOG_A(b), KW_LOG_A(c), KW_LOG_A(d), KW_LOG_A(e), KW_LOG_A(f)
#define KW_LOG_K7(a, b, c, d, e, f, g) , KW_LOG_A(a), KW_LOG_A(b), KW_LOG_A(c), KW_LOG_A(d), KW_LOG_A(e), KW_LOG_A(f), KW_LOG_A(g)
#define KW_LOG_C0()
#define KW_LOG_C1(a) , KW_LOG_W(a)
#define KW_LOG_C2(a, b) , KW_LOG_W(a), KW_LOG_W(b)
#define KW_LOG_C3(a, b, c) , KW_LOG_W(a), KW_LOG_W(b), KW_LOG_W(c)
#define KW_LOG_C4(a, b, c, d) , KW_LOG_W(a), KW_LOG_W(b), KW_LOG_W(c), KW_LOG_W(d)
#define KW_LOG_C5(a, b, c, d, e) , KW_LOG_W(a), KW_LOG_W(b), KW_LOG_W(c), KW_LOG_W(d), KW_LOG_W(e)
#define KW_LOG_C6(a, b, c, d, e, f) , KW_LOG_W(a), KW_LOG_W(b), KW_LOG_W(c), KW_LOG_W(d), KW_LOG_W(e), KW_LOG_W(f)
#define KW_LOG_C7(a, b, c, d, e, f, g) , KW_LOG_W(a), KW_LOG_W(b), KW_LOG_W(c), KW_LOG_W(d), KW_LOG_W(e), KW_LOG_W(f), KW_LOG_W(g)
#define KW_LOG_CAT_(a, b) a##b
#define KW_LOG_CAT(a, b)  KW_LOG_CAT_(a, b)
#define KW_LOG_CALL(level, fmt, ...) do { \
    if ((level) <= KW_LOG_LIMIT) { \
        static const char kw_log_fmt_[] KW_LOG_STR_ATTR = fmt; \
        if (0) { kw_log_check(fmt KW_LOG_CAT(KW_LOG_K, KW_LOG_N(__VA_ARGS__))(__VA_ARGS__)); } \
        kw_log_write(kw_log_fmt_, ((level) << 4) | KW_LOG_N(__VA_ARGS__) \
                     KW_LOG_CAT(KW_LOG_C, KW_LOG_N(__VA_ARGS__))(__VA_ARGS__)); \
    } } while (0)
#define KW_LOG_NONE(fmt, ...) do { \
    if (0) { kw_log_check(fmt KW_LOG_CAT(KW_LOG_K, KW_LOG_N(__VA_ARGS__))(__VA_ARGS__)); } } while (0)
static inline void kw_log_check(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static inline void kw_log_check(const char *fmt, ...) { (void)fmt; }

/* ---- functions -------------------------------------------------------------------------------------
 * 함수 */
#if KW_CFG_LOG_LEVEL > 0 || defined(KW_MODULE_BUILD)
/**
 * \~english @brief The one entry behind the macros; use those.
 *           fmt: the text or its number. meta: level << 4 | number of arguments, which follow as uintptr_t. The record is dropped
 *           when its level is above the run-time level. Contexts as the macros.
 * \~korean  @brief 매크로가 공통으로 쓰는 진입점이다.
 *           호출할 때는 매크로를 쓴다. fmt는 텍스트 또는 번호다. meta는 level << 4 | 인자 수이며 인자는 uintptr_t로 뒤에 온다.
 *           실행 시 설정된 레벨보다 높은 기록은 버린다. 호출 문맥은 매크로와 같다.
 */
void kw_log_write(const char *fmt, uint32_t meta, ...);
#endif

#if KW_CFG_LOG_LEVEL > 0
/**
 * \~english @brief Run-time level, 0 to KW_CFG_LOG_LEVEL: records above it are dropped.
 *           0 until kw_diag_init() has run. A plain byte that anybody may write. Any context.
 * \~korean  @brief 실행 중 적용하는 레벨로 0부터 KW_CFG_LOG_LEVEL까지다.
 *           이보다 높은 기록은 버린다. kw_diag_init() 실행 전에는 0이다. 누구나 쓸 수 있는 일반 바이트다. 어떤 실행 문맥에서도 쓸
 *           수 있다.
 */
extern uint8_t kw_log_level;
/**
 * \~english @brief Outputs the records that were not output yet, in this context.
 *           Returns the number of records; 0 also when another context is doing it or kw_log_can_output() is 0, and then the
 *           records stay for later. The system work queue calls it after kw_log_kick(), and what is stored during the output is
 *           left to its next run; without KW_CFG_WORKQ the application calls it, and it goes on until nothing waits. Blocks as
 *           kw_log_output() does. Thread, or boot once the console is ready.
 * \~korean  @brief 아직 출력하지 않은 기록을 현재 문맥에서 출력하고 기록 수를 반환한다.
 *           다른 문맥이 출력 중이거나 kw_log_can_output()이 0이면 기록을 나중을 위해 남겨 두고 0을 반환한다. kw_log_kick() 이후
 *           시스템 작업 큐가 호출하며 출력 중 저장된 기록은 다음 실행에 처리한다. KW_CFG_WORKQ가 없으면 앱이 호출하고 대기 중인
 *           기록이 없어질 때까지 계속한다. kw_log_output()처럼 블록한다. 스레드에서 호출하거나 콘솔이 준비된 뒤 부팅 중에
 *           호출한다.
 */
uint32_t kw_log_flush(void);
/**
 * \~english @brief For the kernel only, in the tick handler of every core and where a core is about to sleep: if records wait,
 *           output is possible and no flush is on its way, it hands the flush to the system work queue.
 *           No lock of the caller held. Does nothing without KW_CFG_WORKQ. Tick handler or idle thread.
 * \~korean  @brief 커널 전용이다.
 *           각 코어의 틱 핸들러와 코어가 잠들기 직전에 호출한다. 대기 중인 기록이 있고 출력할 수 있으며 플러시가 예약되거나 진행
 *           중이 아니면 시스템 작업 큐에 플러시를 맡긴다. 호출자는 잠금을 잡고 있지 않아야 한다. KW_CFG_WORKQ가 없으면 아무 일도
 *           하지 않는다. 틱 핸들러나 유휴 스레드에서 호출한다.
 */
void kw_log_kick(void);
/**
 * \~english @brief Gives every record that is in the ring at the time of the call, oldest first, as a `$KH` line to out(ctx,
 *           line, bytes): the history, with KW_CFG_LOG_KEEP also that of the run before a warm reset.
 *           Consumes nothing; a record that is overwritten meanwhile is left out. Returns the number of lines. Of two threads
 *           that do it at once one waits while the other reads a record. Thread; may sleep.
 * \~korean  @brief 호출 시 링에 있는 모든 기록을 오래된 순으로 `$KH` 한 줄씩 out(ctx, line, bytes)에 전달한다.
 *           KW_CFG_LOG_KEEP를 켜면 웜 리셋 전 실행의 이력도 포함한다. 기록을 꺼내 없애지 않으며 도중에 덮어쓴 기록은 건너뛴다. 줄
 *           수를 반환한다. 두 스레드가 동시에 호출하면 한쪽이 기록 하나를 읽는 동안 다른 쪽이 기다린다. 스레드에서 호출하며 잠들
 *           수 있다.
 */
uint32_t kw_log_dump(void (*out)(void *ctx, const char *line, uint32_t len), void *ctx);
/**
 * \~english @brief Weak: where lines go.
 *           Default: kw_serial_write_atomic() on the console, nothing without one. Called by kw_log_flush() alone, in its
 *           context, one whole line of `len` bytes per call; it may block.
 * \~korean  @brief 출력할 곳을 정하는 weak 함수다.
 *           기본 구현은 콘솔에 kw_serial_write_atomic()으로 쓰며 콘솔이 없으면 아무 일도 하지 않는다. kw_log_flush()만 자기
 *           문맥에서 호출하며 한 번에 `len`바이트 한 줄 전체를 넘긴다. 블록할 수 있다.
 */
void kw_log_output(const char *line, uint32_t len);
/**
 * \~english @brief Weak: 1 when kw_log_output() can work now, else 0.
 *           Default: the console device is ready, 0 without a console; so firmware without one that brings its own
 *           kw_log_output() brings this function, too. Called by kw_log_flush() and kw_log_kick(): any context; it must not block
 *           and must not take a lock.
 * \~korean  @brief 지금 kw_log_output()이 동작할 수 있으면 1, 아니면 0을 반환하는 weak 함수다.
 *           기본 구현은 콘솔 장치가 준비되면 1이고 콘솔이 없으면 0이다. 따라서 콘솔 없이 kw_log_output()을 직접 제공하는 펌웨어는
 *           이 함수도 제공해야 한다. kw_log_flush()와 kw_log_kick()이 어떤 문맥에서든 호출한다. 블록하거나 잠금을 잡으면 안 된다.
 */
int kw_log_can_output(void);
/**
 * \~english @brief For the kernel only: `thread`, a kw_thread_t, has ended and is off its core.
 *           If that was in the middle of kw_log_flush() or kw_log_dump(), others can output again. The kernel lock may be held.
 *           Any context.
 * \~korean  @brief 커널 전용이다.
 *           kw_thread_t인 `thread`가 종료돼 코어에서 내려왔다. kw_log_flush() 또는 kw_log_dump() 도중이었다면 다른 쪽이 다시
 *           출력할 수 있게 한다. 커널 잠금을 잡고 있을 수 있다. 어떤 실행 문맥에서도 호출할 수 있다.
 */
void kw_log_thread_gone(const void *thread);
#if KW_CFG_MODULES
/**
 * \~english @brief For the module loader, the last call before the memory [lo, hi) of a module is freed: formats that lie there
 *           become KW_LOG_FMT_GONE.
 *           It returns when a flush that took a record before has put its line out and a dump that did has read the text: nobody
 *           reads the range from then on. The threads of the module have ended. Thread; may sleep.
 * \~korean  @brief 모듈 로더가 모듈 메모리 [lo, hi)를 해제하기 직전에 마지막으로 호출한다.
 *           이 범위에 있는 서식은 KW_LOG_FMT_GONE으로 바뀐다. 앞서 기록을 가져간 플러시가 해당 줄을 출력하고 덤프가 텍스트를 읽은
 *           뒤 반환한다. 이후에는 아무도 이 범위를 읽지 않는다. 모듈의 스레드는 종료된 상태다. 스레드에서 호출하며 잠들 수 있다.
 */
void kw_log_purge_range(uintptr_t lo, uintptr_t hi);
#endif
#else
static inline uint32_t kw_log_flush(void) { return 0u; }
static inline void kw_log_kick(void) { }
static inline uint32_t kw_log_dump(void (*out)(void *ctx, const char *line, uint32_t len), void *ctx)
{
    (void)out;
    (void)ctx;
    return 0u;
}
static inline void kw_log_purge_range(uintptr_t lo, uintptr_t hi) { (void)lo; (void)hi; }
#endif

#ifdef __cplusplus
}
#endif

#endif /* KW_LOG_H / KW_LOG_H 헤더 가드 끝. */
