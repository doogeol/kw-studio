/* Driver xspmi: the SPMI controller "kw,placeholder-spmi". THE IP IS INVENTED: it describes no real chip. It exists as the
 * register model tests/models/xspmi_model.c, so that the class can be tested, and as the pattern for the driver of a real
 * controller.
 * xspmi는 SPMI 컨트롤러 "kw,placeholder-spmi"의 드라이버다. 실제 칩을 나타내지 않는 가상의 IP다. 클래스 테스트용 레지스터 모델
 * tests/models/xspmi_model.c로 구현되어 있으며 실제 컨트롤러용 드라이버를 작성할 때 참고할 수 있다. */
#ifndef DRV_XSPMI_H
#define DRV_XSPMI_H

#include <stdint.h>
#include <kw/drivers/spmi.h>
#include <kw/drv_os.h>
#include <kw/reg.h>

/* ---- registers: 32 bits wide, offsets from res.base -----------------------------------------------------
 * 레지스터는 32비트이며 오프셋은 res.base 기준이다. */
#define XSPMI_CTRL      0x00u           /* RW / 읽기와 쓰기(RW) */
#define XSPMI_CTRL_EN       KW_BIT(0)
#define XSPMI_CTRL_IE       KW_BIT(1)   /* interrupt while EN and DONE are set
                                         * EN과 DONE이 함께 켜져 있는 동안 인터럽트가 발생한다. */
#define XSPMI_CMD       0x04u           /* WO: the write starts the sequence / WO. 쓰면 시퀀스가 시작된다. */
#define XSPMI_CMD_BYTE      KW_MASK(7, 0)   /* the command byte as on the wire / 선에 실리는 그대로의 명령 바이트 */
#define XSPMI_CMD_SID       KW_MASK(11, 8)  /* number of the slave or of the group / 슬레이브 또는 그룹 번호 */
#define XSPMI_CMD_GROUP     KW_BIT(12)
#define XSPMI_CMD_ABORT     KW_BIT(16)  /* written alone: ends a running sequence at once, without DONE. The only write that
                                         * is allowed while BUSY
                                         * 단독으로 쓰면 실행 중인 시퀀스를 DONE 없이 즉시 끝낸다. BUSY일 때 유일하게 허용되는
                                         * 쓰기다. */
#define XSPMI_ADDR      0x08u           /* RW, 16 bits: register address of the extended and long forms
                                         * RW, 16비트. 확장 형식과 긴 형식의 레지스터 주소 */
#define XSPMI_WDATA0    0x0Cu           /* RW, 4 words: bytes 0 to 15 to write, byte 0 in bits 7:0 of the first
                                         * RW, 4워드. 쓸 바이트 0~15를 담으며 바이트 0은 첫 워드의 비트 7:0에 있다. */
#define XSPMI_RDATA0    0x1Cu           /* RO, 4 words: the bytes read, in the same order
                                         * RO, 4워드. 읽은 바이트를 같은 순서로 담는다. */
#define XSPMI_STATUS    0x2Cu
#define XSPMI_ST_DONE       KW_BIT(0)   /* W1C: the sequence is finished / W1C. 시퀀스가 끝났다. */
#define XSPMI_ST_BUSY       KW_BIT(1)   /* RO / 읽기 전용(RO) */
#define XSPMI_ST_ACKBIT     KW_BIT(2)   /* RO: the answer to a write or a command; valid with DONE
                                         * RO. 쓰기 또는 명령에 대한 응답이며 DONE일 때 유효하다. */
#define XSPMI_ST_RDERR      KW_BIT(3)   /* RO: wrong parity in what was read, or nobody has answered; valid with DONE
                                         * RO. 읽은 데이터의 패리티가 잘못되었거나 응답이 없다. DONE일 때 유효하다. */

/* The data of a device: at most "data-words" of the binding, which a firmware reserves for a loadable driver.
 * 장치 데이터의 최대 크기는 바인딩의 "data-words"이며 펌웨어가 로드 가능한 드라이버용으로 확보한다. */
struct xspmi_data {
    struct kw_spmi_bus bus;             /* first: the class part / 맨 앞에 클래스 부분을 둔다. */
    struct kw_drv_wait wait;
    kw_drv_spin_t irq_lock;             /* STATUS, CMD and what follows: shared with the handler
                                         * STATUS, CMD와 다음 필드는 핸들러와 공유한다. */
    uint32_t status;                    /* STATUS of the finished sequence, valid after the wait
                                         * 끝난 시퀀스의 STATUS. 대기 뒤 유효하다. */
    uint8_t  on;                        /* clock on, IP enabled. Changed with both locks held; either one is enough to read it
                                         * 클록과 IP가 켜져 있다. 바꿀 때는 두 잠금을 모두 잡고 읽을 때는 하나만 잡아도 된다. */
};

#endif /* DRV_XSPMI_H / DRV_XSPMI_H 헤더 가드 끝 */
