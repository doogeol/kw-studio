/* Registers of the console of scripts/kwemu (class Console in its devices.py). It is no hardware: every number here is a
 * convention between that file, this one and tests/target/test_host.h.
 * scripts/kwemu의 콘솔 레지스터(devices.py의 Console 클래스). 하드웨어가 아니며 여기 있는 숫자는 모두 그 파일과 이 파일,
 * tests/target/test_host.h 사이에서 정한 값이다. */
#ifndef DRV_KW_EMU_CONSOLE_H
#define DRV_KW_EMU_CONSOLE_H

#include <kw/drivers/serial.h>
#include <kw/reg.h>

#define EMU_CONSOLE_DATA    0x00u           /* write: sends the low byte, there is always room
                                             * 쓰면 하위 바이트를 보낸다. 항상 빈자리가 있다. */
#define EMU_CONSOLE_EXIT    0x04u           /* write: ends the run with this exit code / 쓰면 이 종료 코드로 실행을 끝낸다. */
#define EMU_CONSOLE_RXDATA  0x08u           /* read: takes the oldest received byte; 0 without one
                                             * 읽으면 가장 먼저 받은 바이트를 꺼낸다. 없으면 0이다. */
#define EMU_CONSOLE_STATUS  0x0Cu           /* read only / 읽기 전용 */
#define EMU_CONSOLE_ST_RXNE     KW_BIT(0)   /* a received byte waits / 수신한 바이트가 대기 중이다. */
#define EMU_CONSOLE_ST_TXNF     KW_BIT(1)   /* always 1 / 항상 1 */

/* kw,qemu-console only. Same bits as STATUS. / kw,qemu-console 전용이다. STATUS와 비트가 같다. */
#define EMU_CONSOLE_IRQ_MASK 0x10u

struct kw_emu_console_data {
    struct kw_serial_port port;             /* first: the class core finds it at dev->data
                                             * 첫 멤버라 클래스 코어가 dev->data에서 찾는다. */
};

#endif /* DRV_KW_EMU_CONSOLE_H / DRV_KW_EMU_CONSOLE_H 헤더 가드 */
