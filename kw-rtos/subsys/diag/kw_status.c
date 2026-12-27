/* The command status: what kernel, driver core, boot information, crash ledger, supervision and memory know now, as machine
 * lines. Raw numbers only: loads and names are the work of the program that reads them (scripts/kwcli/status.py).
 *
 *   $KV                 kw_diag_cmd_version()
 *   $KS,up              tick (low 32 bits), cores online, faults, abnormal starts in a row, crash record (0 none, 1 new,
 *                       2 saved), its age, recovery level
 *   $KS,boot            rom, medium << 24 | reset << 16 | cores << 8 | flags, bl1_slot << 24 | bl1_how << 16 | fw_slot << 8 |
 *                       fw_how, reject codes (slot 1 in the bits 31:24 .. slot 4 in 7:0), bl1_version, and with KW_CFG_UPDATE
 *                       the board id of the device; only with a valid information block
 *   $KS,core            number, online, switches, ready, idle ticks
 *   $KS,thr             object, state << 16 | prio << 8 | core, stack size, stack never used, switches, run ticks, "name"
 *   $KS,dev             index in kw_devices[], object, state, last error
 *   $KS,sup             id, period, left, "name"
 *   $KS,mem             kind (KW_DIAG_MEM_*), object, size, free or used now, least free or most used
 *   $KN                 index of the first, then up to 8 counters; a line of zeros is left out
 *   $KS,end             number of the $KS and $KN lines between the first and this one
 *
 * Every line is read and sent for itself, so the sample is not one moment; a stack of about 300 bytes is needed.
 * status 명령은 커널, 드라이버 코어, 부팅 정보, 비정상 종료 이력, 감시, 메모리의 현재 상태를 기계가 읽는 행으로 출력한다.
 * 숫자는 원값 그대로이며 부하 계산과 이름 변환은 읽는 프로그램(scripts/kwcli/status.py)이 맡는다. $KV는
 * kw_diag_cmd_version()의 출력이다. $KS,up은 tick(하위 32비트), 온라인 코어, 결함, 연속 비정상 시작 횟수, 비정상 종료 기록(0
 * 없음, 1 새 기록, 2 저장됨), 기록이 얼마나 오래됐는지, 복구 단계 순이다. $KS,boot는 유효한 정보 블록이 있을 때만 출력한다.
 * rom, medium << 24 | reset << 16 | cores << 8 | flags, bl1_slot << 24 | bl1_how << 16 | fw_slot << 8 | fw_how, 거부 코드(slot
 * 1은 비트 31:24부터 slot 4는 7:0까지), bl1_version 순이며 KW_CFG_UPDATE를 켜면 장치의 보드 ID도 붙는다. $KS,core는 번호,
 * 온라인 여부, 전환 수, 준비 수, 유휴 tick이다. $KS,thr은 객체, state << 16 | prio << 8 | core, 스택 크기, 한 번도 쓰지 않은
 * 스택 크기, 전환 수, 실행 tick, "name"이다. $KS,dev는 kw_devices[] 인덱스, 객체, 상태, 마지막 오류다. $KS,sup는 id, period,
 * left, "name"이다. $KS,mem은 종류(KW_DIAG_MEM_*), 객체, 크기, 현재 여유량이나 사용량, 최소 여유량이나 최대 사용량이다. $KN은
 * 첫 인덱스와 최대 8개 카운터이며 모두 0인 행은 생략한다. $KS,end는 첫 행과 이 행 사이에 있는 $KS와 $KN 행의 개수다. 각 행을
 * 따로 읽어 보내므로 표본 전체가 같은 시점의 값은 아니다. 스택이 약 300바이트 필요하다. */
#include "diag.h"
#ifdef KW_DT_NUM_IRQS                   /* a set without a devicetree has no devices and no such file
                                         * devicetree가 없는 구성에는 장치도 해당 파일도 없다 */
#include "devicetree_generated.h"
#endif
#include <kw/boot.h>
#include <kw/counters.h>
#include <kw/crash.h>
#include <kw/device.h>
#include <kw/kw_fault.h>
#include <kw/mline.h>
#include <kw/recovery.h>
#include <kw/update.h>
#if KW_CFG_MODULES
#include <kw/kw_module.h>
#endif

struct sample {
    kw_shell_t *sh;
    uint32_t lines;                     /* sent so far, "up" included / "up"을 포함해 지금까지 보낸 행 수 */
};

/* One line: the word (NULL: a line of type N), n numbers, and a string unless name is NULL.
 * 한 행에 단어(NULL이면 N 형식 행), 숫자 n개와 문자열을 담는다. name이 NULL이면 문자열은 생략한다. */
static void send(struct sample *s, const char *word, const uint32_t *v, uint32_t n, const char *name)
{
    struct kw_mline m;
    uint32_t i;

    kw_mline_begin(&m, word != NULL ? 'S' : 'N');
    if (word != NULL)
        kw_mline_word(&m, word);
    for (i = 0; i < n; i++)
        kw_mline_hex(&m, v[i]);
    if (name != NULL)
        kw_mline_str(&m, name, KW_THREAD_NAME_LEN);
    kw_shell_write(s->sh, m.buf, kw_mline_end(&m));
    s->lines++;
}

static void send_up(struct sample *s)
{
    uint32_t v[7] = { (uint32_t)kw_tick_get(), 0, kw_fault_count, kw_crash_resets(), 0, 0, kw_recovery_level() };
    uint32_t mask, size;
    const struct kw_crash_head *head = kw_crash_get(&size);

    for (mask = kw_cores_online(); mask != 0u; mask &= mask - 1u)
        v[1]++;
    if (head != NULL) {                 /* `size` ends with the magic; the ledger is the word behind it
                                         * `size`는 매직 값까지 포함하며 바로 다음 워드가 이력이다 */
        const struct kw_crash_tail *tail = (const struct kw_crash_tail *)((uintptr_t)head + size + 4u - sizeof(*tail));

        v[4] = tail->magic == KW_CRASH_SAVED ? 2u : 1u;
        v[5] = (tail->ledger >> 16) & 0x7Fu;
    }
    send(s, "up", v, 7, NULL);
}

static void send_boot(struct sample *s)
{
    const struct kw_boot_info *b = kw_boot_info();
    uint32_t v[6], n = 5;

    if (b == NULL)
        return;
    v[0] = b->rom;
    v[1] = (uint32_t)b->medium << 24 | (uint32_t)b->reset << 16 | (uint32_t)b->cores << 8 | b->flags;
    v[2] = (uint32_t)b->bl1_slot << 24 | (uint32_t)b->bl1_how << 16 | (uint32_t)b->fw_slot << 8 | b->fw_how;
    v[3] = (uint32_t)b->reject[0] << 24 | (uint32_t)b->reject[1] << 16 | (uint32_t)b->reject[2] << 8 | b->reject[3];
    v[4] = b->bl1_version;
#if KW_CFG_UPDATE
    v[n++] = kw_board_boot_id();        /* what the updater compares; the image itself may be built for a sister board
                                         * 업데이트 코드가 대조하는 값이다. 이미지 자체는 비슷한 다른 보드용으로 빌드됐을 수
                                         * 있다. */
#endif
    send(s, "boot", v, n, NULL);
}

static void send_cores(struct sample *s)
{
    kw_core_info_t c;
    uint32_t i;

    for (i = 0; i < KW_CFG_NUM_CORES; i++) {
        (void)kw_core_get_info(i, &c);
        send(s, "core", (const uint32_t[]){ i, c.online, c.switches, c.ready, (uint32_t)c.idle_ticks }, 5, NULL);
    }
}

static void send_threads(struct sample *s)
{
    kw_thread_info_t t;
    uint32_t i;

    for (i = 0; kw_thread_info_nth(i, &t) == KW_OK; i++)
        send(s, "thr", (const uint32_t[]){ (uint32_t)(uintptr_t)t.thread, (uint32_t)t.state << 16 | (uint32_t)t.prio << 8 | t.cpu,
             t.stack_size, t.stack_unused, t.switches, (uint32_t)t.run_ticks }, 6, t.name);
}

static void send_devices(struct sample *s)
{
#if KW_CFG_DRIVER_MODEL && defined(KW_DT_NUM_IRQS) && KW_DT_NUM_DEVICES > 0
    uint32_t i;

    for (i = 0; i < KW_DT_NUM_DEVICES; i++) {
        const struct kw_device *dev = kw_devices[i];

        send(s, "dev", (const uint32_t[]){ i, (uint32_t)(uintptr_t)dev, kw_dev_state(dev), (uint32_t)kw_dev_error(dev) }, 4, NULL);
    }
#else
    (void)s;
#endif
}

static void send_clients(struct sample *s)
{
#if KW_CFG_SUPERVISE
    uint32_t i, period, left;
    const char *name;

    for (i = 0; i < KW_CFG_SUP_CLIENTS; i++) {
        name = kw_diag_sup_client(i, &period, &left);
        if (name != NULL)
            send(s, "sup", (const uint32_t[]){ i, period, left }, 3, name);
    }
#else
    (void)s;
#endif
}

#if KW_CFG_MEM_STATS
static struct kw_diag_mark *marks;      /* the newest first; an entry never changes and never goes
                                         * 최신 항목부터 처리한다. 항목은 변경되거나 사라지지 않는다. */
static kw_spinlock_t marks_lock;

static void watch(struct kw_diag_mark *mark, uint32_t kind, void *object)
{
    uint32_t key = kw_spin_lock(&marks_lock);
    const struct kw_diag_mark *p;

    for (p = marks; p != NULL && p != mark; p = p->next) { }
    if (p == NULL) {                    /* twice would make the list a ring / 두 번 넣으면 목록이 원형이 된다 */
        mark->kind = kind;
        mark->object = object;
        mark->next = marks;
        marks = mark;
    }
    kw_spin_unlock(&marks_lock, key);
}

void kw_diag_watch_heap(struct kw_diag_mark *mark, struct kw_heap *heap) { watch(mark, KW_DIAG_MEM_HEAP, heap); }
void kw_diag_watch_queue(struct kw_diag_mark *mark, struct kw_msgq *queue) { watch(mark, KW_DIAG_MEM_QUEUE, queue); }

static void send_heap(struct sample *s, uint32_t kind, kw_heap_t *heap)
{
    struct kw_heap_info h;

    if (heap != NULL && kw_heap_marks(heap, &h) == KW_OK)       /* else it has no memory yet / 아니면 아직 메모리가 없다 */
        send(s, "mem", (const uint32_t[]){ kind, (uint32_t)(uintptr_t)heap, h.size, h.free_bytes, h.least_free }, 5, NULL);
}

static void send_memory(struct sample *s)
{
    const struct kw_diag_mark *p;
    uint32_t key;

#if KW_CFG_SYS_HEAP
    send_heap(s, KW_DIAG_MEM_HEAP, &kw_sys_heap);
#endif
#if KW_CFG_MODULES
    send_heap(s, KW_DIAG_MEM_MODULES, kw_mod_arena());
#endif
    key = kw_spin_lock(&marks_lock);
    p = marks;
    kw_spin_unlock(&marks_lock, key);
    for (; p != NULL; p = p->next) {
        if (p->kind == KW_DIAG_MEM_HEAP) {
            send_heap(s, KW_DIAG_MEM_HEAP, p->object);
        } else {
            kw_msgq_t *q = p->object;

            send(s, "mem", (const uint32_t[]){ KW_DIAG_MEM_QUEUE, (uint32_t)(uintptr_t)q, q->cap, kw_msgq_count(q), q->most }, 5, NULL);
        }
    }
}
#else
static void send_memory(struct sample *s) { (void)s; }
#endif

static void send_counters(struct sample *s)
{
#if KW_CFG_COUNTERS
    uint32_t total = (uint32_t)((uintptr_t)__kw_cnt_end - (uintptr_t)__kw_cnt_start) / 4u, first, i, n, any, v[9];

    for (first = 0; first < total; first += 8u) {
        v[0] = first;
        n = total - first < 8u ? total - first : 8u;
        for (any = i = 0; i < n; i++)
            any |= v[i + 1u] = *(volatile const uint32_t *)&__kw_cnt_start[first + i];
        if (any != 0u)
            send(s, NULL, v, n + 1u, NULL);
    }
#else
    (void)s;
#endif
}

int kw_diag_cmd_status(kw_shell_t *sh, int argc, char **argv)
{
    struct sample s = { sh, 0 };
    uint32_t between;

    (void)kw_diag_cmd_version(sh, argc, argv);
    send_up(&s);
    send_boot(&s);
    send_cores(&s);
    send_threads(&s);
    send_devices(&s);
    send_clients(&s);
    send_memory(&s);
    send_counters(&s);
    between = s.lines - 1u;
    send(&s, "end", &between, 1, NULL);
    return KW_OK;
}
