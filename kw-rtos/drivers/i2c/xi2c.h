/* Driver xi2c: the I2C controller "kw,placeholder-i2c". THE IP IS INVENTED: it describes no real chip. It exists as the
 * register model tests/models/xi2c_model.c, so that the class can be tested, and as the pattern for the driver of a real
 * controller.
 * xi2c는 I2C 컨트롤러 "kw,placeholder-i2c"의 드라이버다. 실제 칩을 나타내지 않는 가상의 IP다. 클래스 테스트용 레지스터 모델
 * tests/models/xi2c_model.c로 구현되어 있으며 실제 컨트롤러용 드라이버를 작성할 때 참고할 수 있다. */
#ifndef DRV_XI2C_H
#define DRV_XI2C_H

#include <stdint.h>
#include <kw/drivers/i2c.h>
#include <kw/drv_os.h>
#include <kw/reg.h>

/* ---- registers: 32 bits wide, offsets from res.base -----------------------------------------------------
 * 레지스터는 32비트이며 오프셋은 res.base 기준이다. */
#define XI2C_CTRL       0x00u           /* RW / 읽기와 쓰기(RW) */
#define XI2C_CTRL_EN        KW_BIT(0)   /* 0: engine and target role off, the lines released, all causes cleared
                                         * 0이면 엔진과 타깃 역할을 끄고 선을 놓으며 모든 원인 비트를 지운다. */
#define XI2C_CTRL_IE        KW_BIT(1)   /* interrupt while EN and one of DONE ARB T_STOP T_RS T_ERR is set
                                         * EN과 DONE, ARB, T_STOP, T_RS, T_ERR 중 하나가 함께 켜져 있는 동안 인터럽트가
                                         * 발생한다. */
#define XI2C_CTRL_TGT_EN    KW_BIT(2)   /* answer to the addresses in OWN; an exchange that is running goes on without it
                                         * OWN의 주소에 응답한다. 진행 중인 교환은 이 비트가 꺼져도 계속된다. */
#define XI2C_CTRL_TIE       KW_BIT(3)   /* interrupt while EN and one of T_ADDR T_RX T_TX is set: off while the clock is held
                                         * EN과 T_ADDR, T_RX, T_TX 중 하나가 함께 켜져 있는 동안 인터럽트가 발생한다. 클록을
                                         * 잡고 있는 동안에는 끈다. */
#define XI2C_CTRL_WAKE      KW_BIT(4)   /* the comparison goes on without the input clock: an own address holds SCL and raises
                                         * the wake-up request of the chip
                                         * 입력 클록 없이도 비교를 계속한다. 자체 주소가 오면 SCL을 잡고 칩에 깨우기를
                                         * 요청한다. */
#define XI2C_CLKDIV     0x04u           /* RW, 16 bits: SCL rate = input clock / (4 x (CLKDIV + 1))
                                         * RW, 16비트. SCL 속도 = 입력 클록 / (4 x (CLKDIV + 1)) */
#define XI2C_CLKDIV_MAX     0xFFFFu
#define XI2C_DATA       0x08u           /* RW, 8 bits, controller role: byte to send, byte received
                                         * RW, 8비트. 컨트롤러 역할에서 보낼 바이트와 받은 바이트 */
#define XI2C_CMD        0x0Cu           /* WO: exactly one bit per write; NACK goes with READ
                                         * WO. 한 번에 정확히 한 비트만 쓴다. NACK는 READ와 함께 쓴다. */
#define XI2C_CMD_START      KW_BIT(0)   /* START or repeated START, then DATA goes out as the address byte
                                         * START 또는 반복 START 뒤 DATA를 주소 바이트로 보낸다. */
#define XI2C_CMD_WRITE      KW_BIT(1)   /* sends DATA / DATA를 보낸다. */
#define XI2C_CMD_READ       KW_BIT(2)   /* receives a byte into DATA / 한 바이트를 DATA로 받는다. */
#define XI2C_CMD_STOP       KW_BIT(3)
#define XI2C_CMD_NACK       KW_BIT(4)   /* answer the byte with NACK: the last one of a message
                                         * 메시지의 마지막 바이트에 NACK로 응답한다. */
#define XI2C_CMD_RECOVER    KW_BIT(5)   /* 9 clock pulses, then STOP / 클록 펄스 9회 뒤 STOP */
#define XI2C_CMD_ABORT      KW_BIT(6)   /* ends the running command at once, without DONE, and releases both lines. The
                                         * only write that is allowed while ACTIVE
                                         * 진행 중인 명령을 DONE 없이 즉시 끝내고 두 선을 놓는다. ACTIVE 동안 유일하게 허용되는
                                         * 쓰기다. */
#define XI2C_STATUS     0x10u
#define XI2C_ST_DONE        KW_BIT(0)   /* W1C: the command is finished / W1C. 명령이 끝났다. */
#define XI2C_ST_NACK        KW_BIT(1)   /* RO: the byte sent was not acknowledged; valid with DONE
                                         * RO. 보낸 바이트에 ACK가 오지 않았다. DONE일 때 유효하다. */
#define XI2C_ST_ARB         KW_BIT(2)   /* W1C: arbitration lost; the command has ended, the bus is somebody else's
                                         * W1C. 중재에서 졌다. 명령이 끝났고 다른 쪽이 버스를 소유한다. */
#define XI2C_ST_BUSBUSY     KW_BIT(3)   /* RO: between a START and a STOP, whoever made it
                                         * RO. 누가 보냈든 START와 STOP 사이다. */
#define XI2C_ST_SCLLOW      KW_BIT(4)   /* RO: somebody holds the clock line low / RO. 누군가 클록 선을 저레벨로 잡고 있다. */
#define XI2C_ST_ACTIVE      KW_BIT(5)   /* RO: a command is running / RO. 명령 실행 중이다. */
/* Target role. SCL is held low while T_ADDR, T_RX or T_TX is set.
 * 타깃 역할에서 T_ADDR, T_RX, T_TX 중 하나가 켜져 있는 동안 SCL을 저레벨로 유지한다. */
#define XI2C_ST_T_ADDR      KW_BIT(8)   /* RO: own address seen; cleared by writing TACK
                                         * RO. 자체 주소를 감지했다. TACK를 쓰면 지워진다. */
#define XI2C_ST_T_READ      KW_BIT(9)   /* RO: direction of that exchange, 1 = the other controller reads
                                         * RO. 교환 방향을 나타낸다. 1이면 상대 컨트롤러가 읽는다. */
#define XI2C_ST_T_RX        KW_BIT(10)  /* RO: a byte waits in TDATA; cleared by writing TACK
                                         * RO. TDATA에 한 바이트가 대기 중이다. TACK를 쓰면 지워진다. */
#define XI2C_ST_T_TX        KW_BIT(11)  /* RO: the next byte is needed; cleared by writing TDATA
                                         * RO. 다음 바이트가 필요하다. TDATA를 쓰면 지워진다. */
#define XI2C_ST_T_STOP      KW_BIT(12)  /* W1C: STOP has ended the exchange / W1C. STOP으로 교환이 끝났다. */
#define XI2C_ST_T_RS        KW_BIT(13)  /* W1C: a repeated START has ended it / W1C. 반복 START로 교환이 끝났다. */
#define XI2C_ST_T_ERR       KW_BIT(14)  /* W1C: START or STOP inside a byte has ended it; T_ADDR, T_RX and T_TX are gone
                                         * W1C. 바이트 도중 START나 STOP이 와서 교환이 끝났다. T_ADDR, T_RX, T_TX는 지워졌다. */
#define XI2C_ST_T_DROP      KW_BIT(15)  /* RO, with one of the three: the byte written to TDATA last was not sent
                                         * RO. 위 세 비트 중 하나와 함께 켜지면 TDATA에 마지막으로 쓴 바이트가 전송되지 않았다. */
#define XI2C_ST_T_RSA       KW_BIT(16)  /* RO, with T_ADDR: the address followed a repeated START
                                         * RO. T_ADDR와 함께 켜지면 반복 START 뒤에 주소가 왔다. */
#define XI2C_ST_T_GC        KW_BIT(17)  /* RO, with T_ADDR: general call / RO. T_ADDR와 함께 켜지면 일반 호출이다. */
#define XI2C_ST_T_SLOT(st)  (((st) >> 20) & 3u)     /* RO, with T_ADDR: number of the OWN register
                                                     * RO. T_ADDR와 함께 표시되는 OWN 레지스터 번호 */
#define XI2C_ST_T_MATCH(st) (((st) >> 24) & 0x7Fu)  /* RO, with T_ADDR: the address on the bus
                                                     * RO. T_ADDR와 함께 표시되는 버스상의 주소 */
#define XI2C_TDATA      0x18u           /* RW, 8 bits, target role: byte received, byte to send
                                         * RW, 8비트. 타깃 역할에서 받은 바이트와 보낼 바이트 */
#define XI2C_TACK       0x1Cu           /* WO: 0 acknowledges the address or the byte received, 1 refuses it. An answer
                                         * that an error has overtaken (T_ERR, and nothing waits) is ignored, in TDATA, too:
                                         * no driver can close the time between its look at STATUS and its write
                                         * WO. 0은 주소나 받은 바이트에 ACK를 보내고 1은 거부한다. 오류가 앞선 응답(T_ERR이며
                                         * 대기 중인 요청이 없음)은 TDATA에서도 무시한다. 어느 드라이버도 STATUS 확인과 쓰기
                                         * 사이의 시간차를 없앨 수 없기 때문이다. */
#define XI2C_OWN(n)     (0x20u + 4u * (n))  /* RW, n = 0 to 3: own address in bits 6:0, address bits not compared in 14:8
                                             * RW, n = 0~3. 비트 6:0은 자체 주소, 14:8은 비교하지 않을 주소 비트다. */
#define XI2C_OWN_ON         KW_BIT(15)
#define XI2C_OWN_GC         KW_BIT(16)  /* answer to a write to address 0, too / 주소 0에 대한 쓰기에도 응답한다. */
#define XI2C_OWNS       4u

/* The data of a device.
 * 장치 데이터 */
struct xi2c_data {
    struct kw_i2c_bus bus;              /* first: the class part / 맨 앞에 클래스 부분을 둔다. */
    struct kw_drv_wait wait;
    /* What follows, CTRL and CMD are shared with the handler: bus.irq_lock.
     * 다음 필드와 CTRL, CMD는 핸들러와 공유하므로 bus.irq_lock으로 보호한다. */
    const struct kw_i2c_msg *msg;       /* the message that is running / 진행 중인 메시지 */
    uint32_t ctrl;                      /* what CTRL holds / CTRL의 현재 값 */
    uint16_t pos;                       /* bytes of msg that are done / 처리가 끝난 msg의 바이트 수 */
    uint8_t  state;                     /* ST_* in xi2c.c: what the command in flight does
                                         * xi2c.c의 ST_*로 진행 중인 명령의 동작을 표시한다. */
    int8_t   result;                    /* of the command chain, valid after the wait / 명령 열의 결과. 대기 뒤에 유효하다. */
#if KW_CFG_I2C_TARGET
    uint8_t  held;                      /* HELD_* in xi2c.c: what waits for an answer while the clock is held
                                         * xi2c.c의 HELD_*로 클록을 잡고 응답을 기다리는 항목을 표시한다. */
    uint8_t  own;                       /* bit n: OWN(n) is on / 비트 n이 켜지면 OWN(n)이 활성화된다. */
#endif
    uint8_t  need_stop;                 /* a STOP is owed: SCL was held. Bus lock
                                         * SCL을 잡고 있어 STOP을 아직 보내야 한다. 버스 잠금으로 보호한다. */
    uint8_t  on;                        /* the registers have a clock. Changed with both locks held; either one is enough to
                                         * read it
                                         * 레지스터에 클록이 공급된다. 바꿀 때는 두 잠금을 모두 잡고 읽을 때는 하나만 잡아도
                                         * 된다. */
};

#endif /* DRV_XI2C_H / DRV_XI2C_H 헤더 가드 끝 */
