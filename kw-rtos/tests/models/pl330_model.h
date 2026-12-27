/* Behavioural model of the Arm CoreLink DMA-330 (PL330): its registers, the interpreter of its programs, and the handshake
 * with peripherals on the request interfaces. Written from the technical reference manual, not from the driver.
 *
 * It reports what the manual forbids or leaves open, and what a driver must not do although the hardware would let it: a
 * program that is rewritten while its thread can still fetch it, and a program without the shape that this project uses.
 * Arm CoreLink DMA-330(PL330)의 동작 모델이다. 레지스터와 프로그램 인터프리터, 요청 인터페이스에서 주변 장치와 주고받는
 * 핸드셰이크를 구현한다. 드라이버 구현에 의존하지 않고 기술 참조 설명서를 바탕으로 작성했다. 설명서가 금지하거나 명시하지 않은
 * 동작과 하드웨어가 허용해도 드라이버가 해서는 안 되는 동작을 보고한다. 스레드가 아직 가져갈 수 있는 프로그램을 다시 쓰거나 이
 * 프로젝트의 프로그램 형식을 따르지 않는 경우가 이에 해당한다. */
#ifndef PL330_MODEL_H
#define PL330_MODEL_H

#include "kw_sim_model.h"

#define PL330M_CHANNELS     8u
#define PL330M_EVENTS       32u
#define PL330M_INTERFACES   32u
#define PL330M_PROG_MAX     256u    /* bytes of a program that the model remembers / 모델이 기억하는 프로그램 바이트 수 */
#define PL330M_SIZE         0x1000u
#define PL330M_FOREVER      0xFFFFFFFFu
#define PL330M_QUEUE        16u     /* most writes that the write queue of a build can hold
                                     * 하드웨어 구성에 따라 쓰기 큐가 담을 수 있는 최대 쓰기 수 */

/* States of a thread, bits 3:0 of CSRn and DSR.
 * CSRn과 DSR의 비트 3:0에 해당하는 스레드 상태 */
enum pl330m_state {
    PL330M_STOPPED = 0x0, PL330M_EXECUTING = 0x1, PL330M_WAIT_EVENT = 0x4, PL330M_BARRIER = 0x5,
    PL330M_WAIT_PERIPH = 0x7, PL330M_KILLING = 0x8, PL330M_COMPLETING = 0x9, PL330M_FAULTING_COMPLETING = 0xE, PL330M_FAULTING = 0xF
};
/* Bits of FTRn and FTRD.
 * FTRn과 FTRD의 비트 */
#define PL330M_F_UNDEF          (1u << 0)
#define PL330M_F_OPERAND        (1u << 1)
#define PL330M_F_GO             (1u << 4)       /* manager / 관리자 */
#define PL330M_F_EVENT          (1u << 5)       /* security / 보안 */
#define PL330M_F_PERIPH         (1u << 6)       /* security / 보안 */
#define PL330M_F_RDWR           (1u << 7)       /* security / 보안 */
#define PL330M_F_MFIFO          (1u << 12)
#define PL330M_F_STORE          (1u << 13)
#define PL330M_F_FETCH          (1u << 16)
#define PL330M_F_WRITE          (1u << 17)
#define PL330M_F_READ           (1u << 18)
#define PL330M_F_DEBUG          (1u << 30)
/* A request, as an interface holds it, and the request type that DMAWFP leaves in a thread.
 * 인터페이스가 보관하는 요청과 DMAWFP가 스레드에 남기는 요청 유형 */
enum pl330m_req { PL330M_NONE, PL330M_SINGLE, PL330M_BURST };

struct pl330m_chan {
    uint32_t pc, sar, dar, ccr, ftr;
    uint32_t delay;                 /* ticks until Completing, Killing or Faulting completing ends
                                     * Completing, Killing 또는 Faulting completing 상태가 끝날 때까지의 틱 수 */
    uint32_t fill;                  /* bytes in the MFIFO: loaded and not stored
                                     * 로드했지만 아직 저장하지 않은 MFIFO의 바이트 수 */
    uint32_t prog;                  /* start address of the program / 프로그램 시작 주소 */
    uint8_t  fifo[16u * 16u];
    uint8_t  code[PL330M_PROG_MAX]; /* what the thread has fetched, its instruction cache; known[n] = 1: byte n is there
                                     * 스레드가 가져온 명령어 캐시다. known[n] = 1이면 바이트 n이 캐시에 있다. */
    uint8_t  known[PL330M_PROG_MAX];
    uint8_t  state, ns, lc[2];
    uint8_t  wakeup, wfp;           /* of CSRn: the event or the interface that it waits for; how the last DMAWFP waited
                                     * CSRn에서 대기 중인 이벤트 또는 인터페이스와 마지막 DMAWFP의 대기 방식을 나타낸다. */
    uint8_t  rt, last;              /* request_type (enum pl330m_req) and request_last
                                     * request_type(enum pl330m_req)과 request_last 값 */
    uint8_t  ends;                  /* how much of DMAWMB, DMASEV own event the last instructions were: 0, 1, 2
                                     * 마지막 명령들이 DMAWMB와 자체 이벤트에 대한 DMASEV 순서에 얼마나 일치하는지 0, 1, 2로
                                     * 나타낸다. */
};
/* One peripheral request interface.
 * 주변 장치 요청 인터페이스 하나 */
struct pl330m_if {
    uint8_t req;                    /* enum pl330m_req: what the peripheral asks for and no DMAWFP has consumed
                                     * enum pl330m_req 값이다. 주변 장치가 요청했지만 DMAWFP가 아직 소비하지 않은 요청이다. */
    uint8_t ack;                    /* the type whose acknowledge is outstanding: no request is taken before it
                                     * 확인 응답을 기다리는 요청 유형이다. 확인 전에는 새 요청을 받지 않는다. */
    uint8_t flush;                  /* DMAFLUSHP has been sent and is not answered: no request is taken before that
                                     * DMAFLUSHP를 보냈지만 응답이 없다. 응답 전에는 요청을 받지 않는다. */
    uint8_t deaf;                   /* erratum 784573: single requests are ignored until a burst request comes
                                     * 정오표 784573에 따라 버스트 요청이 올 때까지 단일 요청을 무시한다. */
};
/* A store whose write has not reached the bus yet. The address register of the thread counts it already; a kill drops it.
 * 아직 버스에 쓰지 않은 저장 명령이다. 스레드의 주소 레지스터에는 이미 반영됐으며 강제 종료하면 버린다. */
struct pl330m_write {
    uint32_t addr, size, beats;
    uint8_t  chan, inc;
    uint8_t  ack, port;             /* enum pl330m_req: the acknowledge that interface `port` gets with the write response
                                     * enum pl330m_req 값이다. port 인터페이스가 쓰기 응답과 함께 받는 확인 응답이다. */
    uint8_t  data[16u * 16u];
};
struct pl330_model {
    const struct kw_sim_env *env;
    struct pl330m_chan ch[PL330M_CHANNELS];
    struct pl330m_if iface[PL330M_INTERFACES];
    struct pl330m_write queue[PL330M_QUEUE];
    uint32_t queued;                /* writes in queue[], the oldest one first / queue[]에 있는 쓰기를 오래된 순서로 처리한다. */
    /* build of the hardware
     * 하드웨어 구성 */
    uint32_t cr0, crd, rev, req_first, irq_event, irq_abort, irq_wired, one_line;
    uint32_t out, out_abort;        /* levels that the lines have now: event lines, irq_abort if it has one of its own
                                     * 현재 라인의 레벨이다. 이벤트 라인과 irq_abort에 전용 라인이 있으면 그 라인도 포함한다. */
    uint32_t nchan, nevents, nperiph, bus_bytes, mfifo_lines, queue_len;
    /* registers
     * 레지스터 */
    uint32_t inten, ris, wd;
    uint32_t dbg0, dbg1, dbg_left;  /* the debug instruction; ticks until it is taken / 디버그 명령과 수락될 때까지의 틱 수 */
    uint32_t mgr_state, mgr_ftr;
    uint8_t  dbg_busy;
    /* what the test can change; pl330_model_init() sets the values that are given here
     * 테스트에서 변경할 수 있는 값이다. pl330_model_init()이 여기 적힌 값으로 설정한다. */
    uint32_t step;                  /* instructions of each thread per tick, 64 / 스레드별 틱당 명령어 수는 64다. */
    uint32_t dbg_delay;             /* ticks before a debug instruction is taken, 1; PL330M_FOREVER: never. DBGSTATUS is 1
                                     * 디버그 명령 수락까지 1틱이다. PL330M_FOREVER이면 절대 수락하지 않는다. DBGSTATUS는
                                     * 1이다. */
    uint32_t end_delay;             /* ticks in Completing, 1 / Completing 상태는 1틱이다. */
    uint32_t kill_delay;            /* ticks in Killing, 1; PL330M_FOREVER: a kill is never confirmed
                                     * Killing 상태는 1틱이다. PL330M_FOREVER이면 강제 종료를 끝내 확인하지 않는다. */
    uint32_t cr3, cr4;              /* bit n = 1: event n, interface n is non-secure; all ones
                                     * 비트 n = 1이면 이벤트 n과 인터페이스 n이 비보안이다. 기본값은 모든 비트가 1이다. */
    uint32_t slow;                  /* how fast the write queue empties. 0: behind every instruction; n: n writes at the start
                                     * of each tick, so that a thread is ahead of its writes, 0
                                     * 쓰기 큐가 비워지는 속도다. 0이면 매 명령어 뒤에 비우고 n이면 각 틱이 시작될 때 쓰기
                                     * n개를 처리해 스레드가 쓰기보다 앞서게 된다. 기본값은 0이다. */
    uint32_t budget;                /* units that may still be loaded; PL330M_FOREVER: no limit
                                     * 더 로드할 수 있는 단위 수다. PL330M_FOREVER이면 제한이 없다. */
    uint8_t  frozen;                /* no thread executes anything, 0 / 모든 스레드의 실행을 막는 설정이다. 기본값은 0이다. */
    uint8_t  no_flush_ack;          /* no peripheral answers DMAFLUSHP, 0
                                     * 모든 주변 장치가 DMAFLUSHP에 응답하지 않게 한다. 기본값은 0이다. */
    uint8_t  keep_ftr;              /* a kill leaves the fault type registers as they are, 0
                                     * 강제 종료해도 결함 유형 레지스터를 그대로 둔다. 기본값은 0이다. */
    uint8_t  burst_only;            /* every request is a burst request, 0
                                     * 모든 요청을 버스트 요청으로 처리한다. 기본값은 0이다. */
    uint8_t  erratum_784573;        /* r1p0, r1p1: a kill in DMAWFP burst makes the interface deaf, 0
                                     * r1p0, r1p1에서 DMAWFP burst 중 강제 종료하면 인터페이스가 요청을 받지 못한다. 기본값은
                                     * 0이다. */
    uint8_t  free_form;             /* programs of any shape, 0: for the test of the model itself
                                     * 모델 자체를 테스트할 때 모든 형식의 프로그램을 허용한다. 기본값은 0이다. */
    /* what the test can look at
     * 테스트에서 확인할 수 있는 값 */
    uint64_t progress;              /* grows with everything that happens in a tick / 틱에서 동작이 있을 때마다 증가한다. */
    uint32_t gos, kills, loads, stores, flushes;
    uint32_t last_go, last_kill;    /* DBGINST0 of the last DMAGO and of the last DMAKILL that was taken
                                     * 마지막으로 수락한 DMAGO와 DMAKILL의 DBGINST0 */
    uint32_t max_lines;             /* most MFIFO lines in use at a time / 동시에 사용한 MFIFO 라인의 최대 개수 */
    uint32_t dropped;               /* writes that a kill or a fault has taken out of the queue
                                     * 강제 종료나 결함으로 큐에서 제거한 쓰기 */
};

/* Power-on state. cfg->irq[0]: line of event 0, event n on irq[0] + n; irq[1]: irq_abort, 0 = not wired; both may be the same
 * line. cfg->param: [0] CR0, [1] CRD, [2] revision (0 = r0p0 .. 3 = r1p2), [3] first request line, [4] number of events that
 * have a line, 0 = all, [5] 1: all events on irq[0], [6] 1: a debug instruction is taken at once (dbg_delay 0).
 * Interface r looks at the request levels first + 2 r, "a whole burst can be served", and first + 2 r + 1, "one unit can be
 * served"; an interface whose levels do not exist never sees a request.
 * 전원을 켠 초기 상태다. cfg->irq[0]은 이벤트 0의 라인이며 이벤트 n은 irq[0] + n을 쓴다. irq[1]은 irq_abort이고 0이면 연결되지
 * 않았다. 두 라인이 같아도 된다. cfg->param[0]은 CR0, [1]은 CRD, [2]는 리비전(0 = r0p0부터 3 = r1p2까지), [3]은 첫 요청 라인,
 * [4]는 라인이 있는 이벤트 수(0이면 전부)다. [5]가 1이면 모든 이벤트가 irq[0]을 쓰고 [6]이 1이면 디버그 명령을 즉시
 * 수락한다(dbg_delay 0). 인터페이스 r은 first + 2 r의 요청 레벨에서 버스트 전체를 처리할 수 있는지, first + 2 r + 1에서 한
 * 단위를 처리할 수 있는지 확인한다. 해당 레벨이 없는 인터페이스는 요청을 전혀 받지 못한다. */
void pl330_model_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg);
extern const struct kw_sim_model_ops pl330_model_ops;
extern const struct kw_sim_model_desc pl330_model_desc;

/* For tests.
 * 테스트용 */

/* The next `units` units may be loaded; a thread whose next load needs more waits in front of it, a peripheral program in its
 * DMAWFP, as if the request had not come yet. 0: every thread stops where it is. PL330M_FOREVER: no limit.
 * 다음 units개 단위까지 로드할 수 있다. 다음 로드에 그보다 많은 양이 필요한 스레드는 로드 직전에 기다린다. 주변 장치
 * 프로그램은 아직 요청이 오지 않은 것처럼 DMAWFP에서 기다린다. 0이면 모든 스레드가 제자리에서 멈춘다. PL330M_FOREVER이면
 * 제한이 없다. */
void pl330_budget(struct pl330_model *m, uint32_t units);
/* 1: a kill is taken, and never confirmed. 0: it is, those under way included.
 * 1이면 강제 종료 명령을 받지만 끝내 확인하지 않는다. 0이면 진행 중인 명령까지 확인한다. */
void pl330_stuck(struct pl330_model *m, int on);
/* The debug instruction that waits is taken now, whatever dbg_delay says.
 * dbg_delay 값과 관계없이 대기 중인 디버그 명령을 지금 수락한다. */
void pl330_debug_take(struct pl330_model *m);
/* What an earlier image may have left: channel n runs a program at pc, an address below 0x80000000, and waits for interface 0;
 * it is Faulting with the type ftr; the manager is Faulting.
 * 이전 이미지가 남겼을 수 있는 상태다. 채널 n이 0x80000000보다 작은 주소 pc의 프로그램을 실행하며 인터페이스 0을 기다리거나
 * 유형 ftr의 Faulting 상태에 있다. 관리자가 Faulting 상태인 경우도 있다. */
void pl330_preset_running(struct pl330_model *m, uint32_t n, uint32_t pc);
void pl330_preset_fault(struct pl330_model *m, uint32_t n, uint32_t ftr);
void pl330_preset_manager_fault(struct pl330_model *m);

/* CR0 and CRD for a build. nperiph 0: no request interface; bus: bytes of the data bus, 4, 8 or 16.
 * 하드웨어 구성에 맞는 CR0과 CRD다. nperiph가 0이면 요청 인터페이스가 없다. bus는 데이터 버스의 바이트 수로 4, 8, 16 중
 * 하나다. */
#define PL330M_CR0(nchan, nperiph, nevents, ns) \
    ((((nevents) - 1u) << 17) | ((nperiph) != 0u ? ((nperiph) - 1u) << 12 | 1u : 0u) | (((nchan) - 1u) << 4) | ((ns) << 2))
#define PL330M_CRD(lines, bus)      /* read and write queue: 16 entries / 읽기 및 쓰기 큐는 16개 항목이다. */ \
    ((((lines) - 1u) << 20) | 0x000F7F70u | ((bus) == 4u ? 2u : (bus) == 8u ? 3u : 4u))

#endif /* PL330_MODEL_H / PL330_MODEL_H 헤더 가드 */
