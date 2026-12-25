/* Behavioural model of the Arm CoreLink DMA-330 (PL330): its registers, the interpreter of its programs, and the handshake
 * with peripherals on the request interfaces. Written from the technical reference manual, not from the driver.
 *
 * It reports what the manual forbids or leaves open, and what a driver must not do although the hardware would let it: a
 * program that is rewritten while its thread can still fetch it, and a program without the shape that this project uses. */
#ifndef PL330_MODEL_H
#define PL330_MODEL_H

#include "kw_sim_model.h"

#define PL330M_CHANNELS     8u
#define PL330M_EVENTS       32u
#define PL330M_INTERFACES   32u
#define PL330M_PROG_MAX     256u    /* bytes of a program that the model remembers */
#define PL330M_SIZE         0x1000u
#define PL330M_FOREVER      0xFFFFFFFFu
#define PL330M_QUEUE        16u     /* most writes that the write queue of a build can hold */

/* States of a thread, bits 3:0 of CSRn and DSR. */
enum pl330m_state {
    PL330M_STOPPED = 0x0, PL330M_EXECUTING = 0x1, PL330M_WAIT_EVENT = 0x4, PL330M_BARRIER = 0x5,
    PL330M_WAIT_PERIPH = 0x7, PL330M_KILLING = 0x8, PL330M_COMPLETING = 0x9, PL330M_FAULTING_COMPLETING = 0xE, PL330M_FAULTING = 0xF
};
/* Bits of FTRn and FTRD. */
#define PL330M_F_UNDEF          (1u << 0)
#define PL330M_F_OPERAND        (1u << 1)
#define PL330M_F_GO             (1u << 4)       /* manager */
#define PL330M_F_EVENT          (1u << 5)       /* security */
#define PL330M_F_PERIPH         (1u << 6)       /* security */
#define PL330M_F_RDWR           (1u << 7)       /* security */
#define PL330M_F_MFIFO          (1u << 12)
#define PL330M_F_STORE          (1u << 13)
#define PL330M_F_FETCH          (1u << 16)
#define PL330M_F_WRITE          (1u << 17)
#define PL330M_F_READ           (1u << 18)
#define PL330M_F_DEBUG          (1u << 30)
/* A request, as an interface holds it, and the request type that DMAWFP leaves in a thread. */
enum pl330m_req { PL330M_NONE, PL330M_SINGLE, PL330M_BURST };

struct pl330m_chan {
    uint32_t pc, sar, dar, ccr, ftr;
    uint32_t delay;                 /* ticks until Completing, Killing or Faulting completing ends */
    uint32_t fill;                  /* bytes in the MFIFO: loaded and not stored */
    uint32_t prog;                  /* start address of the program */
    uint8_t  fifo[16u * 16u];
    uint8_t  code[PL330M_PROG_MAX]; /* what the thread has fetched, its instruction cache; known[n] = 1: byte n is there */
    uint8_t  known[PL330M_PROG_MAX];
    uint8_t  state, ns, lc[2];
    uint8_t  wakeup, wfp;           /* of CSRn: the event or the interface that it waits for; how the last DMAWFP waited */
    uint8_t  rt, last;              /* request_type (enum pl330m_req) and request_last */
    uint8_t  ends;                  /* how much of DMAWMB, DMASEV own event the last instructions were: 0, 1, 2 */
};
/* One peripheral request interface. */
struct pl330m_if {
    uint8_t req;                    /* enum pl330m_req: what the peripheral asks for and no DMAWFP has consumed */
    uint8_t ack;                    /* the type whose acknowledge is outstanding: no request is taken before it */
    uint8_t flush;                  /* DMAFLUSHP has been sent and is not answered: no request is taken before that */
    uint8_t deaf;                   /* erratum 784573: single requests are ignored until a burst request comes */
};
/* A store whose write has not reached the bus yet. The address register of the thread counts it already; a kill drops it. */
struct pl330m_write {
    uint32_t addr, size, beats;
    uint8_t  chan, inc;
    uint8_t  ack, port;             /* enum pl330m_req: the acknowledge that interface `port` gets with the write response */
    uint8_t  data[16u * 16u];
};
struct pl330_model {
    const struct kw_sim_env *env;
    struct pl330m_chan ch[PL330M_CHANNELS];
    struct pl330m_if iface[PL330M_INTERFACES];
    struct pl330m_write queue[PL330M_QUEUE];
    uint32_t queued;                /* writes in queue[], the oldest one first */
    /* build of the hardware */
    uint32_t cr0, crd, rev, req_first, irq_event, irq_abort, irq_wired, one_line;
    uint32_t out, out_abort;        /* levels that the lines have now: event lines, irq_abort if it has one of its own */
    uint32_t nchan, nevents, nperiph, bus_bytes, mfifo_lines, queue_len;
    /* registers */
    uint32_t inten, ris, wd;
    uint32_t dbg0, dbg1, dbg_left;  /* the debug instruction; ticks until it is taken */
    uint32_t mgr_state, mgr_ftr;
    uint8_t  dbg_busy;
    /* what the test can change; pl330_model_init() sets the values that are given here */
    uint32_t step;                  /* instructions of each thread per tick, 64 */
    uint32_t dbg_delay;             /* ticks before a debug instruction is taken, 1; PL330M_FOREVER: never. DBGSTATUS is 1 */
    uint32_t end_delay;             /* ticks in Completing, 1 */
    uint32_t kill_delay;            /* ticks in Killing, 1; PL330M_FOREVER: a kill is never confirmed */
    uint32_t cr3, cr4;              /* bit n = 1: event n, interface n is non-secure; all ones */
    uint32_t slow;                  /* how fast the write queue empties. 0: behind every instruction; n: n writes at the start
                                     * of each tick, so that a thread is ahead of its writes, 0 */
    uint32_t budget;                /* units that may still be loaded; PL330M_FOREVER: no limit */
    uint8_t  frozen;                /* no thread executes anything, 0 */
    uint8_t  no_flush_ack;          /* no peripheral answers DMAFLUSHP, 0 */
    uint8_t  keep_ftr;              /* a kill leaves the fault type registers as they are, 0 */
    uint8_t  burst_only;            /* every request is a burst request, 0 */
    uint8_t  erratum_784573;        /* r1p0, r1p1: a kill in DMAWFP burst makes the interface deaf, 0 */
    uint8_t  free_form;             /* programs of any shape, 0: for the test of the model itself */
    /* what the test can look at */
    uint64_t progress;              /* grows with everything that happens in a tick */
    uint32_t gos, kills, loads, stores, flushes;
    uint32_t last_go, last_kill;    /* DBGINST0 of the last DMAGO and of the last DMAKILL that was taken */
    uint32_t max_lines;             /* most MFIFO lines in use at a time */
    uint32_t dropped;               /* writes that a kill or a fault has taken out of the queue */
};

/* Power-on state. cfg->irq[0]: line of event 0, event n on irq[0] + n; irq[1]: irq_abort, 0 = not wired; both may be the same
 * line. cfg->param: [0] CR0, [1] CRD, [2] revision (0 = r0p0 .. 3 = r1p2), [3] first request line, [4] number of events that
 * have a line, 0 = all, [5] 1: all events on irq[0], [6] 1: a debug instruction is taken at once (dbg_delay 0).
 * Interface r looks at the request levels first + 2 r, "a whole burst can be served", and first + 2 r + 1, "one unit can be
 * served"; an interface whose levels do not exist never sees a request. */
void pl330_model_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg);
extern const struct kw_sim_model_ops pl330_model_ops;
extern const struct kw_sim_model_desc pl330_model_desc;

/* For tests. */

/* The next `units` units may be loaded; a thread whose next load needs more waits in front of it, a peripheral program in its
 * DMAWFP, as if the request had not come yet. 0: every thread stops where it is. PL330M_FOREVER: no limit. */
void pl330_budget(struct pl330_model *m, uint32_t units);
/* 1: a kill is taken, and never confirmed. 0: it is, those under way included. */
void pl330_stuck(struct pl330_model *m, int on);
/* The debug instruction that waits is taken now, whatever dbg_delay says. */
void pl330_debug_take(struct pl330_model *m);
/* What an earlier image may have left: channel n runs a program at pc, an address below 0x80000000, and waits for interface 0;
 * it is Faulting with the type ftr; the manager is Faulting. */
void pl330_preset_running(struct pl330_model *m, uint32_t n, uint32_t pc);
void pl330_preset_fault(struct pl330_model *m, uint32_t n, uint32_t ftr);
void pl330_preset_manager_fault(struct pl330_model *m);

/* CR0 and CRD for a build. nperiph 0: no request interface; bus: bytes of the data bus, 4, 8 or 16. */
#define PL330M_CR0(nchan, nperiph, nevents, ns) \
    ((((nevents) - 1u) << 17) | ((nperiph) != 0u ? ((nperiph) - 1u) << 12 | 1u : 0u) | (((nchan) - 1u) << 4) | ((ns) << 2))
#define PL330M_CRD(lines, bus)      /* read and write queue: 16 entries */ \
    ((((lines) - 1u) << 20) | 0x000F7F70u | ((bus) == 4u ? 2u : (bus) == 8u ? 3u : 4u))

#endif /* PL330_MODEL_H */
