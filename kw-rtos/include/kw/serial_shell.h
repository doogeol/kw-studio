/**
 * @file
 * \~english @brief A shell (kw/kw_shell.h) that talks over a serial device.
 *
 *               kw_shell_serial_io(&io, KW_DT_CONSOLE);
 *               kw_shell_init(&sh, &io);
 *               kw_shell_start(&sh, stack, sizeof stack, prio);
 *
 *           Compiled in with class "serial" and KW_CFG_SHELL.
 * \~korean  @brief 직렬 장치로 통신하는 셸(kw/kw_shell.h)이다.
 *           kw_shell_serial_io(&io, KW_DT_CONSOLE); kw_shell_init(&sh, &io); kw_shell_start(&sh, stack, sizeof stack, prio);
 *           순서로 쓴다. "serial" 클래스와 KW_CFG_SHELL을 쓸 때 포함된다.
 */
#ifndef KW_SERIAL_SHELL_H
#define KW_SERIAL_SHELL_H

#include <kw/device.h>
#include <kw/kw_shell.h>

#ifdef __cplusplus
extern "C" {
#endif

#if KW_CFG_DRIVER_MODEL && KW_CFG_SHELL
/**
 * \~english @brief Fills `io` with functions that read and write `dev`, a device of class "serial".
 *             getc   one byte of kw_serial_read() with the time-out of the shell. A time-out is reported at once. Any other
 *                    failure, such as KW_ENODEV of a suspended port, only after a sleep of 100 ms: the shell asks again
 *                    immediately and would otherwise spin at its priority, for example against the thread that is suspending the
 *                    system.
 *             putc   kw_serial_write_atomic(): the character does not fall into a line that another thread writes with that call.
 *             write  the same call for a whole line, where a stream has this member (KW_SHELL_WRITE).
 *           read   as getc, but all bytes that wait, where a stream has this member (KW_CFG_UPDATE_SHELL). KW_OK, also for a port
 *                  that is not ready. KW_EINVAL for a missing io or an invalid serial device. In either case io is left
 *                  unchanged. Thread or boot.
 * \~korean  @brief `io`에 "serial" 클래스 장치 `dev`의 읽기와 쓰기 함수를 채운다.
 *           getc는 셸 타임아웃으로 kw_serial_read()를 호출해 한 바이트를 읽는다. 타임아웃은 즉시 알린다. 일시 중지된 포트의
 *           KW_ENODEV 같은 다른 오류는 100 ms 잠든 뒤 알린다. 셸이 바로 재시도하므로 그대로 두면 자기 우선순위로 계속 돌면서
 *           시스템을 일시 중지하는 스레드 등의 실행을 방해할 수 있다. putc는 kw_serial_write_atomic()으로 다른 스레드가 같은
 *           함수로 쓰는 행에 문자가 섞이지 않게 한다. write가 있는 스트림(KW_SHELL_WRITE)은 같은 호출로 한 행 전체를 쓴다. read가
 *           있는 스트림(KW_CFG_UPDATE_SHELL)은 getc처럼 동작하되 대기 중인 바이트를 모두 읽는다. 포트가 준비되지 않아도 KW_OK다.
 *           io가 없거나 시리얼 장치가 아니면 io를 변경하지 않고 KW_EINVAL을 반환한다. 스레드나 부팅 중에 쓴다.
 */
int kw_shell_serial_io(kw_shell_io_t *io, const struct kw_device *dev);
#endif

#ifdef __cplusplus
}
#endif
#endif /* KW_SERIAL_SHELL_H / KW_SERIAL_SHELL_H 끝 */
