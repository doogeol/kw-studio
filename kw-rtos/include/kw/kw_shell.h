/**
 * @file
 * \~english @brief kw-rtos micro shell: a small command line over any character stream (UART, USB CDC, RTT, telnet...).
 *           Built-in commands inspect and control threads and cores; firmware and modules can add their own. The commands for
 *           loadable modules come with kw_mod_shell_init() (kw/kw_module.h).
 * \~korean  @brief kw-rtos 마이크로 셸은 UART, USB CDC, RTT, telnet 등 어떤 문자 스트림에서도 쓸 수 있는 작은 명령줄이다.
 *           내장 명령으로 스레드와 코어를 조회하고 제어하며 펌웨어와 모듈도 명령을 추가할 수 있다. 동적 로드 모듈용 명령은
 *           kw_mod_shell_init()으로 추가한다(kw/kw_module.h).
 */
#ifndef KW_SHELL_H
#define KW_SHELL_H

#include <kw/kw.h>

#ifdef __cplusplus
extern "C" {
#endif

struct kw_shell;
/**
 * \~english @brief Handler of a command, in the thread of the shell.
 *           argv[0] is the name of the command. It prints its own messages and returns KW_OK or a negative KW_E... value, which
 *           kw_shell_exec() hands on.
 * \~korean  @brief 셸 스레드에서 실행하는 명령 핸들러다.
 *           argv[0]은 명령 이름이다. 메시지를 직접 출력하고 KW_OK 또는 음수 KW_E... 값을 반환한다. kw_shell_exec()이 이 값을
 *           그대로 전달한다.
 */
typedef int (*kw_shell_fn)(struct kw_shell *sh, int argc, char **argv);

/**
 * \~english @brief A command.
 *           Declare it static and register it; a module unregisters its commands in exit(). While a command of a module runs, the
 *           module cannot be unloaded.
 * \~korean  @brief 명령 하나다.
 *           static으로 선언해 등록한다. 모듈은 exit()에서 자기 명령을 등록 해제한다. 모듈의 명령이 실행되는 동안에는 해당 모듈을
 *           언로드할 수 없다.
 */
typedef struct kw_shell_cmd {
    const char *name;
    const char *help;
    kw_shell_fn fn;
    struct kw_shell_cmd *next;      /**<
         * \~english @brief private
         * \~korean  @brief 내부용
         */
} kw_shell_cmd_t;

/**
 * \~english @brief 1: a stream has the member `write`.
 *           Only what sends lines for programs needs it.
 * \~korean  @brief 1이면 스트림에 `write` 멤버가 있다.
 *           프로그램에서 읽을 줄을 보낼 때만 필요하다.
 */
#define KW_SHELL_WRITE (KW_CFG_DIAG_SHELL || KW_CFG_XFER)

/**
 * \~english @brief The character stream of a shell.
 *           Members that a caller does not know must be 0: start from an initializer.
 * \~korean  @brief 셸의 문자 스트림이다.
 *           호출자가 모르는 멤버는 0이어야 하므로 초기화 목록으로 시작한다.
 */
typedef struct kw_shell_io {
    /**
     * \~english @brief Next input byte, or negative on timeout.
     *           Blocks up to `timeout` ticks.
     * \~korean  @brief 다음 입력 바이트를 반환하며 시간 초과 시 음수다.
     *           최대 `timeout`틱 동안 블록한다.
     */
    int (*getc)(void *ctx, uint32_t timeout);   /**<
         * \~english @brief used by kw_shell_start() and kw_shell_receive_step() only
         * \~korean  @brief kw_shell_start()와 kw_shell_receive_step()에서만 쓴다.
         */
    void (*putc)(void *ctx, char c);
    void *ctx;
#if KW_SHELL_WRITE
    /**
     * \~english @brief Optional, else NULL: `len` bytes as they are, in one piece that no other output cuts.
     *           May block.
     * \~korean  @brief 선택 사항으로 쓰지 않으면 NULL이다.
     *           `len`바이트를 다른 출력이 끼어들 수 없는 한 덩어리로 그대로 보낸다. 블록할 수 있다.
     */
    void (*write)(void *ctx, const char *text, uint32_t len);
#endif
#if KW_CFG_UPDATE_SHELL
    /**
     * \~english @brief Optional, else NULL: like getc, but up to `len` bytes, as many as wait.
     *           Returns how many, at least 1, or negative on timeout. kw_shell_start() takes a binary transfer with it: a stream
     *           without flow control loses bytes when every one of them passes the updater alone.
     * \~korean  @brief 선택 사항으로 쓰지 않으면 NULL이다.
     *           getc와 비슷하지만 대기 중인 바이트를 최대 `len`개까지 읽는다. 읽은 수(최소 1)를 반환하며 시간 초과 시 음수다.
     *           kw_shell_start()는 이 함수로 바이너리 전송을 받는다. 흐름 제어가 없는 스트림에서는 한 바이트씩 업데이터를 거치면
     *           바이트가 유실되기 때문이다.
     */
    int (*read)(void *ctx, void *buf, uint32_t len, uint32_t timeout);
#endif
} kw_shell_io_t;

/**
 * \~english @brief One shell, supplied by the caller.
 *           The fields are private.
 * \~korean  @brief 호출자가 제공하는 셸 하나다.
 *           필드는 내부용이다.
 */
typedef struct kw_shell {
    kw_shell_io_t io;
    kw_thread_t thread;
    char line[KW_CFG_SHELL_LINE];
    uint16_t len;
    uint8_t esc, last_cr, echo;
    uint32_t raw_left;              /**<
         * \~english @brief bytes of a binary transfer still expected
         * \~korean  @brief 바이너리 전송에서 아직 받아야 할 바이트 수다.
         */
    int (*raw_write)(void *ctx, const void *data, uint32_t len);
    int (*raw_end)(void *ctx, int complete);
    void *raw_ctx;
#if KW_CFG_XFER
    int raw_result;                 /**<
         * \~english @brief the first error of the transfer, else what its end() returned
         * \~korean  @brief 전송 중 첫 오류 또는 오류가 없으면 end()의 반환값이다.
         */
    uint8_t running;                /**<
         * \~english @brief a handler is running: the prompt comes after it
         * \~korean  @brief 핸들러 실행 중이다.
         *           끝난 뒤 프롬프트를 표시한다.
         */
#endif
#if KW_CFG_SHELL_HISTORY > 0
    char history[KW_CFG_SHELL_HISTORY][KW_CFG_SHELL_LINE];
    uint8_t hist_count, hist_pos;
#endif
    kw_thread_info_t threads[KW_CFG_SHELL_THREADS];
} kw_shell_t;

/**
 * \~english @brief Prepare a shell and print the prompt.
 *           `io` is copied. Thread context, or before the kernel starts if io->putc() allows it.
 * \~korean  @brief 셸을 준비하고 프롬프트를 출력한다.
 *           `io`는 복사한다. 스레드에서 호출하며 io->putc()가 허용하면 커널 시작 전에도 가능하다.
 */
void kw_shell_init(kw_shell_t *sh, const kw_shell_io_t *io);
/**
 * \~english @brief Run it in its own thread (reads with io->getc).
 *           Returns KW_OK, KW_EINVAL without getc or putc, or the error of kw_thread_create().
 * \~korean  @brief 셸 전용 스레드에서 실행한다(io->getc로 읽음).
 *           성공하면 KW_OK, getc나 putc가 없으면 KW_EINVAL, 그 외에는 kw_thread_create()의 오류를 반환한다.
 */
int kw_shell_start(kw_shell_t *sh, void *stack, uint32_t stack_size, uint8_t prio);
/**
 * \~english @brief Or drive it yourself: hand it input one byte at a time.
 *           Thread context. A line feed runs the command. Before the next prompt programs that have ended are released
 *           (kw_mod_reap()), which may take KW_CFG_MOD_KILL_WAIT_MS for each.
 * \~korean  @brief 직접 구동하려면 스레드에서 입력을 한 바이트씩 넘긴다.
 *           줄바꿈 문자가 들어오면 명령을 실행한다. 다음 프롬프트를 표시하기 전에 kw_mod_reap()으로 종료된 프로그램을 정리한다.
 *           프로그램 하나당 KW_CFG_MOD_KILL_WAIT_MS가 걸릴 수 있다.
 */
void kw_shell_feed(kw_shell_t *sh, char c);
/**
 * \~english @brief Run one command line directly, in thread context.
 *           `line` is changed: the words are cut apart in place. Returns the command's result; KW_EINVAL for more than
 *           KW_CFG_SHELL_ARGS words. A command that receives a binary payload (kw_shell_receive()) may use the words until the
 *           transfer has ended: `line` must stay valid until then.
 * \~korean  @brief 스레드에서 명령줄 하나를 직접 실행한다.
 *           `line`을 그 자리에서 단어별로 잘라 바꾼다. 명령의 결과를 반환하며 단어 수가 KW_CFG_SHELL_ARGS를 넘으면 KW_EINVAL이다.
 *           바이너리 페이로드를 받는 명령(kw_shell_receive())은 전송이 끝날 때까지 단어를 쓸 수 있으므로 그때까지 `line`이
 *           유효해야 한다.
 */
int kw_shell_exec(kw_shell_t *sh, char *line);

/**
 * \~english @brief For commands that take a binary payload (like insmod): the next `size` input bytes are not interpreted but
 *           handed to write(); then end(ctx, 1) is called and its result printed.
 *           If the sender stops for 3 seconds, end(ctx, 0) is called instead. Call this from a command handler.
 * \~korean  @brief insmod처럼 바이너리 페이로드를 받는 명령에 쓴다.
 *           다음 입력 `size`바이트를 해석하지 않고 write()에 넘긴 뒤 end(ctx, 1)을 호출해 결과를 출력한다. 송신이 3초 동안 멈추면
 *           대신 end(ctx, 0)을 호출한다. 명령 핸들러에서 호출한다.
 */
void kw_shell_receive(kw_shell_t *sh, uint32_t size,
                      int (*write)(void *ctx, const void *data, uint32_t len),
                      int (*end)(void *ctx, int complete), void *ctx);

/**
 * \~english @brief Bytes that the running transfer still expects; 0: none is running.
 *           A handler that has started a command with kw_shell_exec(), on a line of its own, hands the bytes to kw_shell_feed()
 *           while this is not 0. The thread of the shell.
 * \~korean  @brief 진행 중인 전송에 더 필요한 바이트 수다.
 *           0이면 진행 중인 전송이 없다. 자체 명령줄에 kw_shell_exec()으로 명령을 시작한 핸들러는 이 값이 0이 아닌 동안
 *           kw_shell_feed()에 바이트를 넘긴다. 셸 스레드에서 호출한다.
 */
static inline uint32_t kw_shell_receive_pending(const kw_shell_t *sh) { return sh->raw_left; }
#if KW_CFG_XFER
/**
 * \~english @brief How the last transfer went: the first error that write() returned, else what end() returned; KW_OK before the
 *           first byte.
 *           The shell itself prints the result of end() and does not look at that of write(). The thread of the shell.
 * \~korean  @brief 마지막 전송 결과다.
 *           write()가 반환한 첫 오류 또는 오류가 없으면 end()의 반환값이다. 첫 바이트 전에는 KW_OK다. 셸 자체는 end()의 결과만
 *           출력하고 write()의 결과는 확인하지 않는다. 셸 스레드에서 호출한다.
 */
static inline int kw_shell_receive_result(const kw_shell_t *sh) { return sh->raw_result; }
/**
 * \~english @brief Ends the running transfer at once, as 3 seconds of silence do: end(ctx, 0) is called.
 *           For a handler that feeds a transfer and gives up: bytes that come later would else be data. Nothing happens if none
 *           is running. The thread of the shell.
 * \~korean  @brief 3초간 입력이 없을 때처럼 end(ctx, 0)을 호출해 진행 중인 전송을 즉시 끝낸다.
 *           전송에 데이터를 공급하다 포기하는 핸들러가 쓴다. 그렇지 않으면 뒤늦게 들어온 바이트가 데이터로 처리된다. 진행 중인
 *           전송이 없으면 아무 일도 하지 않는다. 셸 스레드에서 호출한다.
 */
void kw_shell_receive_abort(kw_shell_t *sh);
#endif

#if KW_CFG_UPDATE_SHELL
/**
 * \~english @brief The same for a sender that waits for a prompt before every part, because the command needs time in between,
 *           for example to erase a flash.
 *           Drops the input that has come so far, until io->getc() has had nothing for 20 ms: the end of the command line, and
 *           whatever was sent too early. Then prints ">size" and a line feed. Call it from a command handler, and from `end` for
 *           the next part: the result of that call of `end` is not printed then. Without io->getc whoever calls kw_shell_feed()
 *           has to drop that input.
 * \~korean  @brief 플래시 지우기처럼 명령 처리에 중간 시간이 필요해 각 조각을 보내기 전에 프롬프트를 기다리는 송신자용이다.
 *           io->getc()에 20 ms 동안 입력이 없을 때까지 명령줄 끝과 너무 일찍 보낸 데이터 등 지금까지 들어온 입력을 버린다. 그다음
 *           ">size"와 줄바꿈을 출력한다. 명령 핸들러에서 호출하고 다음 조각을 받으려면 `end` 안에서 호출한다. 이때 해당 `end`의
 *           결과는 출력하지 않는다. io->getc가 없으면 kw_shell_feed()를 호출하는 쪽에서 해당 입력을 버려야 한다.
 */
void kw_shell_receive_step(kw_shell_t *sh, uint32_t size,
                           int (*write)(void *ctx, const void *data, uint32_t len),
                           int (*end)(void *ctx, int complete), void *ctx);
#endif

/**
 * \~english @brief Add a command, for all shells.
 *           KW_OK; KW_EINVAL without name or handler; KW_EEXIST: this object is registered already, or its name is taken by
 *           another command, built-in ones included. Any context.
 * \~korean  @brief 모든 셸에 명령을 추가한다.
 *           성공하면 KW_OK, 이름이나 핸들러가 없으면 KW_EINVAL이다. 이미 등록된 객체이거나 다른 명령(내장 명령 포함)이 이름을
 *           사용 중이면 KW_EEXIST다. 어떤 실행 문맥에서도 호출할 수 있다.
 */
int kw_shell_register(kw_shell_cmd_t *cmd);
/**
 * \~english @brief Remove a command.
 *           KW_OK, or KW_EINVAL if it is not registered. A handler that is running goes on. Any context.
 * \~korean  @brief 명령을 제거한다.
 *           성공하면 KW_OK, 등록되지 않았으면 KW_EINVAL이다. 실행 중인 핸들러는 계속 실행된다. 어떤 실행 문맥에서도 호출할 수
 *           있다.
 */
int kw_shell_unregister(kw_shell_cmd_t *cmd);
#if KW_CFG_MODULES
/**
 * \~english @brief Remove every registered command whose object or handler lies in [lo, hi).
 *           For the module loader. Any context.
 * \~korean  @brief 객체나 핸들러가 [lo, hi)에 있는 등록 명령을 모두 제거한다.
 *           모듈 로더용이다. 어떤 실행 문맥에서도 호출할 수 있다.
 */
void kw_shell_purge(uintptr_t lo, uintptr_t hi);
#endif

/**
 * \~english @brief Output for command handlers, in the thread of the shell; a line feed is sent as CR LF.
 *           kw_shell_printf() takes the conversions of kw_vfmt() (kw/fmt.h), hands every character to io->putc() before it
 *           returns and needs about 200 bytes of stack besides putc(). kw_shell_puts() sends `s` as it is.
 * \~korean  @brief 셸 스레드의 명령 핸들러용 출력이다.
 *           줄바꿈은 CR LF로 보낸다. kw_shell_printf()는 kw_vfmt()(kw/fmt.h)의 변환을 지원하고 반환 전에 모든 문자를 io->putc()에
 *           넘긴다. putc() 외에 약 200바이트의 스택이 필요하다. kw_shell_puts()는 `s`를 그대로 보낸다.
 */
void kw_shell_printf(kw_shell_t *sh, const char *fmt, ...);
void kw_shell_puts(kw_shell_t *sh, const char *s);
/**
 * \~english @brief Sends `len` bytes as they are, a line feed without a carriage return, for lines that programs read: in one
 *           call of io->write where the stream has one, so that no other output lands inside, else through io->putc().
 * \~korean  @brief 프로그램이 읽는 줄을 위해 줄바꿈에 CR을 붙이지 않고 `len`바이트를 그대로 보낸다.
 *           스트림에 io->write가 있으면 다른 출력이 끼어들지 않도록 한 번에 호출하고 없으면 io->putc()로 보낸다.
 */
void kw_shell_write(kw_shell_t *sh, const char *text, uint32_t len);

#ifdef __cplusplus
}
#endif
#endif /* KW_SHELL_H / KW_SHELL_H 헤더 가드 끝. */
