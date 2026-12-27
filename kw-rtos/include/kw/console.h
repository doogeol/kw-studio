/**
 * @file
 * \~english @brief The console: output on the serial device that /chosen/stdout-path of the board names (KW_DT_CONSOLE).
 *
 *           All output here is polled: it works before the kernel runs, in a handler and with interrupts masked. The driver core
 *           brings the port up in kw_dev_init(0), before the scheduler starts; until then, after a failed probe and while the
 *           port is suspended, output is dropped. Bytes go out as they are: '\n' stays '\n'. Input: kw_serial_read(KW_DT_CONSOLE,
 *           ...).
 *
 *           On a board without a console, and in a firmware without the driver model, every call is an empty inline function.
 *
 *           For code of the firmware only: a module does not have the devicetree of the firmware. It writes with
 *           kw_serial_write() on a device from kw_dev_find().
 * \~korean  @brief 보드의 /chosen/stdout-path가 지정한 직렬 장치(KW_DT_CONSOLE)로 출력하는 콘솔이다.
 *           모두 폴링 방식이므로 커널 실행 전, 핸들러 안, 인터럽트를 막은 상태에서도 동작한다. 스케줄러 시작 전
 *           kw_dev_init(0)에서 드라이버 코어가 포트를 켠다. 그 전이나 probe 실패 후, 포트가 일시 중지된 동안에는 출력을 버린다.
 *           바이트를 그대로 내보내므로 '\n'도 '\n'으로 남는다. 입력은 kw_serial_read(KW_DT_CONSOLE, ...)를 쓴다. 콘솔 없는 보드나
 *           드라이버 모델 없는 펌웨어에서는 모든 호출이 빈 인라인 함수다. 펌웨어 코드 전용이다. 모듈에는 펌웨어 devicetree가
 *           없으므로 kw_dev_find()로 찾은 장치에 kw_serial_write()로 쓴다.
 */
#ifndef KW_CONSOLE_H
#define KW_CONSOLE_H

#include "devicetree_generated.h"   /* first: KW_DT_CONSOLE decides which half of this header the source gets
                                     * 먼저 포함한다. KW_DT_CONSOLE이 소스에서 쓸 헤더 부분을 결정한다. */
#include <stdint.h>
#include <kw/kw_config.h>

#ifdef __cplusplus
extern "C" {
#endif

#if KW_CFG_DRIVER_MODEL && defined(KW_DT_CONSOLE)
#include <kw/drivers/serial.h>

/**
 * \~english @brief Sends one byte; returns when it is in the transmit FIFO.
 *           A byte for which the FIFO has no room for 20 ms (flow control, a dead line) is dropped. Any context except a fault
 *           handler.
 * \~korean  @brief 한 바이트를 보내고 송신 FIFO에 들어가면 반환한다.
 *           흐름 제어나 회선 단절로 20 ms 동안 FIFO에 자리가 없으면 바이트를 버린다. fault 핸들러를 제외한 모든 문맥에서 쓴다.
 */
void kw_console_putc(char c);
/**
 * \~english @brief Sends `len` bytes; what the FIFO does not take within 20 ms ends the call.
 *           Any context except a fault handler.
 * \~korean  @brief `len`바이트를 보낸다.
 *           FIFO가 20 ms 안에 받지 못하면 호출을 끝낸다. fault 핸들러를 제외한 모든 문맥에서 쓴다.
 */
static inline void kw_console_write(const char *buf, uint32_t len)
{
    (void)kw_serial_write_polled(KW_DT_CONSOLE, buf, len);
}
/**
 * \~english @brief Sends a string without its NUL.
 *           As kw_console_write().
 * \~korean  @brief 끝의 NUL을 빼고 문자열을 보낸다.
 *           나머지는 kw_console_write()와 같다.
 */
void kw_console_puts(const char *s);

/**
 * \~english @brief Output function for a fault handler: kw_fault_print(info, kw_console_fault_putc, NULL).
 *           It takes no lock, because the faulted code may hold it, and does nothing while the console is not ready. The first
 *           call switches the transmit interrupt of the console off; from then on the interrupt handler leaves the transmit ring
 *           alone and every other output is polled, until kw_console_fault_end(). Output of other cores may fall between the
 *           characters. ctx: ignored. Fault handler only.
 * \~korean  @brief fault 핸들러의 출력 함수다.
 *           kw_fault_print(info, kw_console_fault_putc, NULL)로 쓴다. fault가 난 코드가 락을 잡고 있을 수 있어 락을 잡지 않으며
 *           콘솔이 준비되지 않으면 아무 일도 하지 않는다. 첫 호출이 콘솔 송신 인터럽트를 끈다. 그때부터
 *           kw_console_fault_end()까지 인터럽트 핸들러는 송신 링에 접근하지 않고 다른 출력도 모두 폴링한다. 글자 사이에 다른
 *           코어의 출력이 끼어들 수 있다. ctx는 무시한다. fault 핸들러 전용이다.
 */
void kw_console_fault_putc(void *ctx, char c);
/**
 * \~english @brief Ends what kw_console_fault_putc() began, for a fault that the system survives (KW_FAULT_KILL_THREAD): the
 *           transmit ring is used again, and what it still holds goes out with the next write or flush.
 *           Without this call output stays polled. Takes no lock, touches no hardware. Fault handler, before kw_fault_hook()
 *           returns, or thread.
 * \~korean  @brief 시스템이 계속 동작할 수 있는 fault(KW_FAULT_KILL_THREAD)에서 kw_console_fault_putc()가 시작한 처리를 끝낸다.
 *           송신 링을 다시 쓰며 남아 있는 내용은 다음 쓰기나 flush 때 내보낸다. 호출하지 않으면 계속 폴링한다. 락을 잡거나
 *           하드웨어를 건드리지 않는다. kw_fault_hook()이 반환하기 전 fault 핸들러에서 또는 스레드에서 호출한다.
 */
void kw_console_fault_end(void);

#else
static inline void kw_console_putc(char c) { (void)c; }
static inline void kw_console_write(const char *buf, uint32_t len) { (void)buf; (void)len; }
static inline void kw_console_puts(const char *s) { (void)s; }
static inline void kw_console_fault_putc(void *ctx, char c) { (void)ctx; (void)c; }
static inline void kw_console_fault_end(void) { }
#endif

#ifdef __cplusplus
}
#endif
#endif /* KW_CONSOLE_H / KW_CONSOLE_H 끝 */
