/**
 * @file
 * \~english @brief Frames for the target role of class i2c (KW_CFG_I2C_MAP): what another controller writes to and reads from one
 *           of our addresses, command by command, with the code of the application in control.
 *
 *           On the bus a frame looks like this; every count begins at 0, and only the application knows them:
 *
 *               write   DEV+W | SUB[s] | LEN[l] | PARA[p] | DATA[d] | STOP
 *               read    DEV+W | SUB[s] | LEN[l] | PARA[p] | repeated START, DEV+R | DATA[d] | STOP DEV+R | DATA[d] | STOP
 *                       a read alone: s = l = p = 0
 *
 *           A COMMAND is what one SUB means. Its function sees the whole frame, address bytes included, at the points that the
 *           command names (`at`): at the SUB, at every byte, when a part is complete, at the read, at STOP, at an error. There it
 *           says how long the next parts are, acknowledges, refuses or holds the clock, and gives the answer. Between two points
 *           the class core collects the bytes without a call. A command without a function follows its fixed rules: a register is
 *           a constant. A UNIT is one function of a device: a table of commands, or one command for every SUB. A PORT is one own
 *           address of a controller. Several units can share a port, and one unit can serve several ports; the USE that links the
 *           two carries the argument of the unit there: the state that outlives a frame.
 *
 *               static const struct kw_i2c_cmd cmds[] = {
 *                   { .sub = 0x00, .flags = KW_I2C_C_R,  .data = 1, .mem = (void *)&id },
 *                   { .sub = 0x02, .flags = KW_I2C_C_RW, .data = 2, .mem = &limit,
 *                     .at = KW_I2C_AT_DATA, .fn = kw_i2c_do_sem, .obj = &limit_changed },
 *                   { .sub = 0x40, .flags = KW_I2C_C_W, .para = 1, .at = KW_I2C_AT_PARA | KW_I2C_AT_DATA, .fn = my_command },
 *               };
 *               static const struct kw_i2c_unit unit = { .cmds = cmds, .n = 3, .sub_len = 1 };
 *               static struct kw_i2c_port port;
 *               static struct kw_i2c_use use;
 *               static uint8_t room[40];
 *               r = kw_i2c_port_bind(&port, bus, &(struct kw_i2c_target){ .addr = 0x48 }, room, sizeof room);
 *               r = kw_i2c_port_attach(&port, &use, &unit, &my_state, 0);
 *
 *           Who gets a frame. The units of the port are asked in the order in which they were attached, those with the shorter
 *           SUB first. A unit claims a SUB with its table, else with `any`; the first claim wins, and its function may pass the
 *           frame on at KW_I2C_AT_SUB. Nobody: NACK. A SUB of more than 4 bytes, or one whose length its own bytes tell, belongs
 *           to a unit with sub_len 0, whose function takes it as PARA. A read alone goes to the units with sub_len 0 first, else
 *           to the command of the last write frame of the port, unless that one was refused, or broke off, right behind its SUB.
 *
 *           A write part that a repeated START ends stays open if no DATA came and the command may be read: the read that follows
 *           goes on with it. The class does not see a repeated START for another device: then KW_I2C_AT_STOP comes late, at the
 *           next START for this port. How many bytes PARA has may be known to nobody before its end: KW_I2C_C_PVAR.
 *
 *           Nothing is dropped in silence. A byte behind the last one that is expected, DATA that may not be written and a byte
 *           that does not fit into the room of the port are answered with NACK, as far as the controller can; a frame that ends
 *           inside SUB, LEN, PARA or DATA (without KW_I2C_C_VAR) is dropped. Each is counted in kw_i2c_port.stat[], and the
 *           command gets KW_I2C_AT_ERR.
 *
 *           All of it stands on kw_i2c_target_register(); a protocol that is no sequence of frames is a handler of its own there.
 * \~korean  @brief i2c 클래스의 타깃 역할에서 쓰는 프레임(KW_CFG_I2C_MAP).
 *           응용 코드가 명령별로 다른 컨트롤러가 우리 주소 하나에 쓰고 읽을 내용을 제어한다. 버스에서 프레임은 다음 형식이다. 각
 *           길이는 0부터 시작하며 응용만 그 값을 안다. 쓰기 DEV+W | SUB[s] | LEN[l] | PARA[p] | DATA[d] | STOP 읽기 DEV+W |
 *           SUB[s] | LEN[l] | PARA[p] | 반복 START, DEV+R | DATA[d] | STOP 단독 읽기 DEV+R | DATA[d] | STOP 이때 s = l = p =
 *           0이다. 명령(COMMAND)은 SUB 하나가 뜻하는 동작이다. 명령의 함수는 지정한 시점(`at`)마다 주소 바이트를 포함한 프레임
 *           전체를 본다. SUB 수신, 바이트마다, 각 부분 완성, 읽기, STOP, 오류 시점이다. 이때 다음 부분의 길이와 응답을 정하고
 *           ACK, 거부 또는 클록 대기를 선택한다. 시점 사이에는 클래스 코어가 함수 호출 없이 바이트를 모은다. 함수가 없는 명령은
 *           고정 규칙을 따른다. 예를 들어 상수 레지스터가 있다. 유닛(UNIT)은 장치의 기능 하나다. 명령 표를 쓰거나 모든 SUB에 명령
 *           하나를 쓴다. 포트(PORT)는 컨트롤러의 자체 주소 하나다. 여러 유닛이 포트 하나를 공유할 수 있고 유닛 하나가 여러 포트를
 *           처리할 수도 있다. 둘을 잇는 USE는 해당 포트에서 쓸 유닛 인자, 즉 프레임이 끝나도 유지할 상태를 담는다. static const
 *           struct kw_i2c_cmd cmds[] = { { .sub = 0x00, .flags = KW_I2C_C_R, .data = 1, .mem = (void *)&id }, { .sub = 0x02,
 *           .flags = KW_I2C_C_RW, .data = 2, .mem = &limit, .at = KW_I2C_AT_DATA, .fn = kw_i2c_do_sem, .obj = &limit_changed }, {
 *           .sub = 0x40, .flags = KW_I2C_C_W, .para = 1, .at = KW_I2C_AT_PARA | KW_I2C_AT_DATA, .fn = my_command }, }; static
 *           const struct kw_i2c_unit unit = { .cmds = cmds, .n = 3, .sub_len = 1 }; static struct kw_i2c_port port; static struct
 *           kw_i2c_use use; static uint8_t room[40]; r = kw_i2c_port_bind(&port, bus, &(struct kw_i2c_target){ .addr = 0x48 },
 *           room, sizeof room); r = kw_i2c_port_attach(&port, &use, &unit, &my_state, 0); 프레임을 처리할 유닛은 SUB가 짧은
 *           유닛부터 포트에 붙인 순서로 찾는다. 유닛은 표에서 SUB를 찾고 없으면 `any`로 처리한다. 처음 일치한 유닛이 맡으며 해당
 *           함수가 KW_I2C_AT_SUB에서 다음 유닛에 넘길 수 있다. 아무도 맡지 않으면 NACK이다. SUB가 4바이트를 넘거나 내용에 따라
 *           길이가 정해지면 sub_len이 0인 유닛의 함수가 PARA로 받는다. 단독 읽기는 먼저 sub_len이 0인 유닛에 보낸다. 없으면 직전
 *           쓰기가 거부됐거나 SUB 직후 끊긴 경우를 제외하고 그 포트의 마지막 쓰기 프레임 명령에 보낸다. 반복 START로 쓰기 부분이
 *           끝났을 때 DATA가 오지 않았고 읽을 수 있는 명령이면 열린 상태로 둔다. 이어지는 읽기는 그 명령을 계속한다. 클래스는
 *           다른 장치로 향한 반복 START를 감지하지 못하므로 이때 KW_I2C_AT_STOP은 해당 포트의 다음 START에서 뒤늦게 온다. PARA가
 *           끝날 때까지 길이를 모를 수도 있다(KW_I2C_C_PVAR). 오류를 조용히 버리지 않는다. 예상한 마지막 바이트 뒤에 온 바이트,
 *           쓸 수 없는 DATA, 포트 공간을 넘는 바이트에는 컨트롤러가 지원하는 한 NACK으로 답한다. SUB, LEN, PARA 또는
 *           DATA(KW_I2C_C_VAR 없음) 도중에 끝난 프레임은 버린다. 각각 kw_i2c_port.stat[]에 세고 명령에는 KW_I2C_AT_ERR를 알린다.
 *           이 기능은 모두 kw_i2c_target_register() 위에 구현했다. 프레임의 연속으로 나타낼 수 없는 프로토콜은 거기에 별도
 *           핸들러를 등록한다.
 */
#ifndef KW_DRIVERS_I2C_MAP_H
#define KW_DRIVERS_I2C_MAP_H

#include <kw/drivers/i2c.h>

#if KW_CFG_I2C_MAP
struct kw_i2c_cmd;
struct kw_i2c_port;

/* ---- the frame -------------------------------------------------------------------------------------------------------
 * 프레임 */
/**
 * \~english @brief Where the function of a command runs: bits of kw_i2c_cmd.at, and `ev` of the call.
 *           The point of a part that is empty comes together with the point before it, in this order. A received byte is answered
 *           by the last call that it causes.
 * \~korean  @brief 명령 함수를 실행할 시점.
 *           kw_i2c_cmd.at의 비트이며 호출 시 `ev`로 전달한다. 빈 부분의 시점은 앞 시점과 함께 아래 순서대로 온다. 받은 바이트에
 *           대한 응답은 그 바이트가 일으킨 마지막 호출이 정한다.
 */
#define KW_I2C_AT_SUB  0x0001u      /**<
     * \~english @brief SUB is complete (sub_len 0: the address byte) and this command has claimed it
     * \~korean  @brief SUB가 완성되고(sub_len이 0이면 주소 바이트 수신) 이 명령이 처리를 맡았다.
     */
#define KW_I2C_AT_BYTE 0x0002u      /**<
     * \~english @brief every byte behind SUB: f->byte; f->n and f->got count it already.
     *           It comes before the point that the byte completes
     * \~korean  @brief SUB 뒤의 각 바이트(f->byte).
     *           이미 f->n과 f->got에 포함했다. 이 바이트로 완성되는 부분의 이벤트보다 먼저 온다.
     */
#define KW_I2C_AT_LEN  0x0004u      /**<
     * \~english @brief LEN is in: f->len.
     *           The function says what it counts: kw_i2c_frame_set()
     * \~korean  @brief LEN을 f->len에 받았다.
     *           함수는 kw_i2c_frame_set()으로 길이에 포함되는 부분을 정한다.
     */
#define KW_I2C_AT_PARA 0x0008u      /**<
     * \~english @brief f->p bytes of PARA are in.
     *           The function may ask for more, then the point comes again
     * \~korean  @brief PARA를 f->p바이트 받았다.
     *           함수가 더 요청하면 이 시점이 다시 온다.
     */
#define KW_I2C_AT_DATA 0x0010u      /**<
     * \~english @brief write: f->d bytes of DATA are in (it may ask for more, too), or the room of kw_i2c_frame_recv() is full.
     *           Not when STOP comes earlier
     * \~korean  @brief 쓰기에서 DATA를 f->d바이트 받았거나(추가 요청 가능) kw_i2c_frame_recv()의 공간이 찼다.
     *           STOP이 먼저 오면 발생하지 않는다.
     */
#define KW_I2C_AT_READ 0x0020u      /**<
     * \~english @brief DEV+R, behind a repeated START or alone, before its ACK: give the answer.
     *           Without one the rule answers from `mem`
     * \~korean  @brief 반복 START 뒤 또는 단독으로 DEV+R이 왔다.
     *           ACK 전에 응답을 준다. 없으면 규칙에 따라 `mem`에서 응답한다.
     */
#define KW_I2C_AT_TX   0x0040u      /**<
     * \~english @brief everything given went out and more is wanted: give 1 byte or many.
     *           None, or a negative result: 0xFF is sent to the end. f->got: bytes sent so far
     * \~korean  @brief 준 데이터를 모두 보냈는데 더 요청한다.
     *           1바이트 이상 준다. 없거나 결과가 음수면 끝까지 0xFF를 보낸다. f->got은 지금까지 보낸 바이트 수다.
     */
#define KW_I2C_AT_STOP 0x0080u      /**<
     * \~english @brief the frame has ended without an error.
     *           f->got: bytes of DATA received, or sent. A negative result is only counted (KW_I2C_FAIL_REFUSED): there is no
     *           byte to refuse
     * \~korean  @brief 오류 없이 프레임이 끝났다.
     *           f->got은 받거나 보낸 DATA 바이트 수다. 거부할 바이트가 없으므로 음수 결과는 횟수만 센다(KW_I2C_FAIL_REFUSED).
     */
#define KW_I2C_AT_ERR  0x0100u      /**<
     * \~english @brief the frame was refused, by the function itself too, cut short or broken: f->why.
     *           The result is ignored. A frame that this command has claimed ends with exactly one of KW_I2C_AT_STOP and
     *           KW_I2C_AT_ERR, unless its unit or port goes
     * \~korean  @brief 프레임을 거부했거나(함수 자체의 거부 포함) 중간에 끊겼거나 깨졌다.
     *           원인은 f->why이며 반환값은 무시한다. 유닛이나 포트가 사라지지 않는 한 이 명령이 맡은 프레임은 KW_I2C_AT_STOP과
     *           KW_I2C_AT_ERR 중 정확히 하나로 끝난다.
     */
/**
 * \~english @brief A result of KW_I2C_AT_SUB, besides KW_I2C_T_*: the frame is not ours, the next unit that claims this SUB gets
 *           it.
 * \~korean  @brief KW_I2C_AT_SUB에서 KW_I2C_T_* 외에 반환할 수 있는 값.
 *           우리 프레임이 아니므로 이 SUB를 맡을 다음 유닛에 넘긴다.
 */
#define KW_I2C_F_PASS  2

/**
 * \~english @brief Why a frame has failed: f->why, index of kw_i2c_port.stat[].
 * \~korean  @brief 프레임 실패 원인.
 *           f->why 값이며 kw_i2c_port.stat[]의 인덱스다.
 */
enum {
    KW_I2C_FAIL_UNKNOWN,            /**<
         * \~english @brief nobody claims the SUB
         * \~korean  @brief SUB를 맡는 유닛 없음
         */
    KW_I2C_FAIL_ACCESS,             /**<
         * \~english @brief a write to what may only be read, or the other way round
         * \~korean  @brief 읽기 전용에 쓰거나 쓰기 전용에서 읽음
         */
    KW_I2C_FAIL_LENGTH,             /**<
         * \~english @brief too many bytes, too few, or no room for them
         * \~korean  @brief 바이트가 너무 많거나 적거나 담을 공간이 없음
         */
    KW_I2C_FAIL_REFUSED,            /**<
         * \~english @brief the function said no, or could not hold
         * \~korean  @brief 함수가 거부했거나 클록을 잡지 못함
         */
    KW_I2C_FAIL_CHECK,              /**<
         * \~english @brief wrong PEC (KW_I2C_C_PEC)
         * \~korean  @brief PEC 오류(KW_I2C_C_PEC)
         */
    KW_I2C_FAIL_ABORT,              /**<
         * \~english @brief bus error, or a hold took too long
         * \~korean  @brief 버스 오류 또는 클록 대기 시간 초과
         */
    KW_I2C_FAIL_N
};

/**
 * \~english @brief A frame from START to STOP.
 *           The function may read everything and changes it only with the calls below.
 * \~korean  @brief START부터 STOP까지의 프레임.
 *           함수는 모든 내용을 읽을 수 있으나 변경은 아래 함수로만 한다.
 */
struct kw_i2c_frame {
    uint8_t *b;                     /**<
         * \~english @brief every byte as it stood on the bus: b[0] DEV+W (or DEV+R), SUB, LEN, PARA, DATA; b[rd] DEV+R.
         *           Without the DATA that went to the room of kw_i2c_frame_recv()
         * \~korean  @brief 버스에 나온 순서대로 b[0]에 DEV+W(또는 DEV+R), 이어서 SUB, LEN, PARA, DATA를 담는다.
         *           b[rd]에는 DEV+R이 있다. kw_i2c_frame_recv()의 공간에 넣은 DATA는 제외한다.
         */
    uint32_t d;                     /**<
         * \~english @brief bytes of DATA: expected, or the answer of the rule
         * \~korean  @brief 예상한 DATA 바이트 수 또는 규칙이 정한 응답의 바이트 수
         */
    uint32_t got;                   /**<
         * \~english @brief bytes of DATA received, or sent
         * \~korean  @brief 받거나 보낸 DATA 바이트 수
         */
    uint16_t n, cap;                /**<
         * \~english @brief bytes in b, and its size: an answer may be built behind them (kw_i2c_frame_room())
         * \~korean  @brief b에 든 바이트 수와 b의 크기.
         *           그 뒤에 응답을 만들 수 있다(kw_i2c_frame_room()).
         */
    uint16_t p;                     /**<
         * \~english @brief bytes of PARA
         * \~korean  @brief PARA의 바이트 수
         */
    uint16_t rd;                    /**<
         * \~english @brief index of DEV+R in b; 0: none, or the read came alone
         * \~korean  @brief b에서 DEV+R의 인덱스.
         *           0이면 없거나 단독 읽기다.
         */
    uint8_t  s, l;                  /**<
         * \~english @brief bytes of SUB and of LEN
         * \~korean  @brief SUB와 LEN의 바이트 수
         */
    uint8_t  byte;                  /**<
         * \~english @brief the byte that has just come
         * \~korean  @brief 방금 받은 바이트
         */
    uint8_t  why;                   /**<
         * \~english @brief KW_I2C_AT_ERR: KW_I2C_FAIL_*
         * \~korean  @brief KW_I2C_AT_ERR일 때 KW_I2C_FAIL_* 값
         */
    uint8_t  ph, fl;                /**<
         * \~english @brief class
         * \~korean  @brief 클래스용
         */
    uint16_t idx;                   /**<
         * \~english @brief sub - cmd->sub: which one of a run
         * \~korean  @brief sub - cmd->sub로 연속 범위에서 몇 번째인지 나타낸다.
         */
    uint32_t sub, len;              /**<
         * \~english @brief SUB and LEN as numbers; len 0 before it is in, and without LEN
         * \~korean  @brief 숫자로 나타낸 SUB와 LEN.
         *           LEN을 받기 전이거나 LEN이 없으면 len은 0이다.
         */
    const struct kw_i2c_cmd *cmd;   /**<
         * \~english @brief the command: cmd->obj and cmd->aux are the function's own
         * \~korean  @brief 명령 정보.
         *           cmd->obj와 cmd->aux는 함수가 직접 쓴다.
         */
    void    *arg;                   /**<
         * \~english @brief that of kw_i2c_port_attach(): the state that outlives the frame
         * \~korean  @brief kw_i2c_port_attach()에 준 인자.
         *           프레임이 끝나도 유지하는 상태다.
         */
    struct kw_i2c_port *port;
    uint32_t token;                 /**<
         * \~english @brief names a hold that begins with this call; never 0
         * \~korean  @brief 이번 호출로 시작하는 클록 대기를 식별한다.
         *           0이 되지 않는다.
         */
    uint8_t *io;                    /**<
         * \~english @brief class: the room or the answer, and its bytes
         * \~korean  @brief 클래스용으로 확보한 공간 또는 응답과 그 바이트 수
         */
    uint16_t ion;
    uint8_t  sr;                    /**<
         * \~english @brief 1: the exchange began with a repeated START; at KW_I2C_AT_STOP: it ended with one.
         *           It tells a read right behind a write with DATA from a read alone, after a STOP
         * \~korean  @brief 1이면 반복 START로 교환을 시작했다.
         *           KW_I2C_AT_STOP에서는 반복 START로 끝났다는 뜻이다. DATA가 있는 쓰기 직후의 읽기와 STOP 뒤의 단독 읽기를
         *           구분한다.
         */
};
/**
 * \~english @brief Function of a command; ev: one KW_I2C_AT_* that the command asked for.
 *           Returns
 *             KW_I2C_T_ACK    go on: the byte is acknowledged
 *             negative        NACK: the rest of the frame is refused and KW_I2C_AT_ERR follows
 *             KW_I2C_T_HOLD   the clock is held until a thread calls kw_i2c_frame_reply(f->port, f->token, ...), at most hold_ms
 *                             of the port. The points that are still due at this byte run inside that call; one of them that
 *                             holds again is a refusal. A refusal, too, on a controller without KW_I2C_TCAP_HOLD
 *           KW_I2C_F_PASS   at KW_I2C_AT_SUB only Context as kw_i2c_target_fn: the interrupt handler, or kw_i2c_frame_reply()
 *                           with interrupts masked. One function runs at a time, whatever the controller, so units that share
 *                           memory need no lock among themselves.
 * \~korean  @brief 명령 함수.
 *           ev는 명령이 요청한 KW_I2C_AT_* 중 하나다. KW_I2C_T_ACK를 반환하면 바이트를 승인하고 계속한다. 음수는 NACK으로, 나머지
 *           프레임을 거부하고 KW_I2C_AT_ERR가 이어진다. KW_I2C_T_HOLD면 스레드가 kw_i2c_frame_reply(f->port, f->token, ...)를
 *           호출할 때까지 포트의 hold_ms를 한도로 클록을 잡아 둔다. 이 바이트에 남은 이벤트는 해당 호출 안에서 처리한다. 그중
 *           하나가 또 대기를 요청하면 거부로 처리한다. KW_I2C_TCAP_HOLD가 없는 컨트롤러에서도 거부한다. KW_I2C_F_PASS는
 *           KW_I2C_AT_SUB에서만 쓴다. 호출 문맥은 kw_i2c_target_fn과 같다. 인터럽트 핸들러나 인터럽트를 마스킹한
 *           kw_i2c_frame_reply()에서 실행한다. 컨트롤러와 관계없이 한 번에 함수 하나만 실행하므로 메모리를 공유하는 유닛끼리 락을
 *           잡을 필요가 없다.
 */
typedef int (*kw_i2c_cmd_fn)(struct kw_i2c_frame *f, uint32_t ev);

/* ---- commands and units ----------------------------------------------------------------------------------------------
 * 명령과 유닛 */
#define KW_I2C_C_R       0x0001u    /**<
     * \~english @brief may be read, behind a repeated START or alone later
     * \~korean  @brief 반복 START 뒤에 읽거나 나중에 단독으로 읽을 수 있다.
     */
#define KW_I2C_C_W       0x0002u    /**<
     * \~english @brief DATA may be written
     * \~korean  @brief DATA를 쓸 수 있다.
     */
#define KW_I2C_C_RW      0x0003u
#define KW_I2C_C_VAR     0x0004u    /**<
     * \~english @brief write: 0 to d bytes of DATA, STOP ends them.
     *           Without it fewer are an error; none at all are the write part of a read if the command has KW_I2C_C_R
     * \~korean  @brief 쓰기에서 DATA는 0~d바이트이며 STOP으로 끝난다.
     *           이 플래그가 없으면 짧을 때 오류다. 단, DATA가 전혀 없고 명령에 KW_I2C_C_R이 있으면 읽기의 쓰기 부분이다.
     */
#define KW_I2C_C_LEN_ALL 0x0008u    /**<
     * \~english @brief LEN counts PARA and DATA; else DATA alone.
     *           Not with KW_I2C_AT_LEN
     * \~korean  @brief LEN에 PARA와 DATA를 포함한다.
     *           아니면 DATA만 센다. KW_I2C_AT_LEN과 함께 쓰지 않는다.
     */
#define KW_I2C_C_AT_STOP 0x0010u    /**<
     * \~english @brief `mem` is written at a STOP without error; else with the last byte of DATA
     * \~korean  @brief 오류 없이 STOP이 오면 `mem`에 쓴다.
     *           이 플래그가 없으면 DATA의 마지막 바이트에 쓴다.
     */
#define KW_I2C_C_RUN     0x0020u    /**<
     * \~english @brief `mem` is one run of span + 1 bytes: DATA goes on through it from SUB to its end, and may stop before.
     *           `data` is not used
     * \~korean  @brief `mem`은 span + 1바이트의 연속 영역이다.
     *           DATA는 SUB 위치부터 끝까지 이어지며 중간에 멈춰도 된다. `data`는 쓰지 않는다.
     */
#define KW_I2C_C_RCOUNT  0x0040u    /**<
     * \~english @brief the answer of the rule begins with a count byte
     * \~korean  @brief 규칙에 따른 응답은 길이 바이트로 시작한다.
     */
#define KW_I2C_C_PEC     0x0080u    /**<
     * \~english @brief one more byte follows DATA, the SMBus PEC over the whole frame: the rule checks it before anything is
     *           stored, and makes it behind its own answer.
     *           f->d and f->got count it, LEN, `data` and the count byte do not. Not with kw_i2c_frame_recv(): KW_I2C_FAIL_CHECK
     * \~korean  @brief DATA 뒤에 전체 프레임의 SMBus PEC 한 바이트가 붙는다.
     *           규칙은 아무것도 저장하기 전에 이 값을 검사하고 자체 응답 뒤에도 만들어 붙인다. f->d와 f->got에는 포함하고 LEN,
     *           `data`, 길이 바이트에는 포함하지 않는다. kw_i2c_frame_recv()와 함께 쓰면 KW_I2C_FAIL_CHECK다.
     */
#define KW_I2C_C_HOLD    0x0100u    /**<
     * \~english @brief the ready-made functions hold the clock: a thread calls kw_i2c_frame_reply()
     * \~korean  @brief 제공된 함수가 클록을 잡아 두며 스레드가 kw_i2c_frame_reply()를 호출한다.
     */
#define KW_I2C_C_PVAR    0x0200u    /**<
     * \~english @brief PARA has 0 to f->p bytes: a repeated START or STOP inside it is no error.
     *           f->p is then the number that came, there is no DATA and no KW_I2C_AT_PARA, and the frame goes on with the read or
     *           with KW_I2C_AT_STOP
     * \~korean  @brief PARA는 0~f->p바이트다.
     *           도중에 반복 START나 STOP이 와도 오류가 아니다. 이때 f->p에는 실제로 받은 바이트 수를 넣는다. DATA와
     *           KW_I2C_AT_PARA 없이 읽기나 KW_I2C_AT_STOP으로 프레임을 이어 간다.
     */

/**
 * \~english @brief A command: 28 bytes, constant.
 *           Without fn it is the fixed rules alone.
 * \~korean  @brief 명령 하나.
 *           28바이트 상수다. fn이 없으면 고정 규칙만 따른다.
 */
struct kw_i2c_cmd {
    uint32_t sub;                   /**<
         * \~english @brief the first SUB
         * \~korean  @brief 첫 SUB
         */
    uint16_t span;                  /**<
         * \~english @brief so many more follow it, of the same kind: f->idx
         * \~korean  @brief 뒤에 이어지는 같은 종류의 SUB 개수.
         *           f->idx 참고
         */
    uint16_t flags;                 /**<
         * \~english @brief KW_I2C_C_*
         * \~korean  @brief KW_I2C_C_* 플래그
         */
    uint8_t  len;                   /**<
         * \~english @brief bytes of LEN: 0, 1 or 2 (high byte first)
         * \~korean  @brief LEN의 바이트 수는 0, 1 또는 2다(상위 바이트부터).
         */
    uint8_t  para;                  /**<
         * \~english @brief bytes of PARA, until the function says otherwise
         * \~korean  @brief 함수가 바꾸기 전까지 적용할 PARA의 바이트 수
         */
    uint16_t data;                  /**<
         * \~english @brief bytes of DATA; with LEN or KW_I2C_C_VAR the most
         * \~korean  @brief DATA의 바이트 수.
         *           LEN 또는 KW_I2C_C_VAR가 있으면 최댓값이다.
         */
    uint16_t at;                    /**<
         * \~english @brief KW_I2C_AT_*: where fn runs
         * \~korean  @brief fn을 실행할 KW_I2C_AT_* 시점
         */
    uint16_t aux;                   /**<
         * \~english @brief for fn; the ready-made ones: bits
         * \~korean  @brief fn에서 사용한다.
         *           제공된 함수에서는 비트 값이다.
         */
    void    *mem;                   /**<
         * \~english @brief rule: span + 1 items of `data` bytes.
         *           DATA is copied there in one piece and the answer comes from there. NULL: the function does it
         * \~korean  @brief 규칙에 따라 `data`바이트짜리 항목 span + 1개를 둔다.
         *           DATA를 한 번에 이곳에 복사하고 응답도 여기서 읽는다. NULL이면 함수가 처리한다.
         */
    kw_i2c_cmd_fn fn;
    void    *obj;                   /**<
         * \~english @brief for fn; the ready-made ones: semaphore, thread, event object, work item, queue
         * \~korean  @brief fn에서 사용한다.
         *           제공된 함수에서는 세마포어, 스레드, 이벤트 객체, 작업 항목 또는 큐다.
         */
};

#define KW_I2C_U_SUB_LE 0x01u       /**<
     * \~english @brief SUB comes with its low byte first; else the high one
     * \~korean  @brief SUB는 하위 바이트부터 온다.
     *           아니면 상위 바이트부터다.
     */
/**
 * \~english @brief A unit, one function of a device: 12 bytes, constant.
 * \~korean  @brief 장치의 한 기능을 나타내는 유닛.
 *           12바이트 상수다.
 */
struct kw_i2c_unit {
    const struct kw_i2c_cmd *cmds;  /**<
         * \~english @brief sorted by sub, without overlap; or NULL
         * \~korean  @brief 겹치지 않게 sub 순서로 정렬한 표 또는 NULL
         */
    const struct kw_i2c_cmd *any;   /**<
         * \~english @brief every other SUB of this length: f->sub, f->idx (its low half); or NULL
         * \~korean  @brief 같은 길이의 나머지 모든 SUB를 담당한다.
         *           f->sub와 그 하위 절반인 f->idx를 쓴다. NULL도 가능하다.
         */
    uint16_t n;                     /**<
         * \~english @brief commands in cmds
         * \~korean  @brief cmds의 명령 수
         */
    uint8_t  sub_len;               /**<
         * \~english @brief s: 0 to 4.
         *           0: the unit has the frame from the address byte on, and SUB is 0
         * \~korean  @brief s는 0~4다.
         *           0이면 주소 바이트부터 유닛이 프레임을 맡으며 SUB는 0이다.
         */
    uint8_t  flags;                 /**<
         * \~english @brief KW_I2C_U_*
         * \~korean  @brief KW_I2C_U_* 플래그
         */
};
/**
 * \~english @brief A unit on a port: 12 bytes, filled by kw_i2c_port_attach().
 *           It has to live until it is detached.
 * \~korean  @brief 포트에 연결한 유닛.
 *           12바이트이며 kw_i2c_port_attach()가 채운다. 분리할 때까지 유지한다.
 */
struct kw_i2c_use {
    struct kw_i2c_use *next;
    const struct kw_i2c_unit *unit;
    void *arg;
};

/* ---- ports -----------------------------------------------------------------------------------------------------------
 * 포트 */
/**
 * \~english @brief One own address of a controller, or a group with a mask.
 *           Filled by kw_i2c_port_bind().
 * \~korean  @brief 컨트롤러의 자체 주소 하나 또는 마스크로 묶은 주소 그룹.
 *           kw_i2c_port_bind()가 채운다.
 */
struct kw_i2c_port {
    struct kw_i2c_frame f;
    const struct kw_device *bus;
    uint16_t stat[KW_I2C_FAIL_N];   /**<
         * \~english @brief counters; they stop at 65535.
         *           Any context may read them, and set them to 0
         * \~korean  @brief 카운터.
         *           65535에서 멈춘다. 어느 문맥에서나 읽거나 0으로 초기화할 수 있다.
         */
    /**
     * \~english @brief The rest belongs to the class.
     * \~korean  @brief 나머지는 클래스에서 쓴다.
     */
    uint8_t  smin;                  /**<
         * \~english @brief the shortest SUB of its units
         * \~korean  @brief 연결된 유닛 중 가장 짧은 SUB
         */
    uint8_t  pend;                  /**<
         * \~english @brief the frame waits for its repeated START
         * \~korean  @brief 프레임이 반복 START를 기다린다.
         */
    uint8_t  held;                  /**<
         * \~english @brief the clock is held
         * \~korean  @brief 클록을 잡고 있다.
         */
    uint8_t  in;                    /**<
         * \~english @brief core that runs a function, + 1
         * \~korean  @brief 함수를 실행하는 코어 번호 + 1
         */
    uint8_t  late;                  /**<
         * \~english @brief what a thread has asked for while the clock is held:
         * \~korean  @brief 클록을 잡고 있는 동안 스레드가 요청한 내용
         */
    uint16_t late_p, late_n;
    uint32_t late_d;
    uint8_t *late_io;
    struct kw_i2c_use *uses, *use;  /**<
         * \~english @brief all; that of the frame
         * \~korean  @brief 전체 목록과 현재 프레임의 항목
         */
    struct kw_i2c_use *last;        /**<
         * \~english @brief that of the last write frame, its command and SUB: for a read alone
         * \~korean  @brief 단독 읽기에 쓸 마지막 쓰기 프레임의 항목과 해당 명령, SUB
         */
    const struct kw_i2c_cmd *last_cmd;
    uint32_t last_sub;
    struct kw_i2c_target tgt;
#if KW_CFG_MODULES
    struct kw_i2c_port *next;
#endif
};

/**
 * \~english @brief Begins to answer to as->addr of bus, with mask, hold_ms and flags of `as`, whose fn and arg are not used; `as`
 *           is copied.
 *           buf: cap bytes (2 to 65535) for the bytes that are kept: 1 + s + l + p + d of the longest frame, and for a read that
 *           follows them 1 for DEV+R and the answer if it is built there, as the rule does. The port has no unit yet and refuses
 *           every frame: kw_i2c_port_attach(). KW_OK; KW_EINVAL; else the error of kw_i2c_target_register(). Thread.
 * \~korean  @brief bus의 as->addr에 응답하기 시작한다.
 *           `as`를 복사해 mask, hold_ms, flags를 쓰며 fn과 arg는 쓰지 않는다. buf는 보관할 바이트를 담을 cap바이트(2~65535)의
 *           공간이다. 가장 긴 프레임의 1 + s + l + p + d에 이어 읽기가 있으면 DEV+R용 1바이트가 더 필요하다. 규칙처럼 여기서
 *           응답을 만들면 응답 공간도 필요하다. 포트에는 아직 유닛이 없어 모든 프레임을 거부한다. kw_i2c_port_attach()를
 *           참고한다. KW_OK, KW_EINVAL 또는 kw_i2c_target_register()의 오류를 반환한다. 스레드에서 호출한다.
 */
int kw_i2c_port_bind(struct kw_i2c_port *p, const struct kw_device *bus, const struct kw_i2c_target *as, void *buf, uint32_t cap);
/**
 * \~english @brief The end of it, as kw_i2c_target_unregister(): on return no function of the port runs or is called again, its
 *           units are detached and all its memory is free.
 *           Results and context as there.
 * \~korean  @brief kw_i2c_target_unregister()처럼 응답을 끝낸다.
 *           반환하면 포트 함수는 실행 중이지 않고 다시 호출되지 않는다. 유닛은 모두 분리됐으며 메모리는 전부 회수할 수 있다.
 *           결과와 호출 문맥도 같다.
 */
int kw_i2c_port_unbind(struct kw_i2c_port *p);
/**
 * \~english @brief Adds `unit` behind those that are there, or with first != 0 in front of them: there it is asked before the
 *           others and may take a SUB away from them.
 *           arg: f->arg of its frames. From the next frame on. KW_OK;
 *             KW_EEXIST    first is 0, and a command of the table shares a SUB with one of another unit of the same sub_len
 *             KW_EBUSY     u is attached to this port already
 *           KW_EINVAL    the port is not bound, sub_len above 4, table not sorted, LEN of more than 2 bytes, points without a
 *                        function, a rule that needs more room than the port has, a count byte for more than 255 bytes, a rule
 *                        with memory for a command that has every SUB of its length Any context but a function.
 * \~korean  @brief `unit`을 기존 유닛 뒤에 붙인다.
 *           first != 0이면 맨 앞에 붙여 다른 유닛보다 먼저 확인하므로 기존 유닛의 SUB를 가져올 수 있다. arg는 해당 프레임의
 *           f->arg다. 다음 프레임부터 적용한다. 성공은 KW_OK다. first가 0인데 표의 명령이 sub_len이 같은 다른 유닛의 명령과 SUB를
 *           공유하면 KW_EEXIST다. u가 이 포트에 이미 연결돼 있으면 KW_EBUSY다. 다음은 KW_EINVAL이다. 포트를 바인딩하지 않았거나
 *           sub_len이 4 초과인 경우, 정렬하지 않은 표, 2바이트를 넘는 LEN, 함수가 없는 호출 시점, 포트보다 큰 공간이 필요한 규칙,
 *           255바이트를 넘는 길이에 대한 길이 바이트, 해당 길이의 모든 SUB를 맡는 명령에 메모리를 지정한 규칙이다. 명령 함수 외의
 *           모든 문맥에서 호출한다.
 */
int kw_i2c_port_attach(struct kw_i2c_port *p, struct kw_i2c_use *u, const struct kw_i2c_unit *unit, void *arg, int first);
/**
 * \~english @brief Takes the unit away.
 *           On return u, the unit, arg and every buffer that its function gave are not used any more; a frame on it is refused to
 *           its end without another call, and a clock that was held for it is free. KW_OK; KW_ENOENT: it is not on this port.
 *           Thread.
 * \~korean  @brief 유닛을 분리한다.
 *           반환하면 u, 유닛, arg, 함수가 준 버퍼는 모두 더 이상 쓰지 않는다. 처리 중인 프레임은 추가 호출 없이 끝까지 거부하며
 *           잡아 둔 클록은 놓는다. 성공은 KW_OK, 이 포트에 없으면 KW_ENOENT다. 스레드에서 호출한다.
 */
int kw_i2c_port_detach(struct kw_i2c_port *p, struct kw_i2c_use *u);

/* ---- parts: for the function, and for the thread that holds the frame ------------------------------------------------
 * 명령 함수와 프레임을 잡고 있는 스레드가 사용하는 프레임 구성 요소 */
/**
 * \~english @brief A thread uses them between a hold and its kw_i2c_frame_reply(); they take effect with that reply, and not at
 *           all if it is too late.
 *           One thread at a time answers for a port. It may read &port->f meanwhile; if it takes longer than the hold may last,
 *           the frame there can already be the next one, and only the result of the reply tells.
 * \~korean  @brief 스레드는 클록을 잡은 뒤 kw_i2c_frame_reply()를 호출하기 전까지 이 함수들을 쓴다.
 *           요청은 그 응답과 함께 적용되며 늦으면 전혀 적용되지 않는다. 포트마다 한 번에 한 스레드만 응답한다. 그동안 &port->f를
 *           읽을 수 있다. 대기 한도를 넘기면 이미 다음 프레임으로 바뀌었을 수 있으며 응답의 반환값으로만 이를 알 수 있다.
 */

/**
 * \~english @brief PARA has p bytes in all (at most 65535), and DATA d (with KW_I2C_C_PEC: the PEC included); d UINT32_MAX and
 *           KW_I2C_C_VAR: DATA without a limit.
 *           At any point before STOP. Not fewer than have come: such a number counts as those that have; PARA is fixed once DATA
 *           has come, and in a read. A part that grows gets its point again when it is complete.
 * \~korean  @brief PARA는 총 p바이트(최대 65535), DATA는 d바이트(KW_I2C_C_PEC이면 PEC 포함)다.
 *           d가 UINT32_MAX이고 KW_I2C_C_VAR이면 DATA 길이에 제한이 없다. STOP 전 어느 시점에나 설정할 수 있다. 이미 받은 양보다
 *           작은 값은 받은 양으로 간주한다. DATA가 도착했거나 읽기 중이면 PARA 길이는 고정이다. 늘어난 부분은 완성되면 해당
 *           이벤트가 다시 온다.
 */
void kw_i2c_frame_set(struct kw_i2c_frame *f, uint32_t p, uint32_t d);
/**
 * \~english @brief The next bytes of DATA go straight to buf, up to len (at most 65535) of them, and not into f->b.
 *           Up to KW_I2C_AT_PARA, or at KW_I2C_AT_DATA, which comes also when buf is full: give the next room there, else the
 *           frame is refused. buf is in use until then, or until the frame ends.
 * \~korean  @brief 다음 DATA는 f->b를 거치지 않고 len바이트(최대 65535)까지 buf로 직접 들어간다.
 *           KW_I2C_AT_PARA까지 또는 KW_I2C_AT_DATA에서 지정한다. buf가 꽉 차도 KW_I2C_AT_DATA가 오며 이때 다음 공간을 주지 않으면
 *           프레임을 거부한다. 그때까지 또는 프레임이 끝날 때까지 buf를 쓴다.
 */
void kw_i2c_frame_recv(struct kw_i2c_frame *f, void *buf, uint32_t len);
/**
 * \~english @brief The answer or its next piece, at KW_I2C_AT_READ and KW_I2C_AT_TX: len bytes (at most 65535) of buf, which stay
 *           unchanged until the next point.
 * \~korean  @brief KW_I2C_AT_READ와 KW_I2C_AT_TX에서 지정하는 응답 또는 다음 응답 조각.
 *           buf의 len바이트(최대 65535)를 다음 이벤트까지 변경 없이 유지한다.
 */
void kw_i2c_frame_send(struct kw_i2c_frame *f, const void *buf, uint32_t len);
/**
 * \~english @brief Place in the room of the port where an answer may be built: f->cap - f->n bytes.
 *           Contexts of all three: function, or the thread that holds.
 * \~korean  @brief 포트 공간에서 응답을 만들 자리로 f->cap - f->n바이트다.
 *           세 함수 모두 명령 함수 또는 클록을 잡은 스레드에서 호출한다.
 */
static inline uint8_t *kw_i2c_frame_room(const struct kw_i2c_frame *f) { return f->b + f->n; }
/**
 * \~english @brief The first byte of PARA.
 * \~korean  @brief PARA의 첫 바이트
 */
static inline uint8_t *kw_i2c_frame_para(const struct kw_i2c_frame *f) { return f->b + 1u + f->s + f->l; }
/**
 * \~english @brief The first byte of DATA that was received into f->b.
 * \~korean  @brief f->b로 받은 DATA의 첫 바이트
 */
static inline uint8_t *kw_i2c_frame_data(const struct kw_i2c_frame *f) { return f->b + 1u + f->s + f->l + f->p; }
/**
 * \~english @brief CRC-8 with polynomial 0x07, the PEC of SMBus, over len bytes of buf, carried on from crc (at the beginning 0).
 *           Over a whole frame with its right PEC it is 0: kw_i2c_pec(0, f->b, f->n). Any context.
 * \~korean  @brief buf의 len바이트에 대해 다항식 0x07의 CRC-8을 계산한다.
 *           SMBus의 PEC이며 crc에서 이어서 계산한다(초기에는 0). 올바른 PEC를 포함한 전체 프레임을 계산하면 kw_i2c_pec(0, f->b,
 *           f->n)은 0이다. 어느 문맥에서나 호출할 수 있다.
 */
uint8_t kw_i2c_pec(uint8_t crc, const void *buf, uint32_t len);

/**
 * \~english @brief Ends the hold `token` (f->token of the call that held): verdict KW_I2C_T_ACK, and the frame goes on, or
 *           negative: refused.
 *           What the thread has asked for with the calls above takes effect, and the points still due at that byte run in here.
 *           KW_OK; KW_ENOENT: that hold is over (answered, timed out, bus error, detached, unbound); KW_EINVAL: verdict above 0.
 *           Any context but a function.
 * \~korean  @brief `token`으로 식별한 대기(클록을 잡은 호출의 f->token)를 끝낸다.
 *           verdict가 KW_I2C_T_ACK이면 프레임을 계속 처리하고 음수이면 거부한다. 스레드가 위 함수들로 요청한 내용이 적용되며 해당
 *           바이트에 남은 이벤트도 여기서 처리한다. 성공은 KW_OK, 이미 대기가 끝났으면(응답, 시간 초과, 버스 오류, 분리, 바인딩
 *           해제) KW_ENOENT, verdict가 0보다 크면 KW_EINVAL이다. 명령 함수 외의 모든 문맥에서 호출한다.
 */
int kw_i2c_frame_reply(struct kw_i2c_port *p, uint32_t token, int verdict);
/**
 * \~english @brief The token of the hold that waits on p now, for a thread that was woken without a message; 0: none.
 *           Any context but a function.
 * \~korean  @brief 메시지 없이 깨어난 스레드가 p에서 현재 대기 중인 토큰을 확인한다.
 *           없으면 0이다. 명령 함수 외의 모든 문맥에서 호출한다.
 */
uint32_t kw_i2c_port_held(struct kw_i2c_port *p);

/* ---- values that the rules serve -------------------------------------------------------------------------------------
 * 규칙이 처리하는 값 */
/**
 * \~english @brief Copies len bytes of a value out of `mem` of a command, or into it, in one piece: no frame and no function of
 *           any port is in between.
 *           Any context but a function, which may read and write them as they are.
 * \~korean  @brief 명령의 `mem`에서 값을 읽거나 거기에 쓸 때 len바이트를 한 번에 복사한다.
 *           어떤 포트의 프레임이나 함수도 중간에 끼어들지 않는다. 명령 함수 외의 모든 문맥에서 호출한다. 명령 함수는 값을 직접
 *           읽고 쓸 수 있다.
 */
void kw_i2c_val_get(void *dst, const void *mem, uint32_t len);
void kw_i2c_val_set(void *mem, const void *src, uint32_t len);

/* ---- ready-made functions --------------------------------------------------------------------------------------------
 * 미리 제공하는 함수 */
/**
 * \~english @brief For kw_i2c_cmd.fn, at any point; one that no table names is not in the image.
 *           With KW_I2C_C_HOLD they answer KW_I2C_T_HOLD, and the thread goes on with kw_i2c_frame_reply(); at KW_I2C_AT_STOP and
 *           KW_I2C_AT_ERR there is nothing to hold.
 * \~korean  @brief kw_i2c_cmd.fn으로 어느 시점에나 사용할 수 있다.
 *           어느 표에도 없는 함수는 이미지에 들어가지 않는다. KW_I2C_C_HOLD이면 KW_I2C_T_HOLD로 답하고 스레드가
 *           kw_i2c_frame_reply()로 이어 간다. KW_I2C_AT_STOP과 KW_I2C_AT_ERR에서는 잡아 둘 클록이 없다.
 */

/**
 * \~english @brief Gives the semaphore cmd->obj.
 * \~korean  @brief 세마포어 cmd->obj를 반환한다.
 */
int kw_i2c_do_sem(struct kw_i2c_frame *f, uint32_t ev);
/**
 * \~english @brief Sets the notification bits cmd->aux of the thread cmd->obj.
 *           A thread that has ended: refused.
 * \~korean  @brief 스레드 cmd->obj에 알림 비트 cmd->aux를 설정한다.
 *           종료한 스레드면 거부한다.
 */
int kw_i2c_do_notify(struct kw_i2c_frame *f, uint32_t ev);
/**
 * \~english @brief Sets the bits cmd->aux of the event object cmd->obj.
 * \~korean  @brief 이벤트 객체 cmd->obj에 비트 cmd->aux를 설정한다.
 */
int kw_i2c_do_evt(struct kw_i2c_frame *f, uint32_t ev);
#if KW_CFG_WORKQ
/**
 * \~english @brief Submits the work item cmd->obj to kw_sys_workq.
 *           One that waits already will see the new state.
 * \~korean  @brief 작업 항목 cmd->obj를 kw_sys_workq에 제출한다.
 *           이미 대기 중이면 새 상태를 보게 된다.
 */
int kw_i2c_do_work(struct kw_i2c_frame *f, uint32_t ev);
#endif
/**
 * \~english @brief Sends a struct kw_i2c_rec with the bytes of PARA and DATA that are in f->b to the queue cmd->obj.
 *           The items of the queue have offsetof(struct kw_i2c_rec, data) bytes and room for the longest data, KW_CFG_I2C_REC_MAX
 *           together at most. A full queue, or an item that is too small: refused.
 * \~korean  @brief f->b에 있는 PARA와 DATA 바이트를 struct kw_i2c_rec에 담아 큐 cmd->obj에 보낸다.
 *           큐 항목에는 offsetof(struct kw_i2c_rec, data)바이트와 가장 긴 데이터를 담을 공간이 필요하다. 합계는 최대
 *           KW_CFG_I2C_REC_MAX다. 큐가 꽉 찼거나 항목이 너무 작으면 거부한다.
 */
int kw_i2c_do_msgq(struct kw_i2c_frame *f, uint32_t ev);

/**
 * \~english @brief The message of kw_i2c_do_msgq().
 * \~korean  @brief kw_i2c_do_msgq()의 메시지
 */
struct kw_i2c_rec {
    struct kw_i2c_port *port;
    uint32_t token;                 /**<
         * \~english @brief of the hold: for kw_i2c_frame_reply().
         *           0: nothing is held
         * \~korean  @brief kw_i2c_frame_reply()에 쓸 대기 토큰.
         *           0이면 대기 없음
         */
    uint32_t sub;
    uint16_t len;                   /**<
         * \~english @brief bytes of data
         * \~korean  @brief 데이터 바이트 수
         */
    uint16_t ev;                    /**<
         * \~english @brief KW_I2C_AT_*
         * \~korean  @brief KW_I2C_AT_* 이벤트
         */
    uint8_t  data[];                /**<
         * \~english @brief PARA, then DATA, a PEC included
         * \~korean  @brief PARA 다음에 DATA가 오며 PEC도 포함한다.
         */
};

#if KW_CFG_MODULES && !defined(KW_MODULE_BUILD)
/**
 * \~english @brief For the unload of a module, called by kw_dev_cb_purge(): unbinds every port and detaches every unit that lies
 *           in [lo, hi) or refers to it.
 *           Returns their number. Thread.
 * \~korean  @brief 모듈을 내릴 때 kw_dev_cb_purge()가 호출한다.
 *           [lo, hi)에 있거나 해당 영역을 참조하는 모든 포트의 바인딩을 풀고 해당 유닛을 분리한다. 처리한 수를 반환한다.
 *           스레드에서 호출한다.
 */
uint32_t kw_i2c_map_purge(uintptr_t lo, uintptr_t hi);
#endif
#endif /* KW_CFG_I2C_MAP / KW_CFG_I2C_MAP 설정 */

#endif /* KW_DRIVERS_I2C_MAP_H / KW_DRIVERS_I2C_MAP_H 헤더 가드 */
