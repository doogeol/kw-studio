/* Host simulation: register bus with access checks, level interrupt lines, virtual time and DMA mappings with shadow
 * buffers. See kw_sim_bus.h. It is component arch of the simulation and calls nothing of the kernel.
 *
 * One host mutex guards all bus state and is held while a model callback runs, so models need no locking. The hooks of
 * kw_sim_at_access() and kw_sim_watch() and the platform's interrupt poll run after the access, without the mutex: they
 * may use the bus.
 * 호스트 시뮬레이션용 레지스터 버스다. 접근 검사, 레벨 인터럽트 라인, 가상 시간, 섀도 버퍼를 쓰는 DMA 매핑을 제공한다.
 * kw_sim_bus.h를 참고한다. 시뮬레이션의 arch 컴포넌트이며 커널 함수를 호출하지 않는다. 호스트 mutex 하나가 버스 상태 전체를
 * 보호하고 모델 콜백 실행 중에도 유지되므로 모델에는 잠금이 필요 없다. kw_sim_at_access()와 kw_sim_watch()의 훅 및 플랫폼의
 * 인터럽트 폴링은 접근 후 mutex 없이 실행하므로 버스를 쓸 수 있다. */
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <kw/kw_err.h>
#include <kw/dma_map.h>
#include <kw/drv_arch.h>
#include <kw/guard.h>
#include "kw_sim_bus.h"

#define MAX_REGIONS 32
#define MAX_LINES   64
#define MAX_REQS    64
#define MAX_MAPS    16
#define MAP_BASE    0x80000000u     /* bus addresses of mapped DMA buffers: 16 windows of 16 MiB
                                     * 매핑된 DMA 버퍼용 버스 주소다. 16 MiB 구간 16개다. */
#define MAP_SPAN    0x01000000u
#define STORM_LIMIT 1000u
#define TRACE_LEN   64u

static pthread_mutex_t bus_mu = PTHREAD_MUTEX_INITIALIZER;
static const struct kw_sim_region *regions[MAX_REGIONS];
static uint32_t nregions;
static uint64_t now_us, naccess;
static uint8_t level[MAX_LINES], latched[MAX_LINES], enabled[MAX_LINES], req_level[MAX_REQS];
static uint32_t storm_count[MAX_LINES];         /* deliveries since the level was low or the line was raised last
                                                 * 마지막으로 레벨이 낮았거나 라인을 올린 뒤부터 전달한 횟수다. */
static int running = -1;                        /* line that kw_sim_irq_next() returned last: its handler may be running
                                                 * kw_sim_irq_next()가 마지막으로 반환한 라인이다. 핸들러가 실행 중일 수 있다. */
uint32_t kw_sim_violations;
static char last[200];

static struct map { uint8_t *buf, *shadow; uint32_t len; int dir; int live, cpu; } maps[MAX_MAPS];     /* cpu: a part is synced for it
     * cpu를 위해 일부 구간을 동기화했다. */
static uint32_t next_map;
static const struct kw_sim_ram *rams;           /* what a device reaches; nrams 0: everything
                                                 * 장치가 접근할 수 있는 영역이다. nrams가 0이면 전체다. */
static uint32_t nrams;
static uintptr_t code_start, code_end;          /* what no device writes / 어떤 장치도 쓰지 않는 영역 */
static int any_ram;                             /* kw_sim_dma_any() / kw_sim_dma_any()용 */

static const struct kw_sim_region *ticking;     /* region whose tick() runs now: the only one that may master the bus
                                                 * 지금 tick()이 실행 중인 영역이다. 이 영역만 버스 마스터가 될 수 있다. */
static int mastering;                           /* a bus master access is in progress / 버스 마스터 접근이 진행 중이다. */

static void (*irq_poll)(void);
static uint64_t hook_at;
static void (*hook_fn)(void *arg);
static void *hook_arg;
static void (*watch_fn)(void *arg, uintptr_t addr, uint32_t width, uint32_t value, int is_write);
static void *watch_arg;
static struct { uintptr_t addr; uint32_t value; uint8_t width, is_write; } trace[TRACE_LEN];

static void violation(const char *what, uintptr_t a, uint32_t b)       /* mutex held / mutex를 잡은 상태다. */
{
    kw_sim_violations++;
    snprintf(last, sizeof last, "%s (0x%lx, %u) at access %llu, time %llu us", what, (unsigned long)a, b,
             (unsigned long long)naccess, (unsigned long long)now_us);
}

void kw_sim_violation(const char *what, uintptr_t a, uint32_t b)
{
    pthread_mutex_lock(&bus_mu);
    violation(what, a, b);
    pthread_mutex_unlock(&bus_mu);
}

const char *kw_sim_last_violation(void) { return last; }

/* "Interrupts may be pending now": the platform decides whether to take them. Without the mutex.
 * 인터럽트가 대기 중일 수 있음을 알린다. 처리 여부는 플랫폼이 정한다. mutex 없이 호출한다. */
static void poll_irqs(void)
{
    void (*poll)(void);

    pthread_mutex_lock(&bus_mu);
    poll = irq_poll;
    pthread_mutex_unlock(&bus_mu);
    if (poll != NULL)
        poll();
}

static uint64_t locked_u64(const uint64_t *p)
{
    uint64_t v;

    pthread_mutex_lock(&bus_mu);
    v = *p;
    pthread_mutex_unlock(&bus_mu);
    return v;
}

void kw_sim_bus_reset(void)
{
    uint32_t i;

    pthread_mutex_lock(&bus_mu);
    nregions = 0; now_us = 0; naccess = 0; kw_sim_violations = 0; next_map = 0; last[0] = 0;
    hook_at = 0; hook_fn = NULL; watch_fn = NULL; irq_poll = NULL;
    ticking = NULL; mastering = 0; running = -1;
    rams = NULL; nrams = 0; code_start = code_end = 0; any_ram = 0;
    memset(level, 0, sizeof level);
    memset(latched, 0, sizeof latched);
    memset(storm_count, 0, sizeof storm_count);
    memset(req_level, 0, sizeof req_level);
    memset(enabled, 0, sizeof enabled);
    memset(trace, 0, sizeof trace);
    for (i = 0; i < MAX_MAPS; i++) {
        free(maps[i].shadow);
        memset(&maps[i], 0, sizeof maps[i]);
    }
    pthread_mutex_unlock(&bus_mu);
}

int kw_sim_bus_map(const struct kw_sim_region *r)
{
    uint32_t i;
    int ret = KW_OK;

    if (r == NULL || r->ops == NULL || r->ops->read == NULL || r->ops->write == NULL || r->size == 0u)
        return KW_EINVAL;
    pthread_mutex_lock(&bus_mu);
    if (r->base + r->size > MAP_BASE && r->base < (uint64_t)MAP_BASE + (uint64_t)MAX_MAPS * MAP_SPAN)
        ret = KW_EEXIST;
    for (i = 0; i < nregions; i++)
        if (r->base < regions[i]->base + regions[i]->size && regions[i]->base < r->base + r->size)
            ret = KW_EEXIST;
    if (ret == KW_OK && nregions == MAX_REGIONS)
        ret = KW_ENOMEM;
    if (ret == KW_OK)
        regions[nregions++] = r;
    pthread_mutex_unlock(&bus_mu);
    return ret;
}

void kw_sim_bus_call(void (*fn)(void *arg), void *arg)
{
    pthread_mutex_lock(&bus_mu);
    fn(arg);
    pthread_mutex_unlock(&bus_mu);
    poll_irqs();
}

void kw_sim_bus_set_irq_poll(void (*poll)(void))
{
    pthread_mutex_lock(&bus_mu);
    irq_poll = poll;
    pthread_mutex_unlock(&bus_mu);
}

uint64_t kw_sim_access_count(void) { return locked_u64(&naccess); }

void kw_sim_at_access(uint64_t n, void (*fn)(void *arg), void *arg)
{
    pthread_mutex_lock(&bus_mu);
    hook_at = naccess + n;
    hook_fn = fn;
    hook_arg = arg;
    pthread_mutex_unlock(&bus_mu);
}

void kw_sim_watch(void (*fn)(void *arg, uintptr_t addr, uint32_t width, uint32_t value, int is_write), void *arg)
{
    pthread_mutex_lock(&bus_mu);
    watch_arg = arg;
    watch_fn = fn;
    pthread_mutex_unlock(&bus_mu);
}

void kw_sim_trace_dump(void)
{
    uint64_t i, first = naccess > TRACE_LEN ? naccess - TRACE_LEN : 0;

    for (i = first; i < naccess; i++)
        fprintf(stderr, "  access %llu: %s%u 0x%lx %s 0x%x\n", (unsigned long long)(i + 1),
                trace[i % TRACE_LEN].is_write ? "write" : "read", 8u * trace[i % TRACE_LEN].width,
                (unsigned long)trace[i % TRACE_LEN].addr, trace[i % TRACE_LEN].is_write ? "<-" : "->",
                trace[i % TRACE_LEN].value);
}

/* ---- register accesses -------------------------------------------------------
 * 레지스터 접근 */
static const struct kw_sim_region *route(uintptr_t addr, uint32_t width, const char *what)     /* mutex held
     * mutex를 잡은 상태다. */
{
    uint32_t i;

    if ((width != 1u && width != 2u && width != 4u) || (addr & (width - 1u)) != 0u) {
        violation("register access with a bad width or alignment", addr, width);
        return NULL;
    }
    for (i = 0; i < nregions; i++)
        if (addr >= regions[i]->base && addr - regions[i]->base + width <= regions[i]->size)
            return regions[i];
    violation(what, addr, width);
    return NULL;
}

/* After an access, without the mutex: the hooks, then pending interrupts.
 * 접근 후 mutex를 풀고 훅을 먼저 실행한 뒤 대기 중인 인터럽트를 처리한다. */
static void after_access(uintptr_t addr, uint32_t width, uint32_t value, int is_write, uint64_t n)
{
    void (*fn)(void *arg) = NULL;
    void (*watch)(void *arg, uintptr_t addr, uint32_t width, uint32_t value, int is_write);
    void *arg = NULL, *warg;

    pthread_mutex_lock(&bus_mu);
    watch = watch_fn;
    warg = watch_arg;
    if (hook_fn != NULL && n == hook_at) {
        fn = hook_fn;
        arg = hook_arg;
        hook_fn = NULL;
    }
    pthread_mutex_unlock(&bus_mu);
    if (watch != NULL)
        watch(warg, addr, width, value, is_write);
    if (fn != NULL)
        fn(arg);
    poll_irqs();
}

uint32_t kw_sim_bus_read(uintptr_t addr, uint32_t width)
{
    const struct kw_sim_region *r;
    uint32_t v;
    uint64_t n;

    pthread_mutex_lock(&bus_mu);
    r = route(addr, width, "read of an unmapped register address");
    v = r != NULL ? r->ops->read(r->model, (uint32_t)(addr - r->base), width) : 0xFFFFFFFFu;
    if (width < 4u)
        v &= (1u << (8u * width)) - 1u;
    n = ++naccess;
    trace[(n - 1u) % TRACE_LEN].addr = addr; trace[(n - 1u) % TRACE_LEN].value = v;
    trace[(n - 1u) % TRACE_LEN].width = (uint8_t)width; trace[(n - 1u) % TRACE_LEN].is_write = 0;
    pthread_mutex_unlock(&bus_mu);
    after_access(addr, width, v, 0, n);
    return v;
}

void kw_sim_bus_write(uintptr_t addr, uint32_t width, uint32_t value)
{
    const struct kw_sim_region *r;
    uint64_t n;

    pthread_mutex_lock(&bus_mu);
    r = route(addr, width, "write to an unmapped register address");
    if (r != NULL)
        r->ops->write(r->model, (uint32_t)(addr - r->base), width, value);
    n = ++naccess;
    trace[(n - 1u) % TRACE_LEN].addr = addr; trace[(n - 1u) % TRACE_LEN].value = value;
    trace[(n - 1u) % TRACE_LEN].width = (uint8_t)width; trace[(n - 1u) % TRACE_LEN].is_write = 1;
    pthread_mutex_unlock(&bus_mu);
    after_access(addr, width, value, 1, n);
}

/* ---- interrupt lines -----------------------------------------------------------
 * 인터럽트 라인 */
static void env_irq_set(void *host, uint32_t line, int lvl)     /* called by a model: mutex held
                                                                 * 모델이 mutex를 잡은 상태에서 호출한다. */
{
    (void)host;
    if (line >= MAX_LINES) {
        violation("model drives an interrupt line that does not exist", line, 0);
        return;
    }
    if (!lvl)
        storm_count[line] = 0;
    level[line] = (uint8_t)(lvl != 0);
}

int kw_sim_irq_level(uint32_t line)
{
    int v;

    pthread_mutex_lock(&bus_mu);
    v = line < MAX_LINES ? level[line] : 0;
    pthread_mutex_unlock(&bus_mu);
    return v;
}

void kw_sim_irq_raise(uint32_t line)
{
    pthread_mutex_lock(&bus_mu);
    if (line < MAX_LINES) {
        latched[line] = 1;
        storm_count[line] = 0;      /* a new cause: its delivery is not one more of the old one
                                     * 새 원인에 대한 전달이다. 이전 원인의 추가 전달로 세지 않는다. */
    } else {
        violation("kw_sim_irq_raise: no such interrupt line", line, 0);
    }
    pthread_mutex_unlock(&bus_mu);
}

int kw_sim_irq_next(void)
{
    uint32_t line;
    int found = -1;

    pthread_mutex_lock(&bus_mu);
    for (line = 0; line < MAX_LINES && found < 0; line++) {
        if (!enabled[line] || !(level[line] || latched[line]))
            continue;
        latched[line] = 0;
        if (storm_count[line] < STORM_LIMIT) {
            storm_count[line]++;
            found = (int)line;
        } else {                    /* shut this line; the ones behind it still get their turn
                                     * 이 라인을 끈다. 뒤의 라인은 여전히 차례가 온다. */
            violation("interrupt storm: the handler does not clear the cause of the interrupt, line", line, 0);
            enabled[line] = 0;
            storm_count[line] = 0;
        }
    }
    running = found;                /* the handler of the line returned before this one has ended
                                     * 직전 호출에서 반환한 라인의 핸들러가 끝났다. */
    pthread_mutex_unlock(&bus_mu);
    return found;
}

/* The architecture functions of kw/drv_arch.h: here the bus is the interrupt controller and the timer.
 * kw/drv_arch.h의 아키텍처 함수다. 여기서는 버스가 인터럽트 컨트롤러와 타이머 역할을 한다. */
int kw_arch_irq_enable(uint32_t line, uint32_t prio)
{
    (void)prio;
    if (line >= MAX_LINES)
        return KW_EINVAL;
    pthread_mutex_lock(&bus_mu);
    enabled[line] = 1;
    pthread_mutex_unlock(&bus_mu);
    poll_irqs();                    /* the line may be pending already / 라인이 이미 대기 중일 수 있다. */
    return KW_OK;
}

void kw_arch_irq_disable(uint32_t line)
{
    pthread_mutex_lock(&bus_mu);
    if (line < MAX_LINES)
        enabled[line] = 0;
    pthread_mutex_unlock(&bus_mu);
}

void kw_arch_irq_pend(uint32_t line)
{
    if (line >= MAX_LINES)
        return;
    kw_sim_irq_raise(line);
    poll_irqs();
}

/* The platform calls kw_sim_irq_next() again when a handler has returned: until then it may be running.
 * 핸들러가 반환하면 플랫폼이 kw_sim_irq_next()를 다시 호출한다. 그전까지는 핸들러가 실행 중일 수 있다. */
void kw_arch_irq_sync(uint32_t line)
{
    int busy;

    do {
        pthread_mutex_lock(&bus_mu);
        busy = running >= 0 && (uint32_t)running == line;
        pthread_mutex_unlock(&bus_mu);
        if (busy)
            sched_yield();
    } while (busy);
}

/* ---- virtual time ----------------------------------------------------------------
 * 가상 시간 */
static uint64_t env_now(void *host) { (void)host; return now_us; }      /* called by a model: mutex held
     * 모델이 mutex를 잡은 상태에서 호출한다. */

uint64_t kw_sim_time_us(void) { return locked_u64(&now_us); }

void kw_sim_time_advance(uint32_t us)
{
    uint32_t i;

    pthread_mutex_lock(&bus_mu);
    now_us += us;
    for (i = 0; i < nregions; i++)
        if (regions[i]->ops->tick != NULL) {
            ticking = regions[i];
            regions[i]->ops->tick(regions[i]->model);
            ticking = NULL;
        }
    pthread_mutex_unlock(&bus_mu);
    poll_irqs();
}

void kw_arch_busy_wait(uint32_t us) { kw_sim_time_advance(us); }

/* ---- DMA: 32-bit bus addresses for host buffers, with shadow copies ----------------
 * DMA는 호스트 버퍼에 32비트 버스 주소와 섀도 사본을 쓴다. */
uint32_t kw_sim_dma_live(void)
{
    uint32_t i, n = 0;

    for (i = 0; i < MAX_MAPS; i++)
        n += (uint32_t)maps[i].live;
    return n;
}

void kw_sim_dma_ram(const struct kw_sim_ram *rows, uint32_t n)
{
    pthread_mutex_lock(&bus_mu);
    rams = rows; nrams = n;
    pthread_mutex_unlock(&bus_mu);
}

void kw_sim_dma_code(const void *start, const void *end)
{
    pthread_mutex_lock(&bus_mu);
    code_start = (uintptr_t)start; code_end = (uintptr_t)end;
    pthread_mutex_unlock(&bus_mu);
}

void kw_sim_dma_any(int on)
{
    pthread_mutex_lock(&bus_mu);
    any_ram = on;
    pthread_mutex_unlock(&bus_mu);
}

/* The rule of drivers/core/kw_dma_map.c for host memory. Mutex held.
 * 호스트 메모리에 drivers/core/kw_dma_map.c 규칙을 적용한다. mutex를 잡은 상태다. */
static int ram_ok(const void *buf, uint32_t len, enum kw_dma_dir dir)
{
    uintptr_t at = (uintptr_t)buf;
    uint32_t i;

    if (!kw_span_mem(buf, len) || len == 0u)
        return 0;
    if (KW_CFG_STORAGE_GUARD_BUF && (dir & KW_DMA_FROM_DEVICE) && at < code_end && at + (len - 1u) >= code_start)
        return 0;
    for (i = 0; i < nrams; i++)
        if (at >= rams[i].base && at - rams[i].base <= rams[i].size && len <= rams[i].size - (at - rams[i].base))
            return 1;
    return nrams == 0u;
}

int kw_dma_map(const void *buf, uint32_t len, enum kw_dma_dir dir, uint32_t *bus)
{
    uint8_t *p = (uint8_t *)(uintptr_t)buf;     /* written only if the device may write it / 장치가 쓸 수 있을 때만 기록한다. */
    struct map *m;
    uint32_t i;
    int r = KW_OK;

    kw_barrier();
    kw_arch_mb();
    if ((((uintptr_t)buf | len) & (KW_DMA_ALIGN - 1u)) != 0u || len == 0u)
        return KW_EINVAL;           /* an ordinary answer, not a violation: the driver uses its bounce buffer
                                     * 정상적인 응답이며 규칙 위반이 아니다. 드라이버가 바운스 버퍼를 쓴다. */
    pthread_mutex_lock(&bus_mu);
    if (buf != NULL && !ram_ok(buf, len, dir) && ((KW_GUARD_MUT) >> KW_GUARD_DMA_M2 & 1u) == 0u) {      /* the same
         * 위와 같다. */
        pthread_mutex_unlock(&bus_mu);
        return KW_EINVAL;
    }
    m = &maps[next_map % MAX_MAPS];
    if (buf == NULL || len > MAP_SPAN - 4096u || dir < KW_DMA_TO_DEVICE || dir > KW_DMA_BIDIRECTIONAL) {
        violation("kw_dma_map: bad argument", (uintptr_t)buf, len);
        r = KW_EINVAL;
    }
    for (i = 0; i < MAX_MAPS && r == KW_OK; i++)
        if (maps[i].live && p < maps[i].buf + maps[i].len && maps[i].buf < p + len) {
            violation("kw_dma_map: the buffer overlaps a buffer that is still mapped", (uintptr_t)buf, len);
            r = KW_EINVAL;
        }
    for (i = 0; i < MAX_MAPS && r == KW_OK && m->live; i++)     /* memory that a driver keeps mapped keeps its window
                                                                 * 드라이버가 매핑을 유지하는 메모리는 주소 구간도 유지한다. */
        m = &maps[++next_map % MAX_MAPS];
    if (r == KW_OK && m->live)
        r = KW_ENOMEM;              /* 16 live mappings: a leak in the driver, or a test that needs a larger table
                                     * 유효한 매핑이 16개다. 드라이버에 누수가 있거나 테스트에 더 큰 테이블이 필요하다. */
    if (r == KW_OK) {
        m->buf = p; m->len = len; m->dir = (int)dir; m->live = 1; m->cpu = 0;
        m->shadow = malloc(len);
        if (m->shadow == NULL)
            abort();
        memcpy(m->shadow, p, len);              /* the device sees the content at map time
                                                 * 장치에는 매핑 시점의 내용이 보인다. */
        if (dir != KW_DMA_TO_DEVICE)
            memset(p, 0xDD, len);               /* the CPU must not look before unmap: it would see this
                                                 * 매핑을 해제하기 전에 CPU가 읽으면 이 값이 보이므로 읽으면 안 된다. */
        *bus = MAP_BASE + (next_map % MAX_MAPS) * MAP_SPAN + (uint32_t)((uintptr_t)buf & 0xFFFu);
        next_map++;                             /* windows are used in turn: a stale address stays invalid for long
                                                 * 주소 구간을 번갈아 써서 오래된 주소가 오래도록 무효 상태를 유지하게 한다. */
    }
    pthread_mutex_unlock(&bus_mu);
    return r;
}

static struct map *find(uint32_t bus, uint32_t len, uint32_t *off)      /* mutex held / mutex를 잡은 상태다. */
{
    struct map *m;
    uint32_t o;

    if (bus < MAP_BASE || (bus - MAP_BASE) / MAP_SPAN >= MAX_MAPS)
        return NULL;
    m = &maps[(bus - MAP_BASE) / MAP_SPAN];
    o = ((bus - MAP_BASE) % MAP_SPAN) - (uint32_t)((uintptr_t)m->buf & 0xFFFu);
    if (!m->live || o > m->len || len > m->len - o)
        return NULL;
    *off = o;
    return m;
}

int kw_dma_ram_ok(uint32_t bus, uint32_t len, enum kw_dma_dir dir)
{
    struct map *m;
    uint32_t off = 0;
    int ok;

    pthread_mutex_lock(&bus_mu);
    m = find(bus, len, &off);
    ok = any_ram || (m != NULL && (m->dir & (int)dir) == (int)dir && ram_ok(m->buf + off, len, dir));
    pthread_mutex_unlock(&bus_mu);
    return ok;
}

void kw_dma_unmap(const void *buf, uint32_t len, enum kw_dma_dir dir, uint32_t bus)
{
    struct map *m;
    uint32_t off = 0;

    pthread_mutex_lock(&bus_mu);
    m = find(bus, 0, &off);
    if (m == NULL || m->buf != buf || m->len != len || m->dir != (int)dir || off != 0u) {
        violation("kw_dma_unmap does not match a live mapping, bus address", bus, len);
    } else {
        if (dir != KW_DMA_TO_DEVICE)
            memcpy(m->buf, m->shadow, len);     /* now the CPU sees what the device wrote
                                                 * 이제 CPU가 장치에서 쓴 내용을 볼 수 있다. */
        free(m->shadow);
        m->shadow = NULL;
        m->live = 0;
    }
    pthread_mutex_unlock(&bus_mu);
    kw_arch_mb();
    kw_barrier();
}

/* Part of a buffer that stays mapped changes hands. What the CPU has written into a buffer that only the device reads must lie
 * between the two calls: on hardware the device may have read a mixture.
 * 계속 매핑된 버퍼의 일부에 대한 소유권을 넘긴다. 장치가 읽기만 하는 버퍼에 CPU가 쓰는 작업은 두 호출 사이에 이뤄져야 한다.
 * 실제 하드웨어에서는 장치가 이전 값과 새 값이 섞인 데이터를 읽을 수 있다. */
static void sync_part(uint32_t bus, uint32_t len, enum kw_dma_dir dir, int to_device)
{
    struct map *m;
    uint32_t off = 0;

    pthread_mutex_lock(&bus_mu);
    m = find(bus, len, &off);
    if (m == NULL || len == 0u || ((off | len) & (KW_DMA_ALIGN - 1u)) != 0u || m->dir != (int)dir) {
        violation("kw_dma_sync: not an aligned part of a live mapping, or another direction, bus address", bus, len);
    } else {
        if (dir == KW_DMA_TO_DEVICE && !m->cpu && memcmp(m->shadow + off, m->buf + off, len) != 0)
            violation("the CPU has written into a mapped buffer without kw_dma_sync_for_cpu(), bus address", bus, len);
        m->cpu = !to_device;
        if (!to_device && (dir & KW_DMA_FROM_DEVICE))
            memcpy(m->buf + off, m->shadow + off, len);
        if (to_device && (dir & KW_DMA_TO_DEVICE))
            memcpy(m->shadow + off, m->buf + off, len);
        if (to_device && (dir & KW_DMA_FROM_DEVICE))
            memset(m->buf + off, 0xDD, len);
    }
    pthread_mutex_unlock(&bus_mu);
}

void kw_dma_sync_for_device(uint32_t bus, uint32_t len, enum kw_dma_dir dir)
{
    kw_barrier();
    kw_arch_mb();
    sync_part(bus, len, dir, 1);
}

void kw_dma_sync_for_cpu(uint32_t bus, uint32_t len, enum kw_dma_dir dir)
{
    sync_part(bus, len, dir, 0);
    kw_arch_mb();
    kw_barrier();
}

static int env_mem_read(void *host, uint32_t bus, void *buf, uint32_t len)      /* called by a model: mutex held
     * 모델이 mutex를 잡은 상태에서 호출한다. */
{
    uint32_t off = 0;
    struct map *m = find(bus, len, &off);

    (void)host;
    if (mastering) {
        violation("a model reached by a bus master must not master the bus itself, bus address", bus, len);
        return -1;
    }
    if (m == NULL || !(m->dir & KW_DMA_TO_DEVICE)) {
        violation("device reads memory that is not mapped for it (KW_DMA_TO_DEVICE), bus address", bus, len);
        return -1;
    }
    memcpy(buf, m->shadow + off, len);
    return 0;
}

static int env_mem_write(void *host, uint32_t bus, const void *buf, uint32_t len)
{
    uint32_t off = 0;
    struct map *m = find(bus, len, &off);

    (void)host;
    if (mastering) {
        violation("a model reached by a bus master must not master the bus itself, bus address", bus, len);
        return -1;
    }
    if (m == NULL || !(m->dir & KW_DMA_FROM_DEVICE)) {
        violation("device writes memory that is not mapped for it (KW_DMA_FROM_DEVICE), bus address", bus, len);
        return -1;
    }
    memcpy(m->shadow + off, buf, len);
    return 0;
}

static void env_violation(void *host, const char *what, uint32_t a, uint32_t b)
{
    (void)host;
    violation(what, a, b);
}

/* ---- bus masters (called by a model: mutex held) ---------------------------------------
 * 버스 마스터용이다. 모델이 mutex를 잡은 상태에서 호출한다. */
static int master_access(uint32_t addr, uint32_t width, uint32_t *value, int is_write)
{
    const struct kw_sim_region *r;
    uint8_t b[4] = { 0, 0, 0, 0 };
    uint32_t i;

    if (!is_write)
        *value = 0;
    if (ticking == NULL || mastering) {
        violation(mastering ? "a model reached by a bus master must not master the bus itself, bus address"
                            : "bus master access outside tick(), bus address", addr, width);
        return KW_EINVAL;
    }
    if (addr >= MAP_BASE && addr - MAP_BASE < (uint32_t)(MAX_MAPS * MAP_SPAN)) {
        if ((width != 1u && width != 2u && width != 4u) || (addr & (width - 1u)) != 0u) {
            violation("bus master access with a bad width or alignment", addr, width);
            return KW_EINVAL;
        }
        for (i = 0; is_write && i < width; i++)
            b[i] = (uint8_t)(*value >> (8u * i));
        if ((is_write ? env_mem_write(NULL, addr, b, width) : env_mem_read(NULL, addr, b, width)) < 0)
            return KW_EINVAL;
        for (i = 0; !is_write && i < width; i++)
            *value |= (uint32_t)b[i] << (8u * i);
        return KW_OK;
    }
    r = route(addr, width, "bus master access to an unmapped address");
    if (r == NULL)
        return KW_EINVAL;
    if (r == ticking) {
        violation("bus master access to a register of the master itself, bus address", addr, width);
        return KW_EINVAL;
    }
    mastering = 1;
    if (is_write)
        r->ops->write(r->model, (uint32_t)(addr - r->base), width, *value);
    else
        *value = r->ops->read(r->model, (uint32_t)(addr - r->base), width) & (width >= 4u ? 0xFFFFFFFFu : (1u << (8u * width)) - 1u);
    mastering = 0;
    return KW_OK;
}

int kw_sim_bus_master_read(void *env, uint32_t addr, uint32_t width, uint32_t *value)
{
    (void)env;
    return master_access(addr, width, value, 0);
}

int kw_sim_bus_master_write(void *env, uint32_t addr, uint32_t width, uint32_t value)
{
    (void)env;
    return master_access(addr, width, &value, 1);
}

void kw_sim_req_set(void *env, uint32_t req, int lvl)
{
    (void)env;
    if (req < MAX_REQS)
        req_level[req] = (uint8_t)(lvl != 0);
    else
        violation("model drives a request line that does not exist", req, 0);
}

int kw_sim_req_get(void *env, uint32_t req)
{
    (void)env;
    if (req < MAX_REQS)
        return req_level[req];
    violation("model reads a request line that does not exist", req, 0);
    return 0;
}

const struct kw_sim_env kw_sim_host_env = {
    NULL, env_now, env_irq_set, env_mem_read, env_mem_write, env_violation,
    kw_sim_bus_master_read, kw_sim_bus_master_write, kw_sim_req_set, kw_sim_req_get
};
