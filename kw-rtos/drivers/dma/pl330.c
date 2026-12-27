/* Driver for the Arm CoreLink DMA-330 (PL330), revision r1p0 and later. The controller has no register for an address or a
 * length: each channel is a thread that runs a small program from memory, and this driver writes one program per transfer.
 *
 * What the code below relies on:
 * - A program is rewritten only while its thread is Stopped and no DMAGO is pending: pl330_start() makes sure of both. A DMAGO
 *   that is pending keeps its channel busy, so neither suspend() nor remove() runs while one exists.
 * - Event n belongs to channel n, and its INTEN bit is set from the probe to the removal. So INTMIS shows a transfer that has
 *   ended whether or not the interrupt line is on, and INTCLR, which ignores an event without that bit, always works.
 * - Every program ends with DMAWMB, DMASEV n, DMAEND: a pending event says that all data are written. Nothing else does: SARn
 *   and DARn follow the instructions, their writes wait in a queue, and a kill drops what is still in there.
 * - A program for a peripheral has a DMAWMB behind every store. So a thread that waits for a request has written everything
 *   that it has loaded, and a receive that is stopped because no more data come knows exactly what has arrived.
 * - The threads have the security state of the manager. A transfer over an event or a request interface that the chip has made
 *   secure ends with a fault, KW_EIO, if the manager is non-secure.
 * Arm CoreLink DMA-330(PL330) 리비전 r1p0 이상용 드라이버. 컨트롤러에는 주소나 길이를 넣는 레지스터가 없다. 각 채널은 메모리의
 * 작은 프로그램을 실행하는 스레드이며 드라이버가 전송마다 프로그램 하나를 작성한다. 아래 코드는 다음 조건에 의존한다. 스레드가
 * Stopped 상태이고 대기 중인 DMAGO가 없을 때만 프로그램을 다시 쓴다. pl330_start()가 두 조건을 모두 확인한다. 대기 중인
 * DMAGO가 있으면 채널은 사용 중으로 유지되므로 suspend()와 remove()가 실행되지 않는다. 이벤트 n은 채널 n에 속하고 해당 INTEN
 * 비트는 probe부터 제거까지 켜져 있다. 따라서 인터럽트 선의 활성 여부와 관계없이 INTMIS에 완료된 전송이 표시된다. 이 비트가
 * 없는 이벤트를 무시하는 INTCLR도 항상 동작한다. 모든 프로그램은 DMAWMB, DMASEV n, DMAEND로 끝난다. 대기 중인 이벤트만이
 * 데이터를 모두 썼다는 증거다. SARn과 DARn은 명령을 따라 이동하지만 쓰기는 큐에서 대기하며 강제 종료하면 남은 쓰기는 버린다.
 * 주변 장치 프로그램은 매 저장 명령 뒤에 DMAWMB가 있다. 따라서 요청을 기다리는 스레드는 읽어 온 데이터를 이미 모두 썼으며
 * 데이터가 더 오지 않아 수신을 정지해도 도착한 양을 정확히 안다. 스레드는 매니저와 같은 보안 상태다. 매니저가 비보안 상태인데
 * 칩이 보안 전용으로 정한 이벤트나 요청 인터페이스를 쓰면 전송은 폴트(KW_EIO)로 끝난다. */
#include <stddef.h>
#include <kw/drivers/clock.h>
#include <kw/dtcfg/pl330.h>
#include <kw/reg.h>
#include "pl330.h"

#define PL330_INTEN         0x020u  /* RW  bit n = 1: event n drives irq[n] / RW 비트 n이 1이면 이벤트 n이 irq[n]을 구동한다. */
#define PL330_INTMIS        0x028u  /* RO  irq[n] active / RO irq[n] 활성 상태 */
#define PL330_INTCLR        0x02Cu  /* WO  write 1: clear irq[n]; works only while INTEN[n] = 1
                                     * WO 1을 쓰면 irq[n]을 지운다. INTEN[n] = 1일 때만 동작한다. */
#define PL330_FSRD          0x030u  /* RO  bit 0: the manager thread is Faulting
                                     * RO 비트 0은 매니저 스레드가 Faulting 상태임을 나타낸다. */
#define PL330_FSRC          0x034u  /* RO  bit n: channel thread n is Faulting (completing)
                                     * RO 비트 n은 채널 스레드 n이 Faulting (completing) 상태임을 나타낸다. */
#define PL330_FTR(n)        (0x040u + 4u * (n))     /* RO  fault type of channel n / RO 채널 n의 폴트 유형 */
#define PL330_CSR(n)        (0x100u + 8u * (n))     /* RO  3:0 state of channel thread n / RO 3:0은 채널 스레드 n의 상태 */
#define PL330_CPC(n)        (0x104u + 8u * (n))     /* RO  its program counter / RO 해당 스레드의 프로그램 카운터 */
#define PL330_SAR(n)        (0x400u + 0x20u * (n))  /* RO  next source address / RO 다음 원본 주소 */
#define PL330_DAR(n)        (0x404u + 0x20u * (n))  /* RO  next destination address / RO 다음 목적지 주소 */
#define PL330_DBGSTATUS     0xD00u  /* RO  bit 0: the debug instruction has not been taken yet
                                     * RO 비트 0은 디버그 명령이 아직 접수되지 않았음을 나타낸다. */
#define PL330_DBGCMD        0xD04u  /* WO  0: execute DBGINST0 / DBGINST1. Never read
                                     * WO 0을 쓰면 DBGINST0 / DBGINST1을 실행한다. 읽지 않는다. */
#define PL330_DBGINST0      0xD08u  /* WO  31:24 byte 1, 23:16 byte 0, 10:8 channel, bit 0: 1 = channel thread
                                     * WO 31:24는 바이트 1, 23:16은 바이트 0, 10:8은 채널, 비트 0이 1이면 채널 스레드 */
#define PL330_DBGINST1      0xD0Cu  /* WO  bytes 5..2 / WO 바이트 5..2 */
#define PL330_CR0           0xE00u  /* RO  21:17 events - 1, 16:12 interfaces - 1, 6:4 channels - 1, 2 manager non-secure,
                                     *     0 interfaces exist
                                     * RO 21:17은 이벤트 수 - 1, 16:12는 인터페이스 수 - 1, 6:4는 채널 수 - 1, 2는 매니저
                                     * 비보안, 0은 인터페이스 존재 여부 */
#define PL330_CRD           0xE14u  /* RO  29:20 MFIFO lines - 1, 11:8 writes in the queue - 1, 2:0 log2 of the
                                     *     bus bytes
                                     * RO 29:20은 MFIFO 줄 수 - 1, 11:8은 큐의 쓰기 수 - 1, 2:0은 버스 바이트 수의 log2 */
#define PL330_PERIPH_ID0    0xFE0u  /* RO  the first of four ID bytes, one per word
                                     * RO ID 4바이트 중 첫 바이트. 워드마다 하나씩 있다. */

#define PL330_ID_MASK       0x000FFFFFu
#define PL330_ID_VALUE      0x00041330u     /* 23:20, the revision: 0 = r0p0, 1 = r1p0, 2 = r1p1, 3 = r1p2
                                             * 23:20은 리비전이다. 0 = r0p0, 1 = r1p0, 2 = r1p1, 3 = r1p2 */

#define PL330_CSR_STATE     0xFu
#define PL330_ST_STOPPED    0x0u
#define PL330_ST_WAIT_PERIPH 0x7u   /* in DMAWFP: nothing is loaded that is not written
                                     * DMAWFP에서는 읽었으나 아직 쓰지 않은 데이터가 없다. */
#define PL330_ST_KILLING    0x8u
#define PL330_ST_COMPLETING 0x9u
#define PL330_ST_FAULTING   0xEu    /* Faulting completing; 0xF is Faulting / Faulting completing 상태. 0xF는 Faulting */

/* CCR, written by DMAMOV only. Cache bits and the endian swap stay 0.
 * CCR은 DMAMOV만 쓴다. 캐시 비트와 엔디언 변환은 0으로 유지한다. */
#define PL330_CCR_SRC_PRIV  KW_BIT(8)
#define PL330_CCR_SRC_NS    KW_BIT(9)
#define PL330_CCR_DST_PRIV  KW_BIT(22)
#define PL330_CCR_DST_NS    KW_BIT(23)

/* DBGINST0 of the instructions that go through the debug registers.
 * 디버그 레지스터를 거치는 명령의 DBGINST0 */
#define PL330_DBG_KILL_MANAGER  0x00010000u                             /* DMAKILL, manager thread / 매니저 스레드의 DMAKILL */
#define PL330_DBG_KILL(n)       (0x00010001u | ((uint32_t)(n) << 8))    /* DMAKILL, channel thread n / 채널 스레드 n의 DMAKILL */
#define PL330_DBG_GO(n, ns)     (((uint32_t)(n) << 24) | ((0xA0u | ((uint32_t)(ns) << 1)) << 16))  /* DMAGO n, <DBGINST1>
     * DMA 명령 DMAGO n, <DBGINST1> */

/* Registers of DMAMOV.
 * DMAMOV의 레지스터 */
#define PL330_MOV_SAR       0u
#define PL330_MOV_CCR       1u
#define PL330_MOV_DAR       2u

/* Where things are in every program (see pl330_build()).
 * 모든 프로그램의 항목별 위치(pl330_build() 참고) */
#define PL330_PROG_SAR_IMM  8u      /* operand of DMAMOV SAR / DMAMOV SAR의 피연산자 */
#define PL330_PROG_DAR_IMM  14u     /* operand of DMAMOV DAR / DMAMOV DAR의 피연산자 */
#define PL330_PROG_CCR_IMM  20u     /* operand of DMAMOV CCR / DMAMOV CCR의 피연산자 */
#define PL330_PROG_BODY     24u     /* first byte behind the four moves / 이동 명령 네 개 다음의 첫 바이트 */

/* Time a thread gets to execute its DMAEND after the event, before it is killed instead.
 * 이벤트 뒤 스레드를 강제 종료하기 전에 DMAEND를 실행하도록 주는 시간 */
#define PL330_END_US        8u
/* Time-out of one poll. A start has at most eight polls and PL330_END_US, a stop four, so that no call waits longer than
 * KW_CFG_DMA_TIMEOUT_US in total.
 * 한 번의 폴링 제한 시간. 시작은 최대 여덟 번 폴링하고 PL330_END_US만큼 더 기다리며 정지는 네 번 폴링한다. 모든 호출의 총 대기
 * 시간은 KW_CFG_DMA_TIMEOUT_US 이내다. */
#define PL330_POLL_US       (KW_CFG_DMA_TIMEOUT_US / 10u)

/* ---- program generator ------------------------------------------------------------------------------
 * 프로그램 생성기 */
/* Each function writes at p and returns the first free byte behind it.
 * 각 함수는 p에서부터 쓰고 바로 뒤의 첫 빈 바이트를 반환한다. */

/* Byte by byte: operands lie at any address, and a Cortex-M0 faults on an unaligned word.
 * 피연산자는 어느 주소에든 올 수 있고 Cortex-M0에서 정렬되지 않은 워드 접근은 폴트를 내므로 바이트 단위로 쓴다. */
static uint8_t *pl330_mov(uint8_t *p, uint32_t rd, uint32_t imm)
{
    p[0] = 0xBCu;                       /* DMAMOV rd, imm32: operand little-endian, any alignment
                                         * DMAMOV rd, imm32의 피연산자는 리틀 엔디언이고 정렬 제한이 없다. */
    p[1] = (uint8_t)rd;
    p[2] = (uint8_t)imm;
    p[3] = (uint8_t)(imm >> 8);
    p[4] = (uint8_t)(imm >> 16);
    p[5] = (uint8_t)(imm >> 24);
    return p + 6;
}

static uint8_t *pl330_put(uint8_t *p, const uint8_t *body, uint32_t blen)
{
    while (blen-- != 0u)
        *p++ = *body++;
    return p;
}

/* count (0 .. 65,791) runs of body: full nests of 256 runs each, then one loop for the rest.
 * body를 count번(0 .. 65,791) 실행한다. 먼저 256번씩 중첩 반복한 뒤 나머지는 루프 하나로 처리한다. */
static uint8_t *pl330_loop(uint8_t *p, uint32_t count, const uint8_t *body, uint32_t blen)
{
    uint32_t nests = count >> 8;
    uint32_t rest = count & 0xFFu;

    if (nests != 0u) {
        *p++ = 0x20u;                   /* DMALP lc0, nests / 바깥쪽 루프 DMALP lc0, nests */
        *p++ = (uint8_t)(nests - 1u);
        *p++ = 0x22u;                   /* DMALP lc1, 256 / 안쪽 루프 DMALP lc1, 256 */
        *p++ = 0xFFu;
        p = pl330_put(p, body, blen);
        *p++ = 0x3Cu;                   /* DMALPEND lc1: back to the first byte of the body
                                         * DMALPEND lc1로 본문의 첫 바이트로 돌아간다. */
        *p++ = (uint8_t)blen;
        *p++ = 0x38u;                   /* DMALPEND lc0: back to DMALP lc1 / DMALPEND lc0로 DMALP lc1에 돌아간다. */
        *p++ = (uint8_t)(blen + 4u);
    }
    if (rest != 0u) {
        *p++ = 0x20u;                   /* DMALP lc0, rest / 나머지 루프 DMALP lc0, rest */
        *p++ = (uint8_t)(rest - 1u);
        p = pl330_put(p, body, blen);
        *p++ = 0x38u;                   /* DMALPEND lc0 / 루프 종료 DMALPEND lc0 */
        *p++ = (uint8_t)blen;
    }
    return p;
}

/* Body of a peripheral loop, PL330_DEV_BODY bytes. cb = 0: single forms (one unit per request), 2: burst forms.
 * 주변 장치 루프 본문은 PL330_DEV_BODY바이트다. cb = 0이면 단일 형식(요청당 한 단위), 2면 버스트 형식이다. */
#define PL330_DEV_BODY      6u
static void pl330_dev_body(uint8_t *b, uint32_t dir, uint32_t p3, uint32_t cb)
{
    b[0] = (uint8_t)(0x30u | cb);       /* DMAWFP p, single / burst / DMAWFP p, 단일 / 버스트 */
    b[1] = (uint8_t)p3;
    if (dir == KW_DMA_DEV_TO_MEM) {
        b[2] = (uint8_t)(0x25u | cb);   /* DMALDPS / DMALDPB p: load and acknowledge
                                         * DMALDPS / DMALDPB p로 읽고 수신을 확인한다. */
        b[3] = (uint8_t)p3;
        b[4] = (uint8_t)(0x09u | cb);   /* DMASTS / DMASTB / 저장 명령 DMASTS / DMASTB */
    } else {
        b[2] = (uint8_t)(0x05u | cb);   /* DMALDS / DMALDB / 읽기 명령 DMALDS / DMALDB */
        b[3] = (uint8_t)(0x29u | cb);   /* DMASTPS / DMASTPB p: store and acknowledge
                                         * DMASTPS / DMASTPB p로 쓰고 완료를 확인한다. */
        b[4] = (uint8_t)p3;
    }
    b[5] = 0x13u;                       /* DMAWMB: the write is complete before the thread waits for the next request
                                         * DMAWMB로 다음 요청을 기다리기 전에 쓰기를 마친다. */
}

static uint32_t pl330_ccr(const struct pl330_data *d, uint32_t beats, uint32_t wl, uint32_t sinc, uint32_t dinc)
{
    uint32_t ccr = PL330_CCR_SRC_PRIV | PL330_CCR_DST_PRIV |
                   ((beats - 1u) << 4) | (wl << 1) | sinc |             /* source: length, size, increment
                        * 원본의 길이, 크기, 주소 증가 여부 */
                   ((beats - 1u) << 18) | (wl << 15) | (dinc << 14);    /* destination / 목적지 */

    if (d->ns != 0u)
        ccr |= PL330_CCR_SRC_NS | PL330_CCR_DST_NS;     /* a non-secure channel must not ask for secure accesses
                                                         * 비보안 채널은 보안 접근을 요청하면 안 된다. */
    return ccr;
}

/* Writes the program of one transfer into the buffer of the channel. KW_OK or KW_ENOMEM (too many bursts).
 * 채널 버퍼에 전송 한 건의 프로그램을 쓴다. 성공은 KW_OK, 버스트가 너무 많으면 KW_ENOMEM이다. */
static int pl330_build(const struct kw_device *dev, uint32_t chan, const struct kw_dma_xfer *x, uint32_t wl)
{
    const struct pl330_cfg *cfg = dev->cfg;
    struct pl330_data *d = dev->data;
    uint8_t *p = d->prog[chan];
    uint8_t body[PL330_DEV_BODY];
    uint32_t p3 = (uint32_t)d->ctlr.ch[chan].req << 3;
    uint32_t sinc = (x->dir != KW_DMA_DEV_TO_MEM && (x->flags & KW_DMA_F_SRC_FIXED) == 0u) ? 1u : 0u;
    uint32_t dinc = (x->dir != KW_DMA_MEM_TO_DEV && (x->flags & KW_DMA_F_DST_FIXED) == 0u) ? 1u : 0u;
    uint32_t beats = 16u, bs = 4u;      /* units per burst and its log2 / 버스트당 단위 수와 그 log2 */
    uint32_t units = x->len >> wl;
    uint32_t tail, cb;

    /* The burst: a power of two that fits the MFIFO share. For a peripheral it is the caller's value, which the class has
     * checked against the same share. Units for a fixed address are not packed: each takes a line (see pl330_hw_init()).
     * 버스트 크기는 할당된 MFIFO에 들어가는 2의 거듭제곱이다. 주변 장치에는 호출자의 값을 쓰며 클래스가 같은 할당량으로
     * 검사했다. 고정 주소의 단위는 묶지 않아 각각 한 줄을 차지한다(pl330_hw_init() 참고). */
    while (beats > 1u && ((beats << wl) > d->ctlr.burst_bytes || (dinc == 0u && (d->ctlr.bursts & beats) == 0u) ||
                          (x->dir != KW_DMA_MEM_TO_MEM && beats > x->burst))) {
        beats >>= 1;
        bs--;
    }
    tail = units & (beats - 1u);        /* units after the last whole burst / 마지막 온전한 버스트 뒤에 남은 단위 수 */
    units >>= bs;                       /* whole bursts / 온전한 버스트 수 */
    if (units > 65791u)
        return KW_ENOMEM;

    p = pl330_mov(p, PL330_MOV_DAR, 0u);            /* erratum 619517 (r1p0); harmless on later revisions
                                                     * 정오표 619517(r1p0). 이후 리비전에도 영향이 없다. */
    p = pl330_mov(p, PL330_MOV_SAR, x->src);        /* operand at PL330_PROG_SAR_IMM / PL330_PROG_SAR_IMM 위치의 피연산자 */
    p = pl330_mov(p, PL330_MOV_DAR, x->dst);        /* operand at PL330_PROG_DAR_IMM / PL330_PROG_DAR_IMM 위치의 피연산자 */
    p = pl330_mov(p, PL330_MOV_CCR, pl330_ccr(d, beats, wl, sinc, dinc));
    if (x->dir == KW_DMA_MEM_TO_MEM) {
        body[0] = 0x04u;                            /* DMALD / 읽기 명령 DMALD */
        body[1] = 0x08u;                            /* DMAST / 쓰기 명령 DMAST */
        p = pl330_loop(p, units, body, 2u);
        if (tail != 0u) {                           /* one shorter burst / 짧은 버스트 한 번 */
            p = pl330_mov(p, PL330_MOV_CCR, pl330_ccr(d, tail, wl, sinc, dinc));
            p = pl330_put(p, body, 2u);
        }
    } else {
        /* Burst or single forms: by what the peripheral raises, never by what fits the MFIFO. A burst request satisfies
         * DMAWFP single without being consumed, so single forms would then run without waiting.
         * 버스트와 단일 형식은 주변 장치가 올리는 요청으로 정한다. MFIFO에 들어가는 양을 기준으로 정하면 안 된다. 버스트
         * 요청은 소모되지 않고도 DMAWFP single 조건을 만족하므로 단일 형식 명령이 기다리지 않고 계속 실행될 수 있다. */
        cb = (x->burst > 1u || (cfg->flags & PL330_F_PERIPH_BURST) != 0u) ? 2u : 0u;
        if ((cfg->flags & PL330_F_NO_FLUSHP) == 0u) {
            *p++ = 0x35u;                           /* DMAFLUSHP p: the peripheral sends its request level again
                                                     * DMAFLUSHP p로 주변 장치가 요청 레벨을 다시 보내게 한다. */
            *p++ = (uint8_t)p3;
        }
        pl330_dev_body(body, x->dir, p3, cb);
        p = pl330_loop(p, units, body, PL330_DEV_BODY);
        if (tail != 0u) {
            if ((cfg->flags & PL330_F_PERIPH_BURST) != 0u) {
                /* The peripheral raises burst requests only: one request moves the rest.
                 * 주변 장치가 버스트 요청만 올리므로 요청 한 번에 나머지를 옮긴다. */
                p = pl330_mov(p, PL330_MOV_CCR, pl330_ccr(d, tail, wl, sinc, dinc));
                p = pl330_put(p, body, PL330_DEV_BODY - 1u);    /* the DMAWMB of every program follows
                                                                 * 모든 프로그램에 들어가는 DMAWMB가 이어진다. */
            } else {
                pl330_dev_body(body, x->dir, p3, 0u);   /* single requests: always one unit, whatever CCR says
                                                         * 단일 요청은 CCR 값에 상관없이 항상 한 단위다. */
                p = pl330_loop(p, tail, body, PL330_DEV_BODY);
            }
        }
    }
    *p++ = 0x13u;                       /* DMAWMB: every write of this channel has finished
                                         * DMAWMB로 이 채널의 쓰기가 모두 끝났다. */
    *p++ = 0x34u;                       /* DMASEV chan: event n belongs to channel n
                                         * DMASEV chan에서 이벤트 n은 채널 n에 속한다. */
    *p++ = (uint8_t)(chan << 3);
    *p = 0x00u;                         /* DMAEND / 종료 명령 DMAEND */
    return KW_OK;
}

/* ---- debug instructions, kill, go -------------------------------------------------------------------
 * 디버그 명령, 강제 종료, 시작 */
/* The lock of the controller is held in all of them: DBGINST0, DBGINST1 and DBGCMD belong together.
 * DBGINST0, DBGINST1, DBGCMD는 한 묶음이므로 모두 컨트롤러 락을 잡고 실행한다. */

/* Waits until the debug interface has taken the last instruction. KW_OK or KW_ETIMEOUT.
 * 디버그 인터페이스가 직전 명령을 받아들일 때까지 기다린다. KW_OK 또는 KW_ETIMEOUT을 반환한다. */
static int pl330_debug_idle(uintptr_t base)
{
    if ((kw_reg_read32(base + PL330_DBGSTATUS) & 1u) == 0u)     /* nearly always: then without the call
                                                                 * 거의 항상 이 경우여서 함수 호출을 생략한다. */
        return KW_OK;
    return kw_reg_poll32(base + PL330_DBGSTATUS, 1u, 0u, PL330_POLL_US);
}

/* Executes one instruction through the debug registers. KW_OK; KW_ETIMEOUT: the interface was busy and nothing was written;
 * KW_EBUSY: written, but not taken in time, so it may still be executed.
 * 디버그 레지스터로 명령 하나를 실행한다. 성공은 KW_OK다. 인터페이스가 바빠 쓰지 못했으면 KW_ETIMEOUT이다. 썼지만 제때
 * 받아들이지 않았으면 KW_EBUSY이며 나중에 실행될 수 있다. */
static int pl330_exec(uintptr_t base, uint32_t inst0, uint32_t inst1)
{
    /* A write while the previous instruction is pending would be ignored.
     * 앞 명령이 대기 중일 때 쓰면 무시된다. */
    if (pl330_debug_idle(base) != KW_OK)
        return KW_ETIMEOUT;
    kw_reg_write32(base + PL330_DBGINST0, inst0);
    kw_reg_write32(base + PL330_DBGINST1, inst1);
    kw_reg_write32(base + PL330_DBGCMD, 0u);
    return pl330_debug_idle(base) == KW_OK ? KW_OK : KW_EBUSY;
}

/* Brings a channel thread to Stopped from any state and drops its event. ev: NULL, or where to store whether the event was
 * pending, that is, whether the program had executed its DMASEV. KW_OK, or KW_ETIMEOUT: the thread may still run, a kill may be
 * under way, and an event that is pending stays so for the next call or the handler.
 * 어떤 상태에 있든 채널 스레드를 Stopped로 만들고 이벤트를 지운다. ev는 NULL이거나 이벤트가 대기 중이었는지, 즉 프로그램이
 * DMASEV를 실행했는지 저장할 곳이다. 성공은 KW_OK다. KW_ETIMEOUT이면 스레드가 여전히 실행 중이거나 강제 종료가 진행 중일 수
 * 있다. 대기 중인 이벤트는 다음 호출이나 핸들러가 볼 수 있게 남긴다. */
static int pl330_kill(const struct kw_device *dev, uint32_t chan, uint32_t *ev)
{
    const struct pl330_cfg *cfg = dev->cfg;
    uintptr_t base = cfg->res.base;
    uint32_t st = kw_reg_read32(base + PL330_CSR(chan)) & PL330_CSR_STATE;
    uint32_t e;

    if (st != PL330_ST_STOPPED) {
        /* A stop (ev is not NULL) has looked at the state before; a fault since then is known only here: the kill clears it.
         * 정지 처리(ev가 NULL이 아님)는 앞서 상태를 확인했다. 이후 생긴 폴트는 강제 종료로 지워지므로 여기서만 확인할 수 있다. */
        if (ev != NULL && st >= PL330_ST_FAULTING)
            ((struct pl330_data *)dev->data)->ctlr.ch[chan].result = KW_EIO;
        /* DMAKILL is also the only way out of Faulting.
         * Faulting에서 벗어나는 방법도 DMAKILL뿐이다. */
        if (st != PL330_ST_KILLING && st != PL330_ST_COMPLETING && pl330_exec(base, PL330_DBG_KILL(chan), 0u) != KW_OK)
            return KW_ETIMEOUT;
        if (kw_reg_poll32(base + PL330_CSR(chan), PL330_CSR_STATE, PL330_ST_STOPPED, PL330_POLL_US) != KW_OK)
            return KW_ETIMEOUT;
    }
    /* Stopped is 0, and so is every register of a controller that lost its clock or its power: then nothing says that the
     * thread has stopped. CRD is never 0.
     * Stopped는 0이지만 클록이나 전원이 끊긴 컨트롤러의 모든 레지스터도 0이다. 그 경우 스레드가 멈췄는지 알 수 없다. CRD는
     * 절대 0이 아니다. */
    if (kw_reg_read32(base + PL330_CRD) == 0u)
        return KW_ETIMEOUT;
    /* After Stopped, so that a DMASEV which raced the kill is gone too. INTMIS shows an event only while its INTEN bit is 1,
     * and only then INTCLR works.
     * 강제 종료와 동시에 실행된 DMASEV까지 지우도록 Stopped가 된 뒤에 한다. INTEN 비트가 1일 때만 INTMIS에 이벤트가 보이며
     * INTCLR도 이때만 동작한다. */
    e = kw_reg_read32(base + PL330_INTMIS) & KW_BIT(chan);
    if (e != 0u)
        kw_reg_write32(base + PL330_INTCLR, e);
    if (ev != NULL)
        *ev = e;
    return KW_OK;
}

/* DMAGO: starts channel thread chan at its program. The last DMAGO of the channel was taken, and its bit in `late` is 0. KW_OK,
 * KW_ETIMEOUT (nothing was written) or KW_EIO. After an error the thread does not run the program and never will; if that is not
 * certain, because the DMAGO was not taken in time, or the thread runs and does not stop, the transfer counts as started: its
 * buffers belong to the controller until a stop is confirmed.
 * DMAGO로 채널 스레드 chan이 해당 프로그램을 실행하게 한다. 이 채널의 직전 DMAGO는 이미 접수됐고 `late`의 해당 비트는 0이다.
 * KW_OK, KW_ETIMEOUT(쓰지 못함) 또는 KW_EIO를 반환한다. 오류가 나면 스레드가 프로그램을 실행하지 않으며 앞으로도 실행하지
 * 않는다. DMAGO를 제때 받아들이지 않거나 스레드가 실행 중이고 멈추지 않아 이를 보장할 수 없다면 전송을 시작한 것으로 간주한다.
 * 정지를 확인할 때까지 버퍼는 컨트롤러가 소유한다. */
static int pl330_go(const struct kw_device *dev, uint32_t chan)
{
    const struct pl330_cfg *cfg = dev->cfg;
    struct pl330_data *d = dev->data;
    uintptr_t base = cfg->res.base;
    uint32_t pbus = d->prog_bus + chan * PL330_PROG_BYTES;
    int r;

    r = pl330_exec(base, PL330_DBG_GO(chan, d->ns), pbus);
    if (r == KW_ETIMEOUT)
        return r;
    if (r == KW_EBUSY) {
        /* The DMAGO is pending and may be taken at any time. The transfer counts as started: channel, program and the
         * buffers of the consumer stay with the controller until a stop finds the debug interface free. It shall find a
         * program that ends at once; a thread that started before this byte changed runs the transfer to its end.
         * DMAGO가 대기 중이라 언제든 접수될 수 있다. 전송을 시작한 것으로 간주한다. 정지 처리에서 디버그 인터페이스가 비었음을
         * 확인할 때까지 채널, 프로그램, 사용자 버퍼는 컨트롤러가 소유한다. 나중에 시작하면 곧바로 끝나는 프로그램을 보게 한다.
         * 이 바이트를 바꾸기 전에 시작한 스레드는 전송을 끝까지 실행한다. */
        kw_dma_sync_for_cpu(pbus, PL330_PROG_BYTES, KW_DMA_TO_DEVICE);
        d->prog[chan][0] = 0x00u;                               /* DMAEND / 종료 명령 DMAEND */
        kw_dma_sync_for_device(pbus, PL330_PROG_BYTES, KW_DMA_TO_DEVICE);
        d->late |= (uint8_t)KW_BIT(chan);
        return KW_OK;
    }
    if ((kw_reg_read32(base + PL330_FSRD) & 1u) == 0u)
        return KW_OK;
    (void)pl330_exec(base, PL330_DBG_KILL_MANAGER, 0u);         /* the manager refused the DMAGO / 매니저가 DMAGO를 거부했다. */
    return pl330_kill(dev, chan, NULL) == KW_OK ? KW_EIO : KW_OK;
}

/* Stopped is the only state in which the program may be rewritten and DMAGO is not ignored. After its event a thread still
 * has to execute DMAEND: give it a moment, then kill.
 * 프로그램을 다시 쓸 수 있고 DMAGO가 무시되지 않는 상태는 Stopped뿐이다. 이벤트 뒤에도 스레드가 DMAEND를 실행해야 하므로 잠시
 * 기다린 뒤 강제 종료한다. */
static int pl330_settle(const struct kw_device *dev, uint32_t chan)
{
    const struct pl330_cfg *cfg = dev->cfg;
    uintptr_t csr = cfg->res.base + PL330_CSR(chan);

    if ((kw_reg_read32(csr) & PL330_CSR_STATE) == PL330_ST_STOPPED ||
        kw_reg_poll32(csr, PL330_CSR_STATE, PL330_ST_STOPPED, PL330_END_US) == KW_OK)
        return KW_OK;
    return pl330_kill(dev, chan, NULL);
}

/* ---- how much is left -------------------------------------------------------------------------------
 * 남은 전송량 */

/* An operand of a program, at any address.
 * 어느 주소에나 놓일 수 있는 프로그램의 피연산자 */
static inline uint32_t pl330_imm(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

/* Length of the running transfer: its end - the address operand of its program.
 * 진행 중인 전송 길이는 끝 주소에서 프로그램의 주소 피연산자 값을 뺀 값이다. */
static uint32_t pl330_len(const struct pl330_data *d, uint32_t chan)
{
    return d->end[chan] - pl330_imm(&d->prog[chan][((d->by_sar >> chan) & 1u) != 0u ? PL330_PROG_SAR_IMM : PL330_PROG_DAR_IMM]);
}

/* The register that follows the memory side: SARn for memory to peripheral, else DARn.
 * 메모리 쪽 주소를 따라가는 레지스터다. 메모리에서 주변 장치로 전송하면 SARn, 아니면 DARn이다. */
static uintptr_t pl330_areg(const struct kw_device *dev, uint32_t chan)
{
    const struct pl330_cfg *cfg = dev->cfg;
    const struct pl330_data *d = dev->data;

    return cfg->res.base + (((d->by_sar >> chan) & 1u) != 0u ? PL330_SAR(chan) : PL330_DAR(chan));
}

/* Program counter of the thread as an offset into its program.
 * 스레드의 프로그램 카운터를 프로그램 시작점 기준 오프셋으로 나타낸다. */
static uint32_t pl330_pc(const struct kw_device *dev, uint32_t chan)
{
    const struct pl330_cfg *cfg = dev->cfg;
    const struct pl330_data *d = dev->data;

    return kw_reg_read32(cfg->res.base + PL330_CPC(chan)) - (d->prog_bus + chan * PL330_PROG_BYTES);
}

/* Bytes left = end of the memory side - addr, the address that the thread has reached, + what may not be written yet although
 * the address counts it: never less than what is really left. `waits`: at addr or behind it the thread waited for a request,
 * and then all in front of addr is written. In every other state a peripheral transfer has one burst that may be loaded and
 * not written, a copy as many as the write queue holds.
 * 남은 바이트 수는 메모리 쪽 끝 주소에서 스레드가 도달한 주소 addr를 뺀 뒤 주소에는 반영됐으나 아직 쓰이지 않았을 수 있는 양을
 * 더한다. 실제 남은 양보다 작지는 않다. `waits`이면 addr 또는 그 뒤에서 스레드가 요청을 기다렸으므로 addr 앞은 모두 기록됐다.
 * 다른 상태에서는 주변 장치 전송이라면 한 버스트, 복사라면 쓰기 큐에 들어가는 만큼 읽기만 하고 아직 쓰지 않았을 수 있다. */
static uint32_t pl330_rest(const struct kw_device *dev, uint32_t chan, uint32_t addr, int waits)
{
    const struct pl330_cfg *cfg = dev->cfg;
    const struct pl330_data *d = dev->data;
    uint32_t len = pl330_len(d, chan), n = d->end[chan] - addr, ccr, burst;

    if (!waits) {
        ccr = d->prog[chan][PL330_PROG_CCR_IMM];
        burst = (((ccr >> 4) & 0xFu) + 1u) << ((ccr >> 1) & 7u);
        n += burst;
        if (((d->copy >> chan) & 1u) != 0u)
            n += burst * ((kw_reg_read32(cfg->res.base + PL330_CRD) >> 8) & 0xFu);
    }
    return n > len ? len : n;
}

static uint32_t pl330_state(uintptr_t base, uint32_t chan) { return kw_reg_read32(base + PL330_CSR(chan)) & PL330_CSR_STATE; }

/* Until the thread has executed its four moves, SARn and DARn hold the addresses of the transfer BEFORE this one (the end of
 * the same buffer, if it is used again): then the whole length is left. So it is behind a late DMAGO: the thread may not have
 * started, and its counter is that of the transfer before, too.
 * 스레드가 네 개의 이동 명령을 실행하기 전에는 SARn과 DARn에 이전 전송의 주소가 남는다. 버퍼를 재사용했다면 같은 버퍼의 끝
 * 주소다. 이때는 전체 길이가 남아 있다. DMAGO가 늦어도 마찬가지다. 아직 스레드가 시작하지 않았을 수 있고 카운터도 이전 전송의
 * 값이다. */
static uint32_t pl330_left(const struct kw_device *dev, uint32_t chan)
{
    if (KW_DMA_SLOT(PL330_ANY_CLOSED, dev, chan, PL330_SLOTS) != KW_OK)
        return 0u;

    const struct pl330_cfg *cfg = dev->cfg;
    uintptr_t base = cfg->res.base;
    uint32_t addr;

    if ((kw_reg_read32(base + PL330_INTMIS) & KW_BIT(chan)) != 0u)
        return 0u;                              /* complete, and the handler has not run yet
                                                 * 완료됐지만 핸들러가 아직 실행되지 않았다. */
    if ((((const struct pl330_data *)dev->data)->late & KW_BIT(chan)) != 0u ||
        pl330_pc(dev, chan) < PL330_PROG_BODY)  /* the counter first, the address afterwards, the state last
                                                 * 카운터, 주소, 상태 순서로 읽는다. */
        return pl330_len(dev->data, chan);
    addr = kw_reg_read32(pl330_areg(dev, chan));
    return pl330_rest(dev, chan, addr, pl330_state(base, chan) == PL330_ST_WAIT_PERIPH);
}

/* ---- operations of the class ------------------------------------------------------------------------
 * 클래스 연산 */

int pl330_hw_init(const struct kw_device *dev)
{
    const struct pl330_cfg *cfg = dev->cfg;
    struct pl330_data *d = dev->data;
    uintptr_t base = cfg->res.base;
    uint32_t id, cr0, crd, nch, nev, lines, share, n, c;
    int r = KW_DMA_LIFE(PL330_ANY_CLOSED, dev, KW_DMA_LIFE_START);

    if (r != KW_OK)
        return r;
    r = kw_clk_enable(&cfg->res.clk);
    if (r != KW_OK)
        return r;
    id = kw_dma_id4(base + PL330_PERIPH_ID0);
    r = KW_ENODEV;
    if ((id & PL330_ID_MASK) != PL330_ID_VALUE)
        goto fail;
    r = KW_ENOTSUP;
    if (((id >> 20) & 0xFu) == 0u)
        goto fail;                              /* r0p0: its errata need changes this driver does not have
                                                 * r0p0의 정오표에 필요한 수정 사항은 이 드라이버에 없다. */
    cr0 = kw_reg_read32(base + PL330_CR0);
    crd = kw_reg_read32(base + PL330_CRD);
    nch = ((cr0 >> 4) & 7u) + 1u;
    nev = ((cr0 >> 17) & 0x1Fu) + 1u;
    d->nperiph = (uint8_t)((cr0 & 1u) != 0u ? ((cr0 >> 12) & 0x1Fu) + 1u : 0u);
    d->ns = (uint8_t)((cr0 >> 2) & 1u);
    /* MFIFO lines per channel of the hardware; one line is kept for a destination that is not bus-aligned. No division: the
     * helper of libgcc is not worth a call.
     * A line holds a bus word, but units for a fixed address that are narrower than the bus are not packed: each of them takes
     * a line of its own. kw_dma_burst() is asked without a direction, so no burst has more units than the share has lines.
     * 하드웨어 채널당 MFIFO 줄 수. 버스에 맞춰 정렬되지 않은 목적지를 위해 한 줄을 남긴다. libgcc 보조 함수를 부를 만큼의
     * 이점이 없어 나눗셈을 쓰지 않는다. 한 줄에 버스 워드 하나가 들어가지만 고정 주소에서 버스보다 좁은 단위는 묶지 않아 각자
     * 한 줄을 차지한다. kw_dma_burst()에는 방향을 지정하지 않으므로 어떤 버스트도 할당된 줄 수보다 많은 단위를 담지 않는다. */
    lines = ((crd >> 20) & 0x3FFu) + 1u;
    for (share = 0u; lines >= nch; lines -= nch)
        share++;
    for (n = 16u; n > 1u && n > share; n >>= 1)
        ;
    d->ctlr.bursts = (uint8_t)(2u * n - 1u);    /* 1, 2, 4 .. n units, n at most 16, as far as they fit:
                                                 * 1, 2, 4 .. n단위. n은 들어가는 만큼만, 최대 16이다. */
    d->ctlr.burst_bytes = (uint16_t)((share > 1u ? share - 1u : 1u) << (crd & 7u));

    r = KW_EIO;
    if (pl330_debug_idle(base) != KW_OK)        /* an instruction that somebody left pending would start a thread later
                                                 * 누군가 대기 상태로 남긴 명령이 나중에 스레드를 시작할 수 있다. */
        goto fail;
    if ((kw_reg_read32(base + PL330_FSRD) & 1u) != 0u && pl330_exec(base, PL330_DBG_KILL_MANAGER, 0u) != KW_OK)
        goto fail;
    for (c = 0u; c < nch; c++)                  /* whatever was left running or faulted
                                                 * 실행 중이거나 폴트 상태로 남은 것 모두 */
        if (pl330_kill(dev, c, NULL) != KW_OK)
            goto fail;
    if (d->prog_bus == 0u) {                    /* once, and the last step that can fail: mapped until remove
                                                 * 한 번만 매핑하며 실패할 수 있는 마지막 단계다. remove까지 유지한다. */
        r = kw_dma_map(d->prog, sizeof d->prog, KW_DMA_TO_DEVICE, &d->prog_bus);
        if (r != KW_OK)
            goto fail;
    }
    n = nch < nev ? nch : nev;
    if (n > PL330_SLOTS)
        n = PL330_SLOTS;
    kw_reg_write32(base + PL330_INTCLR, kw_reg_read32(base + PL330_INTEN));     /* while the old enables are set
         * 이전 활성화 비트가 켜져 있을 때 */
    kw_reg_write32(base + PL330_INTEN, (1u << n) - 1u);     /* events 0 .. n-1 are interrupts, for good
                                                             * 이벤트 0 .. n-1은 계속 인터럽트로 쓴다. */
    kw_reg_write32(base + PL330_INTCLR, (1u << n) - 1u);    /* an event that was pending without its enable
                                                             * 활성화 비트가 꺼진 채 대기하던 이벤트 */
    d->ctlr.nchan = (uint8_t)n;
    d->ctlr.marks = KW_DMA_M_ON;
    return KW_OK;
fail:
    kw_clk_disable(&cfg->res.clk);
    return r;
}

static int pl330_start(const struct kw_device *dev, uint32_t chan, const struct kw_dma_xfer *x, uint32_t wl)
{
    int r = KW_DMA_ISSUE(PL330_ANY_CLOSED, dev, chan, x, wl, PL330_CLOSED_LO, PL330_CLOSED_HI);
    const struct pl330_cfg *cfg = dev->cfg;
    struct pl330_data *d = dev->data;
    uint32_t pbus = d->prog_bus + chan * PL330_PROG_BYTES, bit = 1u << chan;

    if (r != KW_OK)
        return r;
    if ((x->dir != KW_DMA_MEM_TO_MEM && d->ctlr.ch[chan].req >= d->nperiph) ||
        wl > (kw_reg_read32(cfg->res.base + PL330_CRD) & 7u))           /* log2 of the bus bytes / 버스 바이트 수의 log2 */
        return KW_EINVAL;
    /* The debug interface may be busy with an instruction for another channel. This one has no DMAGO pending, else it would be
     * busy. The thread: it may still have its DMAEND to execute.
     * 디버그 인터페이스가 다른 채널 명령을 처리 중일 수 있다. 이 채널에 대기 중인 DMAGO가 있으면 이미 사용 중일 테므로
     * 여기에는 없다. 다만 스레드는 아직 DMAEND를 실행해야 할 수 있다. */
    r = pl330_debug_idle(cfg->res.base);
    if (pl330_settle(dev, chan) != KW_OK)
        return KW_EBUSY;
    if (r != KW_OK)
        return r;
    kw_dma_sync_for_cpu(pbus, PL330_PROG_BYTES, KW_DMA_TO_DEVICE);
    r = pl330_build(dev, chan, x, wl);
    kw_dma_sync_for_device(pbus, PL330_PROG_BYTES, KW_DMA_TO_DEVICE);   /* also the barrier before DBGCMD
         * DBGCMD 전의 장벽 역할도 한다. */
    if (r != KW_OK)
        return r;
    if (x->dir == KW_DMA_MEM_TO_DEV) {
        d->end[chan] = x->src + x->len;
        d->by_sar |= (uint8_t)bit;
    } else {
        d->end[chan] = x->dst + x->len;
        d->by_sar &= (uint8_t)~bit;
    }
    d->copy = (uint8_t)(x->dir == KW_DMA_MEM_TO_MEM ? d->copy | bit : d->copy & ~bit);
    return pl330_go(dev, chan);
}

static int pl330_stop(const struct kw_device *dev, uint32_t chan, uint32_t *left)
{
    if (KW_DMA_SLOT(PL330_ANY_CLOSED, dev, chan, PL330_SLOTS) != KW_OK)
        return KW_EGUARD;

    const struct pl330_cfg *cfg = dev->cfg;
    struct pl330_data *d = dev->data;
    uintptr_t base = cfg->res.base, areg = pl330_areg(dev, chan);
    /* Before the kill: afterwards the thread is Stopped and its program counter means nothing. In this order: an address that is
     * read behind the four moves is one of this transfer, and a thread that waits after that has written all in front of it.
     * 강제 종료 전에 읽는다. 종료 뒤에는 스레드가 Stopped이고 프로그램 카운터에 의미가 없다. 순서를 지키면 네 이동 명령 뒤에
     * 읽은 주소는 현재 전송의 것이며 그 뒤 대기 상태인 스레드는 해당 주소 앞을 모두 기록한 것이다. */
    uint32_t pc = pl330_pc(dev, chan);
    uint32_t a0 = kw_reg_read32(areg);
    uint32_t st = pl330_state(base, chan);
    uint32_t late = d->late & KW_BIT(chan), a1, ev, n;
    int r;

    if (late != 0u && pl330_debug_idle(base) != KW_OK)
        return KW_ETIMEOUT;                     /* nothing is confirmed while the debug interface holds the DMAGO
                                                 * 디버그 인터페이스가 DMAGO를 붙잡고 있으면 아무것도 확정할 수 없다. */
    r = pl330_kill(dev, chan, &ev);
    if (r != KW_OK)
        return r;
    /* The transfer had ended with a fault. Or its DMAGO was late: the thread found DMAEND, or ran a part of the program, and how
     * much it moved is unknown.
     * 전송이 폴트로 끝났거나 DMAGO가 늦었다. 후자라면 스레드가 DMAEND를 만났거나 프로그램 일부만 실행해 전송량을 알 수 없다. */
    if (late != 0u || st >= PL330_ST_FAULTING) {
        d->late &= (uint8_t)~KW_BIT(chan);
        return KW_EIO;
    }
    a1 = kw_reg_read32(areg);
    if (ev != 0u) {
        n = 0u;                                 /* the program had passed DMAWMB and DMASEV: all is written
                                                 * 프로그램이 DMAWMB와 DMASEV를 지났으므로 모두 기록됐다. */
    } else if (st == PL330_ST_STOPPED || st == PL330_ST_KILLING) {
        /* A thread that stops without its event was killed by a stop which had given up on it. Nobody has seen how far it had
         * come, and its address may still be that of the transfer before: nothing counts as written.
         * 이벤트 없이 멈춘 스레드는 이전에 정지를 확인하지 못한 호출이 강제 종료한 것이다. 어디까지 진행했는지 아무도 보지
         * 못했고 주소도 이전 전송의 값일 수 있어 아무것도 쓰지 않은 것으로 본다. */
        n = pl330_len(d, chan);
    } else if (pc < PL330_PROG_BODY) {          /* the moves had not run: an address of the transfer before, unless it changed
                                                 * 이동 명령 실행 전이다. 바뀌지 않았다면 이전 전송의 주소다. */
        n = a1 == a0 ? pl330_len(d, chan) : pl330_rest(dev, chan, a1, 0);
    } else if (st == PL330_ST_WAIT_PERIPH) {    /* what the thread has done since then may be written or not
                                                 * 그 뒤에 스레드가 처리한 내용은 기록됐을 수도 있고 아닐 수도 있다. */
        n = pl330_rest(dev, chan, a0, 1);
    } else {
        n = pl330_rest(dev, chan, a1, 0);
    }
    *left = n;
    return KW_OK;
}

#if KW_CFG_DMA_CYCLIC
/* The last look before the program of a ring runs once more: its operands lie in RAM, and somebody may have changed them. KW_OK or
 * KW_EGUARD.
 * 링 프로그램을 다시 실행하기 전 마지막 검사다. 피연산자가 RAM에 있어 누군가 바꿨을 수 있다. KW_OK 또는 KW_EGUARD를 반환한다. */
static int pl330_again(const struct kw_device *dev, uint32_t chan)
{
#if PL330_ANY_CLOSED
    const struct pl330_data *d = dev->data;
    const uint8_t *p = d->prog[chan];
    const uint32_t ccr = pl330_imm(p + PL330_PROG_CCR_IMM);
    struct kw_dma_xfer y = { .src = pl330_imm(p + PL330_PROG_SAR_IMM), .dst = pl330_imm(p + PL330_PROG_DAR_IMM), .len = pl330_len(d, chan) };

    y.dir = ((d->copy >> chan) & 1u) != 0u ? KW_DMA_MEM_TO_MEM : ((d->by_sar >> chan) & 1u) != 0u ? KW_DMA_MEM_TO_DEV : KW_DMA_DEV_TO_MEM;
    y.flags = (uint8_t)(((ccr & 1u) == 0u ? KW_DMA_F_SRC_FIXED : 0u) | ((ccr & (1u << 14)) == 0u ? KW_DMA_F_DST_FIXED : 0u));
    return KW_DMA_REISSUE(PL330_ANY_CLOSED, dev, chan, &y, (ccr >> 1) & 7u, PL330_CLOSED_LO, PL330_CLOSED_HI);
#else
    (void)dev; (void)chan;
    return KW_OK;
#endif
}
#endif

/* Interrupt handler for every line: the event lines and irq_abort. Returns 1 only if it ended a transfer, reported a round of
 * a ring, or removed a fault.
 * 모든 이벤트 선과 irq_abort의 인터럽트 핸들러다. 전송을 끝냈거나 링 한 바퀴를 알렸거나 폴트를 해소했을 때만 1을 반환한다. */
static int pl330_isr(const struct kw_device *dev)
{
    const struct pl330_cfg *cfg = dev->cfg;
    struct pl330_data *d = dev->data;
    uintptr_t base = cfg->res.base;
    uint32_t key, ev, flt, c;
    int n = 0, stuck = 0;

    key = kw_drv_spin_lock(&d->ctlr.lock);
    if ((d->ctlr.marks & KW_DMA_M_ON) == 0u) {              /* suspended since the caller looked: no clock
                                                             * 호출자가 확인한 뒤 절전 상태에 들어가 클록이 없다. */
        kw_drv_spin_unlock(&d->ctlr.lock, key);
        return 0;
    }
    ev = kw_reg_read32(base + PL330_INTMIS);
    flt = kw_reg_read32(base + PL330_FSRC);
    if (ev != 0u)
        kw_reg_write32(base + PL330_INTCLR, ev);            /* exactly what was read / 읽은 값 그대로 */
    d->late &= (uint8_t)~(ev | flt);                        /* these threads did start, and in time
                                                             * 이 스레드들은 제때 시작했다. */
    for (c = 0u; c < d->ctlr.nchan; c++) {
        if (((ev | flt) & KW_BIT(c)) == 0u)
            continue;
        if ((flt & KW_BIT(c)) != 0u) {
#if KW_CFG_DRIVER_DEBUG
            d->fault[0] = kw_reg_read32(base + PL330_FTR(c));   /* unknown after the kill / 강제 종료 뒤에는 알 수 없다. */
            d->fault[1] = kw_reg_read32(base + PL330_CPC(c));
#endif
            /* The kill leaves Faulting, and irq_abort drops. One kill that is not confirmed means the debug interface is
             * stuck: do not wait for it again in this run.
             * 강제 종료하면 Faulting에서 벗어나고 irq_abort가 내려간다. 한 번이라도 강제 종료를 확인하지 못하면 디버그
             * 인터페이스가 멈춘 것이므로 이번 실행에서는 더 기다리지 않는다. */
            if (stuck == 0 && pl330_kill(dev, c, NULL) == KW_OK)
                n = 1;
            else
                stuck = 1;
        }
        if (d->ctlr.ch[c].state != KW_DMA_CH_BUSY)
            continue;
        n = 1;
        if ((flt & KW_BIT(c)) != 0u) {
            kw_dma_complete(&d->ctlr, c, KW_EIO);
            continue;
        }
        kw_dma_complete(&d->ctlr, c, KW_OK);
#if KW_CFG_DMA_CYCLIC
        /* A ring: the same program again (a callback calls no kw_dma_*(), so the slot is still busy). A DMAGO that is late
         * leaves it busy and silent: the stop of the consumer answers KW_EIO.
         * 링이면 같은 프로그램을 다시 실행한다. 콜백은 kw_dma_*()를 호출하지 않아 slot은 계속 사용 중이다. DMAGO가 늦으면 사용
         * 중 상태로 남고 통지는 없다. 사용자가 정지하면 KW_EIO를 반환한다. */
        if ((d->ctlr.ch[c].flags & KW_DMA_F_CYCLIC) != 0u &&
            (pl330_settle(dev, c) != KW_OK || pl330_again(dev, c) != KW_OK || pl330_go(dev, c) != KW_OK)) {
            d->ctlr.ch[c].flags = 0u;
            kw_dma_complete(&d->ctlr, c, KW_EIO);
        }
#endif
    }
    n = kw_dma_handled(&d->ctlr, n);
    kw_drv_spin_unlock(&d->ctlr.lock, key);
    return n;
}

static int pl330_suspend(const struct kw_device *dev)
{
    const struct pl330_cfg *cfg = dev->cfg;
    struct pl330_data *d = dev->data;
    uint32_t key;
    int r = KW_DMA_LIFE(PL330_ANY_CLOSED, dev, KW_DMA_LIFE_STOP);

    if (r != KW_OK)
        return r;
    key = kw_drv_spin_lock(&d->ctlr.lock);
    r = kw_dma_busy(&d->ctlr) ? KW_EBUSY : KW_OK;
    if (r == KW_OK)
        d->ctlr.marks = 0u;
    kw_drv_spin_unlock(&d->ctlr.lock, key);
    if (r == KW_OK)
        kw_clk_disable(&cfg->res.clk);          /* a thread may still have its DMAEND to execute: the resume kills it
                                                 * 스레드가 아직 DMAEND를 실행해야 할 수 있다. 절전 복귀 때 강제 종료한다. */
    return r;
}

static void pl330_remove(const struct kw_device *dev)
{
    const struct pl330_cfg *cfg = dev->cfg;
    struct pl330_data *d = dev->data;
    uint32_t key, on, c;
    int drained = 1;                            /* also with the clock off: no slot was busy then, so no DMAGO is pending
                                                 * 클록이 꺼져도 같다. 그때 사용 중인 slot이 없었으므로 대기 중인 DMAGO도 없다. */

    if (KW_DMA_LIFE(PL330_ANY_CLOSED, dev, KW_DMA_LIFE_STOP) != KW_OK)
        return;
    key = kw_drv_spin_lock(&d->ctlr.lock);
    on = d->ctlr.marks & KW_DMA_M_ON;
    if (on != 0u) {
        drained = pl330_debug_idle(cfg->res.base) == KW_OK;
        for (c = 0u; c < d->ctlr.nchan; c++)
            if (pl330_kill(dev, c, NULL) != KW_OK)
                drained = 0;
        kw_reg_write32(cfg->res.base + PL330_INTEN, 0u);
    }
    d->ctlr.nchan = 0u;
    d->ctlr.marks = 0u;
    kw_drv_spin_unlock(&d->ctlr.lock, key);
    if (drained != 0 && d->prog_bus != 0u) {    /* a controller that broke after its last release may still fetch
                                                 * 마지막 반납 뒤 고장 난 컨트롤러가 아직 명령을 가져갈 수 있다. */
        kw_dma_unmap(d->prog, sizeof d->prog, KW_DMA_TO_DEVICE, d->prog_bus);
        d->prog_bus = 0u;
    }
    if (on != 0u)
        kw_clk_disable(&cfg->res.clk);
}

const struct kw_dma_ops pl330_api = { .start = pl330_start, .stop = pl330_stop, .left = pl330_left };

const struct kw_driver kw_drv_pl330 = {
    .isr = pl330_isr, .probe = pl330_hw_init, .remove = pl330_remove, .suspend = pl330_suspend, .resume = pl330_hw_init,
    .api = &pl330_api,
};
