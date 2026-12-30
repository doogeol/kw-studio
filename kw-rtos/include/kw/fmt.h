/**
 * @file
 * \~english @brief kw-rtos: formatted text without a C library, for applications and the shell.
 *
 *             kw_printf()                          to the console
 *             kw_serial_printf()                   to a serial device
 *             kw_snprintf()                        into a buffer
 *             kw_vprint()                          to a place of the caller's own
 *             kw_vfmt()                            the formatter below them
 *
 *           kw_vfmt() lists the conversions; no floating point. No heap and no static buffer: what a call needs is on the
 *           caller's stack. Component fmt has the last three lines and needs neither kernel nor chip; component print has the
 *           first two and needs fmt and a serial device in the image.
 * \~korean  @brief kw-rtos 앱과 셸에서 C 라이브러리 없이 서식 있는 텍스트를 출력한다.
 *           kw_printf()는 콘솔, kw_serial_printf()는 직렬 장치, kw_snprintf()는 버퍼, kw_vprint()는 호출자가 지정한 곳에
 *           출력한다. 이들이 사용하는 서식 처리기는 kw_vfmt()다. 지원하는 변환은 kw_vfmt()에 나와 있으며 부동소수점은 지원하지
 *           않는다. 힙이나 정적 버퍼 없이 호출자의 스택만 쓴다. fmt 컴포넌트는 마지막 세 함수를 제공하며 커널이나 칩에 의존하지
 *           않는다. print 컴포넌트는 첫 두 함수를 제공하며 이미지에 fmt와 직렬 장치가 필요하다.
 */
#ifndef KW_FMT_H
#define KW_FMT_H

#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct kw_device;

/**
 * \~english @brief Behind a prototype: the compiler checks the arguments against the format, which is parameter `fmt`, the first
 *           argument being parameter `args`, both counted from 1.
 *           On Arm uint32_t is unsigned long: write "%lu", or PRIu32 of <inttypes.h>.
 * \~korean  @brief 함수 원형 뒤에 붙이면 컴파일러가 서식에 맞게 인자를 검사한다.
 *           서식은 `fmt`번째 매개변수이고 첫 인자는 `args`번째 매개변수다. 둘 다 1부터 센다. Arm에서 uint32_t는 unsigned
 *           long이므로 "%lu" 또는 <inttypes.h>의 PRIu32를 쓴다.
 */
#define KW_PRINTF(fmt, args) __attribute__((format(printf, fmt, args)))

/* ---- the formatter ---------------------------------------------------------------------------------
 * 서식 처리기 */
/**
 * \~english @brief Where the text goes.
 *           The caller sets every field and may use the structure again.
 * \~korean  @brief 텍스트를 보낼 곳이다.
 *           호출자가 모든 필드를 설정하며 구조체를 재사용할 수 있다.
 */
struct kw_fmt_out {
    char *buf;              /**<
         * \~english @brief characters go to buf[len++]; not read or written when cap is 0
         * \~korean  @brief 문자를 buf[len++]에 넣는다.
         *           cap이 0이면 읽거나 쓰지 않는다.
         */
    uint16_t len;           /**<
         * \~english @brief characters in buf: usually 0 before the call, the ones that are stored after it
         * \~korean  @brief buf의 문자 수다.
         *           보통 호출 전에는 0이며 호출 후에는 저장된 문자 수다.
         */
    uint16_t cap;           /**<
         * \~english @brief bytes at buf, 0..65535.
         *           No NUL is written: whoever wants one keeps a byte back for it
         * \~korean  @brief buf의 크기로 범위는 0~65535바이트다.
         *           NUL을 쓰지 않으므로 필요하면 한 바이트를 남겨 둔다.
         */
    /**
     * \~english @brief Empties buf: hands buf[0..len-1] on and sets len to 0.
     *           Called when a character does not fit any more and once at the end, there also with len 0. Runs in the context of
     *           kw_vfmt(). The result is not looked at: an error is kept behind ctx. NULL: characters beyond cap are counted and
     *           not stored, as snprintf() needs it; the same happens when a call leaves buf full.
     * \~korean  @brief buf[0..len-1]을 전달하고 len을 0으로 바꿔 buf를 비운다.
     *           문자가 더 들어가지 않을 때와 마지막에 한 번 호출한다. 마지막에는 len이 0이어도 호출한다. kw_vfmt()의 실행
     *           문맥에서 동작한다. 반환값을 검사하지 않으므로 오류는 ctx를 통해 보관한다. NULL이면 snprintf()에서 필요한 대로
     *           cap을 넘는 문자는 개수만 세고 저장하지 않는다. 호출 후 buf가 여전히 가득 찬 경우도 같다.
     */
    int (*flush)(struct kw_fmt_out *o);
    void *ctx;              /**<
         * \~english @brief for flush()
         * \~korean  @brief flush()에서 사용한다.
         */
};

/**
 * \~english @brief Format text.
 *             o      where it goes
 *             fmt    text with conversions: % [flags] [width] [.precision] [length] conversion
 *           ap     the arguments; its value is indeterminate afterwards, the caller still calls va_end() Conversions: %d %i
 *                  (int), %u %x %X (unsigned), %c, %s (NULL prints "(null)"), %p (always 8 hexadecimal digits, flags and width
 *                  are ignored), %%. Flags: '-' left-aligned, '0' numbers filled with zeros after the sign. Width: the least
 *                  number of characters. Precision: for %s the most characters that are taken, and nothing behind them is read,
 *                  so the string needs no NUL then; the other conversions ignore it. Both are digits or '*', an int argument; a
 *                  negative width means '-', a negative precision none. Lengths: l, z, h and hh are accepted and mean 32 bits; ll
 *                  means 64 bits with KW_CFG_FMT_LL=1 and is not known without it. No floating point. At a conversion it does not
 *                  know, the rest of fmt from its '%' on is copied as it is and no further argument is read. Returns the number
 *                  of characters of the whole text, stored or not. Any context in which flush() may be called; no lock, no static
 *                  data. Stack on Arm: about 100 bytes, 170 with KW_CFG_FMT_LL=1, plus flush().
 * \~korean  @brief 텍스트 서식을 처리한다.
 *           o는 출력 대상이며 fmt는 변환 지정자를 포함하는 텍스트다. 지정자는 % [flags] [width] [.precision] [length] conversion
 *           형태다. ap는 인자 목록이며 호출 후 값이 정해져 있지 않아도 호출자는 va_end()를 호출해야 한다. 지원하는 변환은 %d
 *           %i(int), %u %x %X(unsigned), %c, %s(NULL은 "(null)" 출력), %p(항상 16진수 8자리, 플래그와 너비 무시), %%다. 플래그
 *           '-'는 왼쪽 정렬이고 '0'은 숫자의 부호 뒤를 0으로 채운다. 너비는 최소 문자 수다. 정밀도는 %s에서 가져올 최대 문자
 *           수다. 그 뒤를 읽지 않으므로 이 경우 문자열에 NUL이 없어도 된다. 다른 변환은 정밀도를 무시한다. 둘 다 숫자 또는 int
 *           인자를 받는 '*'로 지정한다. 음수 너비는 '-'를 뜻하며 음수 정밀도는 지정하지 않은 것으로 본다. 길이 l, z, h, hh는 모두
 *           32비트다. ll은 KW_CFG_FMT_LL=1일 때만 인식하며 64비트다. 부동소수점은 지원하지 않는다. 알 수 없는 변환이 나오면 그
 *           '%'부터 fmt의 나머지를 그대로 복사하고 인자를 더 읽지 않는다. 저장 여부와 관계없이 전체 문자 수를 반환한다. flush()를
 *           호출할 수 있는 모든 문맥에서 쓸 수 있으며 잠금이나 정적 데이터가 없다. Arm 스택은 flush() 외에 약 100바이트,
 *           KW_CFG_FMT_LL=1이면 170바이트다.
 */
int kw_vfmt(struct kw_fmt_out *o, const char *fmt, va_list ap);

/* ---- into a buffer ---------------------------------------------------------------------------------
 * 버퍼에 출력 */
/**
 * \~english @brief snprintf() of C on kw_vfmt(): at most size - 1 characters and a NUL.
 *           size 0 writes nothing, and buf may be NULL then.
 *             buf, size   the buffer and its bytes; more than 65536 count as 65536
 *             fmt, ap     as for kw_vfmt()
 *           Returns the length of the whole text: it was cut when the result is >= size. Any context. Stack on Cortex-M3: 152
 *           bytes.
 * \~korean  @brief kw_vfmt()로 C의 snprintf()를 구현한다.
 *           최대 size - 1문자와 NUL을 쓴다. size가 0이면 아무것도 쓰지 않으며 buf는 NULL이어도 된다. buf와 size는 버퍼와 바이트
 *           수다. 65536을 넘으면 65536으로 본다. fmt와 ap는 kw_vfmt()와 같다. 전체 텍스트 길이를 반환하므로 결과가 size 이상이면
 *           잘린 것이다. 어떤 실행 문맥에서도 호출할 수 있다. Cortex-M3 스택은 152바이트다.
 */
int kw_vsnprintf(char *buf, size_t size, const char *fmt, va_list ap);
/**
 * \~english @brief kw_vsnprintf() with the arguments behind the format.
 * \~korean  @brief 서식 뒤에 인자를 직접 나열하는 kw_vsnprintf()다.
 */
int kw_snprintf(char *buf, size_t size, const char *fmt, ...) KW_PRINTF(3, 4);

/* ---- to a place of the caller's own ----------------------------------------------------------------
 * 호출자가 지정한 곳에 출력 */
/**
 * \~english @brief Where kw_vprint() puts text.
 *             ctx   from the caller of kw_vprint()
 *           buf   `len` characters, 1 to 32, valid during the call only; no NUL A result < 0 ends the output. Runs in the context
 *                 of kw_vprint().
 * \~korean  @brief kw_vprint()의 텍스트를 받을 곳이다.
 *           ctx는 kw_vprint() 호출자가 넘긴다. buf에는 NUL 없이 `len`개의 문자(1~32개)가 있으며 호출 중에만 유효하다. 음수를
 *           반환하면 출력을 끝낸다. kw_vprint()의 실행 문맥에서 동작한다.
 */
typedef int (*kw_print_fn)(void *ctx, const char *buf, uint32_t len);

/**
 * \~english @brief Formats, and hands the text to put(ctx, ...) in pieces of at most 32 characters: for a file, or for a protocol
 *           that wants '\n' unchanged.
 *             fmt, ap   as for kw_vfmt()
 *           If put is NULL, returns KW_EINVAL before formatting. Otherwise returns the length of the whole text
 *           or the first negative result of put(). No piece follows an error. Context: that of
 *           put(). Stack on Cortex-M3: 184 bytes and put().
 * \~korean  @brief 서식을 적용하고 텍스트를 최대 32문자씩 put(ctx, ...)에 전달한다.
 *           파일이나 '\n'을 바꾸지 않아야 하는 프로토콜에 쓴다. fmt와 ap는 kw_vfmt()와 같다. put이 NULL이면 서식 처리 전에
 *           KW_EINVAL을 반환한다. 그 외에는 전체 텍스트 길이 또는 put()이 처음
 *           반환한 음수를 반환한다. 음수가 나오면 다음 조각은 보내지 않는다. 실행 문맥은 put()과 같다. Cortex-M3 스택은 put()
 *           외에 184바이트다.
 */
int kw_vprint(kw_print_fn put, void *ctx, const char *fmt, va_list ap);

/* ---- to a serial device ----------------------------------------------------------------------------
 * 직렬 장치에 출력 */
/**
 * \~english @brief Formatted text to a serial device; every '\n' leaves as CR LF.
 *           dev   a serial device, not NULL Blocks as kw_serial_write() does: a thread waits while the transmit ring is full. A
 *                 caller that cannot wait (handler, boot, interrupts masked) sends polled, loses nothing and takes no lock. One
 *                 call is one piece: threads that call these three functions or kw_serial_write_atomic() never mix their texts,
 *                 because one mutex for all ports is held for the whole call. A plain kw_serial_write() may fall in between. A
 *                 program that is unloaded meanwhile writes its piece to the end first; a thread that a fault ends in the call,
 *                 for example because of a bad pointer behind "%s", leaves a part of its piece at most, and the others go on.
 *                 An invalid device returns KW_EINVAL before locking or formatting. Otherwise returns the length of the
 *                 text (a CR is not counted), or the negative result of the write that failed:
 *                 KW_ENODEV, KW_ETIMEOUT. Any context except a fault handler. Stack on Cortex-M3: 248 bytes and
 *                 kw_serial_write(); a handler has them on the stack of KW_CFG_HANDLER_STACK_SIZE, of which one print call takes
 *                 about 400 bytes.
 * \~korean  @brief 서식 있는 텍스트를 직렬 장치에 출력한다.
 *           모든 '\n'은 CR LF로 내보낸다. dev는 NULL이 아닌 직렬 장치다. kw_serial_write()처럼 송신 링이 가득 차면 스레드가
 *           기다린다. 기다릴 수 없는 호출자(핸들러, 부팅 중, 인터럽트 마스킹)는 잠금을 잡지 않고 폴링으로 손실 없이 전송한다.
 *           호출 한 번이 한 덩어리다. 호출 내내 모든 포트가 공유하는 mutex를 잡으므로 이 세 함수나 kw_serial_write_atomic()을
 *           호출한 스레드끼리는 텍스트가 섞이지 않는다. 일반 kw_serial_write()는 중간에 끼어들 수 있다. 출력 중 언로드되는
 *           프로그램은 자기 분량을 먼저 끝까지 쓴다. "%s" 뒤의 잘못된 포인터 등으로 호출 중 폴트가 나 스레드가 종료되면 그
 *           스레드의 출력은 일부만 남을 수 있고 다른 스레드는 계속 진행한다. 잘못된 장치라면 잠금과 서식 처리 전에
 *           KW_EINVAL을 반환한다. 그 외에는 텍스트 길이(추가한 CR 제외) 또는 쓰기 실패로 받은
 *           음수 KW_ENODEV, KW_ETIMEOUT을 반환한다. 폴트 핸들러를 제외한 모든 문맥에서 호출할 수 있다. Cortex-M3 스택은
 *           kw_serial_write() 외에 248바이트다. 핸들러에서는 KW_CFG_HANDLER_STACK_SIZE 크기의 스택을 쓰며 출력 호출 한 번이 약
 *           400바이트를 차지한다.
 */
int kw_serial_vprintf(const struct kw_device *dev, const char *fmt, va_list ap);
/**
 * \~english @brief kw_serial_vprintf() with the arguments behind the format.
 * \~korean  @brief 서식 뒤에 인자를 직접 나열하는 kw_serial_vprintf()다.
 */
int kw_serial_printf(const struct kw_device *dev, const char *fmt, ...) KW_PRINTF(2, 3);
/**
 * \~english @brief kw_serial_printf() to the console of the image, kw_console_dev().
 *           On a board without one KW_ENODEV, and nothing is formatted.
 * \~korean  @brief 이미지의 콘솔 kw_console_dev()에 kw_serial_printf()로 출력한다.
 *           콘솔이 없는 보드는 서식을 처리하지 않고 KW_ENODEV를 반환한다.
 */
int kw_printf(const char *fmt, ...) KW_PRINTF(1, 2);

#ifdef __cplusplus
}
#endif
#endif /* KW_FMT_H / KW_FMT_H 헤더 가드 끝. */
