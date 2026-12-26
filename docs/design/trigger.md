# kw_trig: 프레임 동기 작업 실행 (확정 설계, 구현 전)

상태: 2026-12-25 확정본. **코드, 빌드, 실험은 아직 없다.** 크기와 시간은 모두 추정이고 "(추정)"으로 표시한다.
이 문서가 12/25 초안(슬롯 바퀴)을 대신한다. 주인 결정은 15절에, 아직 열린 것은 14절에 있다.

헤더에서 직접 확인한 것 (`kw-rtos/include/kw`, 12/25):

| 초안이 가정한 것 | 실제 | 이 문서의 처리 |
|---|---|---|
| `KW_ELATE` | 없다. `kw_err.h`는 -18(`KW_ERANGE`)까지 쓴다 | 새 코드 `KW_ELATE` = -19. 번호는 `kw_err.h` 주인(dt-driver-model)이 준다 |
| `KW_EALREADY` | 없다 | 쓰지 않는다. `kw_trig_cancel()`은 0/1/2를 돌려준다 |
| `KW_ERANGE` = 범위 밖 | 있지만 뜻이 다르다 ("요청 그대로는 안 되고 가장 가까운 값을 돌려줌") | 쓰지 않는다. 너무 먼 프레임은 `KW_EINVAL` |
| `KW_FOREVER` | 있다 (`0xFFFFFFFFu`, 틱 단위 `uint32_t` 타임아웃) | 그대로 |
| `kw_work_submit()` | 1 = 넣음, 0 = 이미 대기 중. any | 그대로 |
| `kw_thread_notify(t, bits)` | `KW_OK`/`KW_EINVAL`, any. **비트 31은 드라이버 몫** | NOTIFY 작업의 `bits`에 비트 31이 있으면 `KW_EINVAL` |
| `kw_sem_give()` | 최대치면 `KW_EAGAIN`. any | 실패는 `on_miss(WAKE)` |
| 모듈 주소 판정 | `kw_mod_base(addr)`: any, 모듈 밖이면 NULL | 그대로 쓴다 |
| unload 때 기다렸다가 STUCK | `kw_module.c`의 `purge_range()`가 틱마다 purge를 되풀이하고, 살아 있으면 STUCK으로 둔다 | `kw_trig_purge_range()`는 기다리지 않고 `kw_work_purge_range()`처럼 -1을 돌려준다 (10절) |
| `kw_arch_irq_pend(line)` | any. RISC-V에서는 효과 없음. 다중 코어 Arm에서는 마스크를 잡고 다른 코어면 IPI로 넘긴다 | soft 방식 1에 쓴다. 인터럽트 코어에서는 NVIC 쓰기 한 번 |
| 커널이 못 막는 ISR이 `kw_arch_irq_pend()`로 넘김 | `kw_arch.h` 규칙 3: 그런 핸들러는 `kw_` 함수를 하나도 부를 수 없다 | 초안의 그 문장은 철회. 14절 O5 |
| `kw_arch_irq_enable()` | 다중 코어 Arm에서 IPI보다 덜 급한 단계는 `KW_EINVAL` | soft 라인의 단계 규칙을 바꿨다 (5절) |
| `KW_CFG_ASSERT` | 없다 (`KW_CFG_LOCK_DEBUG`만 있다) | 겹친 fire는 실행 중 검사로 막는다 |
| `kw_arch_cycles_local()` | 있다. 포트에 따라 상수 0 | 그대로 |

## 1. 한 줄 요약
트리거(`kw_trig_t`)는 프레임 번호를 세는 물건이다. 소스의 ISR이 `kw_trig_fire()`를 부르면 프레임 번호가 1 늘고,
그 프레임에 걸린 일이 정해진 순서로 실행된다. 일은 두 군데에서 온다.

| 종류 | 누가 | 저장 | 바뀌는 때 |
|---|---|---|---|
| 상시 목록 `kw_trig_set_t` | 애플리케이션 (시나리오마다 1개) | 항목은 `const` 배열 (flash 가능) | 통째로 교체, 프레임 경계에서만 |
| 예약 작업 `kw_trig_job_t` | 스레드, ISR, 드라이버, 모듈 | 호출자 소유 구조체 | 아무 때나, 프레임 번호를 지정해 올리고 취소 |

- **예약은 트리거마다 줄 하나다.** 절대 프레임 번호 순서로 정렬된 이중 연결 리스트이고, 같은 프레임 안은 올린 순서(FIFO)다.
  슬롯 배열은 없다. 비어 있는 프레임은 메모리도 시간도 쓰지 않는다.
- **기준 주사율 240 Hz** (프레임 약 4.17 ms). 예약 한도는 `KW_CFG_TRIG_HORIZON` = 2400프레임(10초) 앞까지.
- 일회성과 반복(매 프레임, k 프레임마다, n번, 취소할 때까지)은 `period`와 `count` 두 필드의 차이일 뿐이다.
  "붙임(attach)"은 주기 1, 횟수 무한인 예약이다.
- 프레임 수는 시간이 아니다. 주사율이 바뀌거나 vsync가 멈추면 걸리는 시간이 달라진다. 정확한 시간은 타이머로 건다.
- 동적 할당이 없다. 커널이 가진 저장 공간은 `kw_trig_t` 안의 고정 필드뿐이다.

## 2. 프레임 하나의 실행 순서
`kw_trig_fire(t)` (소스의 ISR, 인터럽트 코어 `KW_CFG_IRQ_CORE`):
1. **닫기** (락 한 번). `seq++` (새 값 N). 줄 머리에서 `due == N`인 작업을 떼어, ISR 단계 몫은 실행 줄에,
   SOFT는 soft 줄 꼬리에 잇는다. 걷는 길이는 이 프레임의 작업 수, 즉 `max_hard + max_soft` 이하다. 예약된 교체가 있으면 목록을 굳힌다 (6절).
   이 순간이 프레임 N의 마감이다. 이 락을 먼저 잡은 올림은 N에 들어가고, 나중에 잡은 올림은 `KW_ELATE`다.
2. **ISR 단계** (락 밖에서 함수 호출). 순서: `KW_TRIG_F_FIRST` 작업 → 상시 목록의 앞 `n_hard`개(배열 순서) → 나머지 작업(FIFO).
   ISR 단계 몫은 모드 ISR, NOTIFY, SEM, WORK다. 깨우기와 work 넣기도 여기서 한다 (주인 결정). 각각 O(1).
3. ISR 단계 끝 (락 한 번): soft 일이 남았으면 `kw_arch_irq_pend(soft 라인)`, 없으면 `done = N`. ISR에서 돌아간다.
4. **soft 단계** (5절): `F_FIRST` SOFT 작업 → 상시 목록의 뒤 `n_soft`개 → 나머지 SOFT 작업. 프레임의 soft 일이 다 끝나면 `done = N`.
5. 스레드: 우선순위대로. ISR 단계에서 깨운 스레드와 작업 큐 스레드가 돈다.

- 상시 목록은 작성자가 순서를 정한다: 앞 `n_hard`개가 ISR 단계, 뒤 `n_soft`개가 soft 단계다. 커널은 배열을 훑어 모드를 고르지 않는다.
  깨우기 항목은 ISR 함수 뒤에 두기를 권한다 (깨운 스레드가 볼 값을 ISR 함수가 먼저 쓴다).
- 프레임 N의 SOFT 올림은 N의 ISR 단계가 끝날 때(3번의 락)까지 받는다. ISR 함수가 보고 이번 프레임의 soft 일을 정할 수 있다.
- 트리거가 여러 개면 서로 독립이다. soft 단계는 fire가 온 순서대로 트리거를 처리한다.
- 한 트리거의 fire는 한 코어, 한 소스가 원칙이다. ISR 단계가 끝나기 전에 같은 트리거의 fire가 또 오면 두 번째는
  `stats.refire++`, `on_miss(REFIRE)` 뒤 아무것도 하지 않고 돌아간다 (프레임 번호가 늘지 않는다).

## 3. API (`include/kw/kw_trig.h`)
```c
typedef struct kw_trig kw_trig_t;
typedef struct kw_trig_job kw_trig_job_t;
enum { KW_TRIG_ISR, KW_TRIG_SOFT, KW_TRIG_WORK, KW_TRIG_NOTIFY, KW_TRIG_SEM };          /* ent.mode */
#define KW_TRIG_F_FIRST    0x01u        /* 상시 목록보다 먼저 */
#define KW_TRIG_F_RUN_LATE 0x02u        /* SOFT: 프레임을 한 번 놓쳐도 실행 (c->late = 1). 기본은 버리고 보고 */
#define KW_TRIG_F_GROUP(n) ((n) << 4)   /* 작업의 그룹 1..15: 지금 목록의 groups 비트 n이 켜져 있어야 돈다. 0: 항상 */
typedef struct kw_trig_ent {            /* 16 B, const 가능 */
    void (*fn)(const struct kw_trig_ctx *c, void *arg);   /* ISR, SOFT. 막히면 안 된다 */
    void *arg;                          /* WORK: kw_work_t *, NOTIFY: kw_thread_t *, SEM: kw_sem_t * */
    uint32_t bits;                      /* NOTIFY의 비트 (비트 31 금지) */
    uint8_t mode, flags; uint16_t rsv;
} kw_trig_ent_t;
typedef struct kw_trig_ctx {            /* 24 B, 스택 */
    kw_trig_t *trig;
    uint32_t frame, late;               /* 이 일이 속한 프레임; 지금 프레임 - frame (0이 정상) */
    uint32_t t0;                        /* 마지막 fire 진입 때의 kw_arch_cycles_local() */
    kw_trig_job_t *job;                 /* 상시 목록 항목이면 NULL */
    const kw_trig_ent_t *ent;
} kw_trig_ctx_t;
typedef struct kw_trig_set {            /* 8 B. 시나리오 하나 */
    const kw_trig_ent_t *ent; uint8_t n_hard, n_soft; uint16_t groups;
} kw_trig_set_t;
struct kw_trig_job {                    /* 40 B (추정). 설정에 따라 바뀌지 않는다: 모듈 ABI */
    kw_trig_job_t *next, *prev;
    kw_trig_ent_t e;
    kw_trig_t *trig;
    uint32_t due;                       /* 돌 프레임 (절대 번호) */
    uint16_t period, count;             /* period 0: 일회성, k: k 프레임마다; count: 남은 횟수, 0: 취소할 때까지 */
    uint8_t state, rsv; uint16_t missed;/* state 비트: 줄에 있음, 실행 대기, 실행 중, 취소됨; missed: 버려진 횟수 */
};
enum { KW_TRIG_MISS_DROP = 1, KW_TRIG_MISS_LATE, KW_TRIG_MISS_OVERRUN, KW_TRIG_MISS_SET, KW_TRIG_MISS_DEADLINE,
       KW_TRIG_MISS_BUDGET, KW_TRIG_MISS_WORK, KW_TRIG_MISS_WAKE, KW_TRIG_MISS_REFIRE };
#define KW_TRIG_MOD_NO_ISR    0x01u     /* cfg.flags: 모듈의 ISR 모드 금지 */
#define KW_TRIG_MOD_NO_ATTACH 0x02u     /* cfg.flags: 모듈의 무한 반복(count 0) 금지 */
typedef struct kw_trig_cfg {            /* 24 B, const. 트리거가 사는 동안 남아 있어야 한다 (포인터만 둔다) */
    const char *name;                   /* kw_trig_find()용. NULL이면 이름 없음 */
    kw_workq_t *wq;                     /* WORK 모드가 쓰는 큐 */
    void (*on_miss)(const kw_trig_ctx_t *c, int reason);    /* ISR 또는 soft 문맥. NULL 가능 */
    uint32_t isr_budget, soft_deadline; /* 사이클, 0: 검사 안 함 */
    uint8_t max_hard, max_soft;         /* 프레임 하나에 걸 수 있는 작업 수 (ISR 단계 몫, SOFT) */
    uint8_t max_jobs;                   /* 동시에 걸려 있을 수 있는 작업 수: 락을 잡고 걷는 길이의 상한 (4절) */
    uint8_t flags;
} kw_trig_cfg_t;
int  kw_trig_init(kw_trig_t *t, const kw_trig_cfg_t *cfg);                 /* boot, thread */
int  kw_trig_destroy(kw_trig_t *t);                                        /* thread. KW_EBUSY: 작업이 남았거나 단계가 진행 중 */
kw_trig_t *kw_trig_find(const char *name);                                 /* thread */
void kw_trig_fire(kw_trig_t *t);                                           /* 소스의 ISR, 또는 인터럽트를 막은 스레드 */
uint32_t kw_trig_frame(const kw_trig_t *t);  /* 마지막으로 시작한 프레임. any */
uint32_t kw_trig_done(const kw_trig_t *t);   /* 그 프레임까지 ISR, soft 단계가 모두 끝났다. any */
int  kw_trig_wait(kw_trig_t *t, uint32_t frame, uint32_t timeout);         /* done이 frame에 이를 때까지. thread */
int  kw_trig_set_swap(kw_trig_t *t, const kw_trig_set_t *set, uint32_t *from);   /* any. 다음 프레임부터. set NULL: 빈 목록 */
void kw_trig_job_init(kw_trig_job_t *j, const kw_trig_ent_t *e, uint16_t period, uint16_t count);  /* *e를 복사한다 */
int  kw_trig_post(kw_trig_t *t, kw_trig_job_t *j, uint32_t frame, uint32_t *got);      /* any. 절대 프레임 */
int  kw_trig_post_in(kw_trig_t *t, kw_trig_job_t *j, uint32_t frames, uint32_t *got);  /* any. 지금부터 frames 뒤, 1 = 다음 프레임 */
static inline int kw_trig_attach(kw_trig_t *t, kw_trig_job_t *j, uint32_t *got) { return kw_trig_post_in(t, j, 1u, got); }
enum { KW_TRIG_REMOVED = 0, KW_TRIG_RUNNING = 1, KW_TRIG_IDLE = 2 };
int  kw_trig_cancel(kw_trig_job_t *j, uint32_t *from);                     /* any. 붙임을 떼는 것도 이것 */
int  kw_trig_job_wait(kw_trig_job_t *j, uint32_t timeout);                 /* 실행 중이 끝날 때까지. thread */
typedef struct kw_trig_txn { kw_trig_t *trig; kw_trig_job_t *h[2], *tl[2]; const kw_trig_set_t *set;
                             uint8_t n_hard, n_soft, n_rep_hard, n_rep_soft, has_set, rsv[3]; } kw_trig_txn_t;  /* 32 B (추정), 스택 */
void kw_trig_txn_begin(kw_trig_txn_t *x, kw_trig_t *t);
int  kw_trig_txn_add(kw_trig_txn_t *x, kw_trig_job_t *j);                  /* 락 없음. KW_EBUSY: 이미 걸린 작업 */
void kw_trig_txn_set(kw_trig_txn_t *x, const kw_trig_set_t *set);          /* 목록 교체도 같은 프레임에 */
int  kw_trig_txn_commit(kw_trig_txn_t *x, uint32_t frame, uint32_t *got);  /* any. 전부 아니면 전무 */
```
- **`KW_TRIG_NEXT`(= 0)는 없앴다.** 240 Hz에서 32비트 프레임 번호는 약 207일에 한 바퀴 돈다. 그러면 프레임 0은 실제 프레임이고
  "0 = 다음"과 겹친다. "다음 프레임"은 `kw_trig_post_in(t, j, 1, &got)`이다. "10초 뒤"는 `kw_trig_post_in(t, j, 2400, &got)`.
- `seq`는 0에서 시작하고 첫 fire가 프레임 1이다. 번호 비교는 전부 차이(`frame - seq`)로 한다.
- `kw_trig_t`의 배치는 헤더에 공개하고 크기를 고정한다 (정적 변수로 두려면 크기가 필요하다). 모듈 ABI에는 `kw_trig_init`을
  import하는 모듈에만 든다 (9절). 14절의 열린 항목이 나중에 정해져도 크기가 변하지 않게 1바이트(`closed`)를 지금 비워 둔다.
- `kw_trig_frame()`, `kw_trig_done()`은 정렬된 워드 하나를 읽는다. 락이 없다.

반환값 (모두 호출 즉시 알려 준다. 조용히 다른 프레임에서 도는 경우는 없다):

| 함수 | 값 | 뜻 |
|---|---|---|
| post, post_in, commit | `KW_OK`, `*got` = 실제 프레임 | 그 프레임에서 돈다 |
| | `KW_ELATE` | 지정한 프레임이 이미 닫혔다. 아무것도 걸리지 않았다 (post_in에서는 나오지 않는다) |
| | `KW_ENOSPC` | 그 프레임의 `max_hard`/`max_soft`, 또는 트리거의 `max_jobs`를 넘는다 |
| | `KW_EINVAL` | `KW_CFG_TRIG_HORIZON`보다 먼 프레임, `period`가 그보다 큼, `frames == 0`, NOTIFY 비트 31, 모드 값 오류 |
| | `KW_EBUSY` | 작업이 이미 걸려 있다. 실행 중인 작업을 다시 올리는 것(재장전)은 허용 |
| | `KW_EPERM`, `KW_ENOTSUP` | 모듈이 허용되지 않은 모드를 썼다; `KW_CFG_TRIG_SOFT=0`인 빌드에서 SOFT; `wq`가 NULL인데 WORK |
| cancel | `KW_TRIG_REMOVED`, `*from` = `due` | 돌기 전에 뺐다. `due`와 그 뒤로 돌지 않는다 |
| | `KW_TRIG_RUNNING`, `*from` = 실행 중인 프레임 + 1 | 지금 도는 중이다. 이번이 마지막이고 재장전은 막힌다 |
| | `KW_TRIG_IDLE` | 걸려 있지 않았다 |
| set_swap | 0 | 옛 목록은 이미 쓰이지 않는다. `*from` = 새 목록이 처음 도는 프레임 |
| | 1 | 옛 목록이 프레임 `*from - 1`에서 아직 돈다. `kw_trig_wait(t, *from - 1, ...)` 뒤에 놓아도 된다 |
| wait, job_wait | `KW_OK`, `KW_ETIMEOUT`, `KW_EAGAIN`, `KW_EISR` | 커널의 다른 대기와 같다. ISR, soft 함수 안에서는 `KW_EISR` |
| init | `KW_OK`, `KW_EINVAL` | `max_jobs == 0`, 또는 soft 라인을 켜지 못함 (5절) |

## 4. 예약 줄: 넣기, 떼기, 걷는 길이의 상한
- **넣기 위치.** 락을 잡고 (1) 줄이 비었거나 `due`가 꼬리의 `due` 이상이면 꼬리에 붙인다 (O(1)). 프레임 번호가 늘어나는 순서로 올리면 항상 이 경우다.
  (2) 아니면 머리부터 걸어 `due`가 자기 이하인 마지막 항목 뒤에 넣는다. `F_FIRST` 작업은 같은 프레임의 첫 항목 앞에 넣는다.
- **상한.** 걷는 것은 프레임이 아니라 작업이다. 2400프레임 앞까지 예약해도 빈 프레임은 걷지 않는다. 한 번에 걷는 항목 수는
  걸려 있는 작업 수 이하이고, 그 수는 `cfg->max_jobs`(1..255)를 넘지 못한다 (`KW_ENOSPC`). 따라서 **락을 잡는 최대 시간은
  `max_jobs`에 비례하고 앱이 정한다.** 권장 기본 64. M3에서 항목당 8~10 사이클(추정)이면 64개에 600사이클 안팎,
  100 MHz에서 약 6 µs, 255개에 약 25 µs (추정). 주인 지시대로 64개일 때 올리기와 fire의 최대 락 시간을 M3에서 잰다 (12절 T6).
  ISR에서 올릴 때도 같은 상한이다. 락을 중간에 풀었다 다시 잡는 방식은 쓰지 않는다 (11절).
- **프레임당 한도.** 일회성 작업을 넣을 때 걸으면서 같은 프레임의 일회성 작업을 종류별(ISR 단계 몫 / SOFT)로 센다.
  반복 작업은 어느 프레임에나 올 수 있다고 보고 트리거의 `n_rep_hard`, `n_rep_soft`로 전부 센다. 판정은
  `같은 프레임의 일회성 수 + n_rep + 1 <= max`. 이렇게 해야 먼 프레임에 미리 걸린 일회성과 나중에 도착하는 반복이 합쳐
  한도를 넘는 일이 없고, 반복의 재장전은 실패하지 않는다. 반복 작업을 처음 올릴 때는 줄 전체를 걸어 프레임별 일회성 수의
  최댓값을 본다 (역시 `max_jobs` 이하). 보수적이다: 주기 4인 반복도 모든 프레임에서 자리 하나를 차지한다.
- **fire의 떼기.** 머리에서 `due == N`인 항목만 뗀다. 걷는 길이는 그 프레임의 작업 수(`max_hard + max_soft` 이하)이고 줄 길이와 무관하다.
- **재장전.** 실행이 끝난 반복 작업은 `count`를 줄이고, 남았으면 `due`를 주기만큼 전진시켜 다시 넣는다. `due`가 이미 지났으면
  `seq`보다 뒤가 될 때까지 건너뛰고(나눗셈 한 번) 건너뛴 횟수를 `missed`에 더한다: 반복은 밀리지 않는다.
  다음 프레임으로 가는 재장전은 "그 프레임의 마지막 항목" 꼬리표(`hint`)로 O(1)이다. 그래서 붙임 작업 k개의 프레임당 비용은 k에 비례한다 (k의 제곱이 아니다).
  함수가 자기 작업을 `kw_trig_post()`로 다시 올려도 된다 (불규칙 간격). 그러면 자동 재장전은 하지 않는다.
- **취소.** 이중 연결이라 O(1). 줄에 있든 실행 대기 줄에 있든 뺀다 (`KW_TRIG_REMOVED`). 실행 중이면 `KW_TRIG_RUNNING`이고
  저장 공간을 다시 쓰려면 `kw_trig_job_wait()`. 게으른 취소는 없다: cancel이 돌아오면 커널은 그 작업을 가리키지 않는다 (실행 중만 예외).
- **번호.** 32비트, 비교는 차이로. `d = frame - seq`가 0이거나 2^31 이상이면 `KW_ELATE`, `KW_CFG_TRIG_HORIZON`보다 크면 `KW_EINVAL`.
  한도 검사가 있어서 아주 오래된 번호가 "먼 미래"로 줄에 남는 일이 없다.

락을 잡는 구간 (M3, 모두 추정, 측정 대상):

| 구간 | 걷는 항목 | 사이클 (추정) |
|---|---|---|
| fire의 닫기 | 이 프레임의 작업 수 | 60~90 + 작업당 약 12 |
| 일회성 올리기, commit | 꼬리면 0, 아니면 `due`가 자기 이하인 작업 수 (최대 `max_jobs`) | 50 + 항목당 8~10 |
| 반복 작업의 첫 올리기 | 줄 전체 (최대 `max_jobs`) | 50 + 항목당 8~10 |
| 재장전 (꼬리표가 맞을 때), 취소 | 0 | 약 40 |
| 작업 하나의 실행 앞뒤 | 0 | 각 20~30 |

## 5. soft 단계
soft 단계는 `kw_trig.c` 안의 함수 하나(`kw_trig_soft_run()`)이고, 이것을 일으키는 방법만 `KW_CFG_TRIG_SOFT`로 고른다.
커널 공용 `kw_soft` 서비스는 만들지 않는다 (쓰는 곳이 트리거뿐이다).

| `KW_CFG_TRIG_SOFT` | 방식 | 이번에 만드는가 |
|---|---|---|
| 0 | soft 없음. SOFT 올림은 `KW_ENOTSUP`, 목록의 `n_soft`는 0이어야 한다. ISR, NOTIFY, SEM, WORK는 그대로 | 만든다 |
| 1 | 남는 인터럽트 라인. devicetree 노드(바인딩 `kw,trig-soft`, `"driver": null`, 라벨 `trig_soft`)가 라인과 단계를 준다. `kw_arch_irq_pend(KW_DT_TRIG_SOFT_IRQ)` | 만든다 (M3 기준) |
| 2 | RISC-V: 가장 바깥 트랩에서 나가기 직전에 실행 (`kw_arch_irq_pend`가 효과 없음) | 번호만 예약. RISC-V 포트가 컴파일될 때 |
| 3 | 최고 우선순위 스레드 | 번호만 예약. 14절 O1 |

**SOFT의 약속 (모든 방식에 공통, 앱과 모듈은 이것만 믿는다):** fire와 같은 코어에서, 그 프레임의 ISR 단계가 끝난 뒤에 돌고,
다음 fire 전에 시작하지 못하면 버려진다 (`RUN_LATE`면 한 프레임 늦게 `late = 1`로 실행). 함수는 막히면 안 된다.
방식 1은 여기에 더해 "모든 ISR이 끝난 직후, 어떤 스레드보다 먼저"를 지킨다. 방식 3이 생겨도 이 약속과 API는 그대로다.
남는 라인이 없는 칩은 결정 전까지 값 0으로 빌드하고, soft가 필요한 일은 NOTIFY로 자기 스레드를 깨워서 한다.

**방식 1의 라인 단계.**
- 반드시: fire를 부르는 라인보다 덜 급해야 한다 (soft가 fire를 선점하면 안 된다).
- 권장: 칩의 가장 덜 급한 단계. 그러면 모든 장치 ISR 뒤에 돈다. Arm 포트는 PendSV와 SysTick을 0xFF(가장 덜 급함)에 둔다.
  같은 단계끼리는 선점하지 않으므로, 문맥 전환이 먼저 일어나더라도 스레드로 돌아가는 즉시 soft 라인이 끼어든다: 스레드는 soft 뒤에 돈다.
  대가: soft 단계 동안 틱 인터럽트가 밀린다. soft 단계 전체가 1틱(1 ms)보다 짧아야 한다.
- 다중 코어: `kw_arch_irq_enable()`이 IPI보다 덜 급한 단계를 거절하므로 soft 라인은 IPI와 같은 단계다. soft 단계 동안 IPI
  (`kw_arch_irq_sync()`, `kw_smp_call()`의 응답)가 밀린다. 라인은 코어마다 따로이므로 fire와 soft는 인터럽트 코어에서만 돈다.
- 전달: soft 라인은 장치가 없는 라인이라 `kw_irq_dispatch()`에서 `kw_irq_devs[line] == NULL` 쪽으로 간다. 그 자리,
  `kw_soc_irq()` 앞에 `if (line == KW_DT_TRIG_SOFT_IRQ) { kw_trig_soft_run(); return; }` 한 줄을 넣는다. 장치 라인의 경로는 0사이클 늘어난다.
- 켜기: 첫 `kw_trig_init()`이 `kw_arch_irq_enable()`을 부른다. 실패하면 `KW_EINVAL`을 돌려준다 (보드 설정 오류를 부팅 때 잡는다).
- 핸들러 스택: soft 라인이 장치와 다른 단계면 중첩이 한 층 는다. `drivers/core/kw_irq.c`의 스택 규칙(`KW_DT_IRQ_DEV_LEVELS`)에 1을 더한다.

**밀림과 버림 (주인 결정: 기본은 버리고 보고).** soft 일은 시작 직전에 `late = seq - (자기 프레임)`을 본다.

| `late` | 기본 | `KW_TRIG_F_RUN_LATE` |
|---|---|---|
| 0 | 실행 | 실행 |
| 1 | 버림: `missed++`, `stats.dropped++`, `on_miss(DROP)` | `c->late = 1`로 실행, `on_miss(LATE)` |
| 2 이상 | 버림 | 버림 (밀린 일이 쌓이지 않게) |

- `soft_deadline`이 0이 아니면 `late == 0`인 일도 시작 전에 `지금 - t0`을 본다. 넘으면 위 표의 `late == 1`과 같이 처리하고 이유는 `DEADLINE`.
- soft 줄은 하나이고 작업마다 자기 프레임(`due`)을 가진다. 길이는 걸려 있는 작업 수 이하다. 상시 목록의 soft 항목은 저장 공간이 없으므로
  트리거가 "지금 처리 중인 프레임"과 "가장 최근 프레임"의 목록 두 개만 기억한다. fire가 왔는데 앞 프레임의 soft 단계가 끝나지 않았으면
  `stats.overrun++`, `on_miss(OVERRUN)`; 시작도 못 한 프레임의 목록 기록이 덮이면 그 프레임의 목록 soft 항목은 통째로 버리고 `on_miss(SET)` 한 번.
- ISR 단계는 겹침과 무관하게 매 프레임 정상 실행한다.
- 버려진 반복 작업도 `due`는 주기대로 나아간다.

## 6. 목록 교체가 실행과 겹칠 때
- 트리거는 `cur_set`(지금 쓰는 목록)과 예약된 교체 하나(`next_set`, `next_from`)를 가진다. fire의 닫기에서 `N`이 `next_from`에 이르면 굳힌다.
  실행은 굳힌 포인터만 본다. 그래서 한 프레임의 ISR 단계와 soft 단계는 반드시 같은 목록이다 (섞임 없음).
- `kw_trig_set_swap()`은 `next_from = seq + 1`인 교체다. 묶음의 `txn_set`은 그 묶음의 프레임이 `next_from`이다.
  예약된 교체는 하나뿐이다: 다시 부르면 앞의 예약을 덮고, 덮인 목록은 한 번도 쓰이지 않았으므로 즉시 놓아도 된다.
- 옛 목록이 풀리는 때: 반환 0이면 즉시, 1이면 `kw_trig_done(t)`가 `*from - 1`에 이른 뒤. 단일 코어의 스레드는 (방식 1에서)
  ISR, soft 단계를 끊고 들어올 수 없으므로 항상 0이다. 옛 목록의 `kw_work_t`는 기존 `kw_work_cancel()`/`kw_workq_flush()`로 정리한다.
- 목록 교체는 예약 작업을 건드리지 않는다. 시나리오에 딸린 작업은 앱이 취소하거나 그룹(`KW_TRIG_F_GROUP`)으로 끈다.
  그룹이 꺼진 작업은 실행하지 않고 재장전만 한다. 놓침으로 세지 않는다.
- 목록 항목은 커널이 검사하지 않는다 (const 데이터, 작성자 책임: `n_hard`/`n_soft` 순서, NOTIFY 비트 31).

## 7. 락, 문맥, 그 밖의 경계
- 트리거마다 `kw_spinlock_t` 하나. 단일 코어에서는 인터럽트 마스크만 남는다. 등록 목록과 soft 대기 목록은 파일 전역 락 하나를 쓴다.
  두 락을 겹쳐 잡지 않는다.
- 락은 함수를 부르는 동안 잡지 않는다. 작업 하나마다 "락, 실행 중 표시, 풂, 호출, 락, 재장전 또는 쉼, 풂"이다.
- **제때의 정의.** 프레임 N에 대한 올림은 fire가 N을 닫기 전에 트리거 락을 잡아야 한다. 판정은 그 락 하나로 한다.
  그래서 SMP에서도 "N에서도 N+1에서도 돈다/안 돈다" 같은 틈이 없다. 결과는 "N에서 실행"과 "`KW_ELATE`" 둘뿐이다.
- 커널이 막지 못하는 우선순위(`KW_CFG_KERNEL_IRQ_PRIO`보다 급한 ISR)에서는 이 API를 하나도 부를 수 없다 (`kw_arch.h` 규칙 3). 넘기는 방법은 14절 O5.
- 트리거를 소프트웨어 사건으로 쓸 때: 스레드가 `kw_irq_lock()` 안에서 `kw_trig_fire()`를 부른다. ISR 단계가 그 스레드 문맥에서 돈다.
  SOFT를 쓰는 트리거라면 그 스레드는 인터럽트 코어에 묶여 있어야 한다.
- `kw_trig_wait()`, `kw_trig_job_wait()`: 트리거 안의 `kw_evt_t` 하나를 쓴다. 단계가 끝날 때 기다리는 스레드가 있을 때만
  `kw_evt_set()`(전부 깨움)을 부르고, 깬 스레드가 조건을 다시 본다. 기다리는 스레드가 없으면 프레임당 비용은 비교 한 번이다.
- `kw_fw`(publish/subscribe)와는 섞지 않는다. 필요하면 NOTIFY로 액터 스레드를 깨운다.

**모드별 보장.**

| 모드 | 커널이 보장 | 보장 못 함 | 놓침 감지 |
|---|---|---|---|
| ISR | 프레임 N의 fire 안에서, 순서대로, 정확히 그 프레임 | fire까지의 지연 (인터럽트를 막은 구간, 더 급한 ISR) | 단계가 끝난 뒤 `isr_budget` 초과를 `on_miss(BUDGET)`. 사후 보고뿐 |
| SOFT | 5절의 약속 | 다른 ISR이 끼어드는 시간 | 시작 전 `late`와 `soft_deadline` 검사. `on_miss`, `missed` |
| NOTIFY, SEM | 프레임 N의 ISR 단계에서 깨움 | 스레드가 실제로 도는 때 (우선순위, 다른 코어) | 스레드가 `kw_trig_frame(t)`를 받은 프레임과 비교. 깨우기 실패는 `on_miss(WAKE)` |
| WORK | 프레임 N의 ISR 단계에서 큐에 넣음 | 큐 앞의 일, 스레드 우선순위 | 위와 같음. `kw_work_submit()`이 0이면 `on_miss(WORK)` |

**묶음 (commit).** `txn_add`는 락 없이 호출자 스택의 txn에 작업을 잇는다. `txn_commit`은 락을 한 번 잡고 프레임이 열려 있는지,
한도가 남는지 본 뒤 줄에 통째로 잇는다 (걷기 한 번 + 잇기 O(1)). 실패하면 하나도 걸리지 않는다. 모드가 섞여도 된다.
보장은 "같은 프레임에 모두 시작 대상이 된다"까지다. 묶음의 한 작업이 버려져도 나머지를 되돌리지는 않는다 (보고는 한다).

## 8. 측정과 비용 (Cortex-M3, 모두 추정)
`KW_CFG_TRIG_STATS`: `kw_arch_cycles_local()`로 fire 진입, ISR 단계 끝, soft 단계 끝을 찍어 트리거마다 `isr_max`, `soft_end_max`,
가장 오래 걸린 일의 `fn` 주소와 시간, `overrun`, `late_post`, `dropped`, `refire`를 둔다. 구조체 크기는 설정과 무관하게 고정하고 끄면 갱신만 뺀다.
카운터가 상수 0인 포트에서는 예산 검사가 꺼진다 (프레임 번호 검사는 동작한다).

| 항목 | RAM | flash |
|---|---|---|
| `kw_trig_t` (락, seq, done, 줄 머리·꼬리·꼬리표, 목록 포인터와 예약, 실행 줄, soft 줄과 기록, 개수, `kw_evt_t` 28, 통계 24, cfg 포인터, 등록 연결) | 약 130 B | |
| `kw_trig_cfg_t` | 0 (const) | 24 B |
| 상시 목록 | 0 (const) | 머리 8 B + 항목당 16 B |
| 작업 `kw_trig_job_t` | 40 B | |
| 묶음 `kw_trig_txn_t` | 스택 32 B | |
| 코드 | | 핵심 1.6~2.2 KB, soft +0.3 KB, 묶음 +0.25 KB, 측정 +0.2 KB, 모듈 정리 +0.3 KB |
| 주인의 예 (목록 1개: ISR 3, soft 5, 깨우기 2; 작업 10개, work 1개) | 130 + 400 + 12 = 약 540 B | 24 + 8 + 160 B + 코드 |

fire의 커널 몫 (추정): 고정 60~100 사이클, 목록 항목 1개당 15~25 + 함수, 작업 1개당 60~90 + 함수, 깨우기는 notify/sem/submit 비용 그대로.
주인의 예에서 목록만이면 250~400 사이클, 붙임 작업 10개가 더해지면 약 700~900 사이클이 는다. 240 Hz 프레임(100 MHz에서 약 417,000 사이클)의 0.3 % 안팎이다.
바퀴가 없어져 슬롯 RAM(16슬롯 320 B 추정)이 사라졌고, 대신 올리기가 O(1)에서 "걸린 작업 수에 비례"로 바뀌었다.

## 9. 모듈에서 쓰기
- export: 새 그룹 `trig` (`KW_XG_trig`). `kw_trig_find, frame, done, wait, post, post_in, cancel, job_init, job_wait, txn_*`를 함수 옆
  `KW_EXPORT(trig, ...)`로 낸다. `kw_trig_attach`는 헤더의 inline 조합이다 (thin-layers 3.2: export된 호출의 조합은 inline 가능).
  `init, destroy, fire, set_swap`도 같은 그룹에 내되 자기 트리거를 가진 드라이버 모듈용이다. 앱 트리거의 교체는 앱만 한다 (관례이지 강제가 아님).
  `KW_EXPORT_RULE(trig, "const KW_ELATE KW_TRIG_... KW_CFG_TICK_HZ")`로 모듈이 컴파일해 넣는 상수를 키에 넣는다.
- ABI: `kw_trig_job_t, kw_trig_ent_t, kw_trig_ctx_t, kw_trig_txn_t, kw_trig_set_t`의 배치가 ABI다. `#if`로 바뀌는 필드를 두지 않는다
  (`_Static_assert`로 크기 고정). `kw_trig_t`와 `kw_trig_cfg_t`는 `kw_trig_init`의 키에만 든다 (`uses=kw_trig,kw_trig_cfg`).
  `kw_trig_find()`로 얻어 쓰기만 하는 모듈은 `kw_trig_t` 안을 보지 않는다. 정확한 규칙 줄(`opaque`/`nofollow`)은 T5에서 `kwmod.py`로 확인한다.
- 모드: 모듈도 모든 모드를 쓴다. ISR 모드와 붙임도 기본 허용 (주인 결정 12/25). 앱이 `cfg.flags`로 막을 수 있다 (`KW_EPERM`).
  판정은 `kw_mod_base(j->e.fn)` 또는 `kw_mod_base(j)`가 NULL이 아닌가로 한다. 플래그가 0이면 이 검사는 실행되지 않는다.
- 수명: 작업, 목록, 함수, `arg`가 모듈 메모리에 있으면 그 모듈의 것이다. 모듈의 `exit()`가 자기 작업을 `cancel` + `job_wait` 하는 것이 정상 경로다.
- unload (10절): 정상 경로를 빠뜨렸거나 프로그램이 죽었을 때 커널이 치운다.
```c
/* 모듈: 장면 전환을 감지한 스레드가 "다음 프레임부터 3프레임 동안" 보정 값을 넣는다 */
static kw_trig_job_t j_lut, j_gain;
static void lut_isr(const kw_trig_ctx_t *c, void *arg)   { /* 이 프레임에 써야 하는 값 */ }
static void gain_soft(const kw_trig_ctx_t *c, void *arg) { if (c->late) return; /* 계산 */ }
static int on_scene_change(kw_trig_t *vs)
{
    static const kw_trig_ent_t e_lut  = { lut_isr,   0, 0, KW_TRIG_ISR,  0, 0 };
    static const kw_trig_ent_t e_gain = { gain_soft, 0, 0, KW_TRIG_SOFT, 0, 0 };
    kw_trig_txn_t x; uint32_t got;
    kw_trig_job_init(&j_lut, &e_lut, 0, 0);          /* 일회성 */
    kw_trig_job_init(&j_gain, &e_gain, 1, 3);        /* 매 프레임, 3번 */
    kw_trig_txn_begin(&x, vs);
    kw_trig_txn_add(&x, &j_lut); kw_trig_txn_add(&x, &j_gain);
    return kw_trig_txn_commit(&x, kw_trig_frame(vs) + 1, &got);   /* KW_ELATE: 그 프레임은 놓쳤다. 다시 할지는 호출자가 정한다 */
}
static void mod_exit(void) { uint32_t f; kw_trig_cancel(&j_lut, &f); kw_trig_cancel(&j_gain, &f);
                             kw_trig_job_wait(&j_lut, KW_FOREVER); kw_trig_job_wait(&j_gain, KW_FOREVER); }
```

## 10. 모듈 unload와 정리
`int kw_trig_purge_range(uintptr_t lo, uintptr_t hi)` (커널 내부, `KW_CFG_MODULES`일 때만, export하지 않음).
`subsys/module/kw_module.c`의 `purge_range()`에서 `kw_timer_purge_range()` 뒤, `kw_work_purge_range()` 앞에 부른다
(트리거가 work를 다시 넣지 못하게 먼저 치운다). `alive += kw_trig_purge_range(lo, hi) < 0;`. 기존 루프가 틱마다 되풀이하고,
`KW_CFG_MOD_KILL_WAIT_MS` 안에 끝나지 않으면 기존 STUCK 경로로 간다. 이 함수는 기다리지 않는다.

등록된 모든 트리거에서, 트리거 락을 잡고 (걷는 길이는 `max_jobs` 이하):
1. 작업 주소, `fn`, `arg`가 범위 안인 작업을 줄과 실행 대기 줄에서 뺀다. 실행 중이면 재장전을 막고 -1.
2. `cur_set`이나 예약된 교체, 또는 그 `ent` 배열이 범위 안이면 빈 목록으로 바꾼다. 진행 중인 프레임이 그 목록을 쓰고 있으면 -1.
3. 트리거 자체(또는 그 `cfg`)가 범위 안이면: 단계가 진행 중이면 -1, 아니면 등록에서 빼고 거기 걸린 남의 작업을 모두 떼어 쉼 상태로 만든다
   (`j->trig = NULL`; 주인의 `kw_trig_cancel()`은 `KW_TRIG_IDLE`). 그 트리거의 소스 라인을 끄는 것은 모듈 `exit()`의 일이다
   (`kw_arch_irq_disable()` + `kw_arch_irq_sync()`).
반환: 뺀 작업 수, 또는 -1 (다시 부를 것). 스레드 문맥.

## 11. 버린 대안
| 대안 | 버린 이유 |
|---|---|
| 슬롯 바퀴 (8/16슬롯) + 먼 줄 | 주인 결정 12/25. 슬롯 RAM, 두 자료구조, fire가 먼 줄에서 옮기는 일. 동시에 걸린 예약은 수십 개라 줄 하나로 충분 |
| 델타(앞 항목과의 차이)로 저장 | 취소 때 뒤 항목을 고쳐야 한다. 절대 번호는 고칠 것이 없다 |
| 걷는 도중 락을 풀고 세대 번호로 다시 확인 | 코드가 늘고 ISR의 올리기가 끝나는 시간이 없어진다. `max_jobs` 상한 하나가 더 단순하다 |
| 프레임마다 `kw_publish()`로 이벤트 발행 | 이벤트 풀 할당과 구독자 큐를 거친다. ISR 안 실행, 프레임 번호 지정, 마감 판정이 없다 |
| 작업 풀을 커널이 갖고 `post(fn, arg)`가 할당 | 풀이 비는 실패 경로가 하나 더 생긴다. 호출자 소유 구조체가 `kw_work_t`와 같은 방식이다 |
| 게으른 취소 (표시만 하고 차례가 올 때 버림) | 작업 메모리를 그때까지 못 놓는다. 트리거가 멈추면 영영 못 놓는다. 모듈 unload에 치명적 |
| 목록 교체를 RCU식 세대 번호와 참조 수로 | 단계가 한 코어에서만 도므로 "진행 중인 프레임이 끝남" 하나로 충분하다 |
| 깨우기를 soft 단계에서 | 주인 결정: ISR 단계. soft가 없는 빌드에서도 깨우기가 살아 있어야 한다 |
| 상시 목록 항목도 전부 `kw_trig_job_t` | 항목당 RAM 40 B. const 16 B로 충분하다 |
| `KW_TRIG_NEXT` = 0 | 207일 뒤 실제 프레임 0과 겹친다. `kw_trig_post_in()`으로 대신 |
| 반복의 재장전이 프레임 한도를 무시 | 한도가 깨지면 ISR 시간 상한이 없어진다. 반복을 따로 세는 쪽을 택했다 |
| 커널 공용 `kw_soft` 서비스 | 쓰는 곳이 하나다. 필요해지면 `kw_trig_soft_run()`을 옮긴다 |
| 다음 vsync 시각을 주기로 추정해 마감 판정 | 주사율이 바뀌는 모드에서 틀린다. 틀린 판정은 조용한 오동작이다 (14절 O2) |

## 12. 더하거나 바꿀 파일, 작업 묶음
경로는 `kw-rtos/` 기준. 주인 영역은 `decisions/shared.md` 4절.

| 파일 | 내용 | 영역 주인 |
|---|---|---|
| 새 `include/kw/kw_trig.h` | 3절 | 커널 |
| 새 `kernel/kw_trig.c`, 바꿈 `kernel/CMakeLists.txt` | 컴포넌트 `trig` (`ENABLE KW_CFG_TRIG`), export 줄 | 커널 |
| 바꿈 `include/kw/kw_err.h`와 `kw_err_text()`의 소스 | `KW_ELATE` -19 | dt-driver-model (번호 배정) |
| 바꿈 `include/kw/kw_config.h` | `KW_CFG_TRIG`(기본 0), `KW_CFG_TRIG_SOFT`(0..1), `KW_CFG_TRIG_STATS`, `KW_CFG_TRIG_HORIZON`(1..65535, 기본 2400); `SOFT=1`인데 `KW_DT_TRIG_SOFT_IRQ`가 없으면 `#error` | tree-build (블록은 커널) |
| 바꿈 `include/kw/kw_export.h` | `KW_XG_trig` | modules-symbols |
| 새 `dts/bindings/none/kw_trig_soft.json` | `"driver": null`, 라인 1개 | dt-driver-model |
| 바꿈 `drivers/core/kw_irq.c` | soft 라인 분기 한 줄, 핸들러 스택 규칙 +1 | dt-driver-model |
| 바꿈 `subsys/module/kw_module.c` | `kw_trig_purge_range()` 호출 한 줄 | modules-symbols |
| 새 `tests/kernel/test_trig.c`, `test_trig_model.c`, 바꿈 `tests/kernel/CMakeLists.txt` | 호스트 시험 | 커널 |
| 새 `tests/target/trig/` (`trig.overlay.dts` 포함), `tests/subsys/module/`의 트리거 시험 | M3 시험, unload 시험 | 커널, modules-symbols |
| 바꿈 `tests/emu/paths/budgets.tsv`, `tests/check-inventory.tsv` | 경로 예산 줄, 시험 목록 | tree-build |
| 새 `doc/trigger.md`, `samples/trig_vsync/`, 바꿈 `doc/OPTIONS.md`, `doc/SIZES.md` | 사용 문서 ("Kairos Works" 첫머리), 주인의 예 | 문서 |

작업 묶음 (각각 Opus 구현자 한 명. 순서: T1 → T2 → T3, T4와 T5는 T2 뒤, T6은 T3 뒤, T7은 마지막).
"호스트"는 `arch/sim`의 `kw_add_host_test`, "M3"은 `emu_m3`(2코어), `emu_m3_s`(1코어), `qemu_m3`.

| 묶음 | 범위 | 통과 시험 |
|---|---|---|
| **T1 뼈대와 상시 목록** | `kw_err.h`, 옵션, export 그룹, 헤더 전체, `init/destroy/find/frame/done`, fire의 닫기와 ISR 단계(목록만), `set_swap`, 크기 `_Static_assert` | 호스트: (1) 목록(ISR 3, 깨우기 2, work 1)이 프레임마다 배열 순서로 정확히 한 번. (2) A↔B 1000번 교체: 어느 프레임도 섞이지 않음, 반환 0 직후 옛 목록을 덮어써도 무사. (3) 겹친 fire는 `refire`만 늘고 프레임 불변. (4) `kw_work_submit` 0 → `on_miss(WORK)`, 가득 찬 sem → `on_miss(WAKE)`. (5) `KW_CFG_TRIG=0`에서 이미지 크기 불변. M3: (1)을 `emu_m3_s`에서 |
| **T2 예약 줄** | `job_init/post/post_in/attach/cancel`, 정렬 넣기, `max_jobs`, 프레임 한도와 `n_rep`, 재장전과 꼬리표, 그룹, 재올림, 줄의 ISR 단계 실행 | 호스트: (1) 임의 연산 10만 번을 배열로 짠 기준 모델과 비교 (`test_trig_model.c`): 실행 프레임, 순서, 반환값 일치. (2) 2400프레임 뒤 예약이 정확히 그 프레임에 실행, 2401은 `KW_EINVAL`. (3) `seq`를 `0xFFFFFFF0`에서 시작해 번호가 0을 지나는 구간에서 (1). (4) 한도: `max_hard + 1`번째 `KW_ENOSPC`; 먼 프레임에 일회성을 가득 건 뒤 반복을 올리면 `KW_ENOSPC`; 반복 재장전은 실패하지 않음. (5) 취소 세 경우와 `*from`. (6) 걷는 항목 수를 세는 시험 훅: 꼬리 올리기 0, 재장전 0, 최악 `max_jobs` 이하. (7) 다른 코어의 올림과 fire 경합 (c04 변형): 결과는 "N에서 실행" 아니면 `KW_ELATE` |
| **T3 soft 단계와 대기** | `KW_CFG_TRIG_SOFT` 0/1, 바인딩, `kw_irq.c` 분기, soft 줄, `late` 규칙, 겹침, `done`, `wait/job_wait`, 예산과 마감, 통계 | 호스트(sim 라인): (1) 순서가 2절과 같음, soft 함수가 끝난 뒤에야 깨운 스레드가 돎. (2) soft 작업을 한 프레임보다 길게: `overrun`, 버림, `missed`, `RUN_LATE`의 `late == 1`, 두 프레임 밀리면 전부 버림, 목록 soft 항목은 `on_miss(SET)`. (3) ISR 함수가 같은 프레임에 SOFT를 올림. (4) `wait`: 여러 스레드가 같은 프레임을 기다려 모두 그 프레임에 깸. (5) 값 0 빌드: SOFT `KW_ENOTSUP`, 나머지 동작. M3 (`emu_m3`, `qemu_m3`): (1), (2), 그리고 soft 단계 중 틱이 밀려도 `kw_tick_get()`이 틱을 잃지 않음 |
| **T4 묶음** | `txn_*`, 교체 예약(`next_from`) | 호스트: 한도 초과나 마감으로 실패하면 0개 실행, 성공하면 전부 같은 프레임; `txn_set` 포함; 먼 프레임의 교체 예약이 그 프레임에 적용, 덮인 예약은 쓰이지 않음 |
| **T5 모듈** | export 줄과 규칙, `cfg.flags` 판정, `kw_trig_purge_range()`, `kw_module.c` 호출 | 호스트(`tests/subsys/module`): 작업을 건 채 unload, 목록을 건 채 unload, 작업 실행 중 unload(-1 뒤 STUCK 또는 완료), 모듈 소유 트리거에 남의 작업(`KW_TRIG_IDLE`), unload 뒤 fire가 해제된 메모리를 건드리지 않음(주소 검사기), 금지한 트리거에서 `KW_EPERM`. 도구: `kwmod.py` 키 시험 통과, 9절의 예제 모듈이 `emu_m3`에서 로드·실행·언로드 |
| **T6 M3 측정** | `tests/target/trig`, `budgets.tsv` 줄 | `emu_m3_s`: 주인의 예(ISR 3, soft 5, work 1, 높은 우선순위 스레드 1, 붙임 10)를 240 Hz 상당으로 1000프레임, 놓침 0. 예약 64개와 255개에서 올리기, fire, 취소의 최대 락 시간과 fire의 커널 몫을 재서 이 문서의 추정 옆에 적는다. 작업 1개와 `max`개에서 닫기 시간이 프레임당 작업 수에만 비례. kwemu의 v7m 사이클 모델은 일부만 정확하므로 수치에 그 표시를 달고, 실보드(DWT)는 보드가 생긴 뒤 |
| **T7 문서와 샘플** | `doc/trigger.md`, `samples/trig_vsync`, 옵션·크기 문서 | 샘플이 `sim`과 `qemu_m3`에서 빌드되고 돌며 출력이 기대와 같음. 문서의 모든 코드 조각이 컴파일됨 |

빌드 조합 (T1~T5 공통): `KW_CFG_NUM_CORES` 1과 2 이상, M0(PRIMASK) 컴파일, M3(BASEPRI), 호스트. RISC-V는 값 0으로 컴파일만.

## 13. 위험
1. **락 시간.** 올리기가 걸린 작업 수에 비례한다. 전제(동시에 수십 개)가 깨지면 ISR 지연이 는다. 막는 것: `max_jobs`, T6의 측정. 측정이 나쁘면 꼬리에서 거꾸로 걷기를 더한다.
2. **프레임 한도가 보수적.** 반복 작업은 주기와 무관하게 모든 프레임의 자리를 차지한다. 주기가 긴 반복이 많으면 `max`를 키워야 한다.
3. **soft 라인의 단계.** 가장 덜 급한 단계에서는 틱과 IPI가 soft 단계만큼 밀린다. PendSV와 같은 단계일 때 "스레드보다 먼저"는 Arm의 예외 규칙에서 따라 나오지만 이 트리에서 돌려 본 적이 없다 (T3 M3 시험 1).
4. **핸들러 스택.** soft 단계가 한 층을 더 쓴다. soft 함수의 스택 사용은 커널이 모른다.
5. **RUN_LATE와 겹침의 상태 수.** soft 줄, 목록 기록 2개, 재장전이 얽힌다. 기준 모델 비교 시험에 soft 단계를 넣어야 한다 (T3이 T2의 모델을 넓힌다).
6. **사라진 트리거의 포인터.** 모듈 소유 트리거가 unload되면 남의 `kw_trig_t *`는 죽은 주소다. 커널은 걸린 작업만 떼어 준다. 쓰는 쪽은 `kw_trig_find()`를 다시 해야 한다.
7. **목록은 검사하지 않는다.** `n_hard`/`n_soft`가 틀리면 SOFT 함수가 ISR 단계에서 돈다.
8. **`kw_trig_t` 약 130 B.** 초안의 80 B보다 크다 (`kw_evt_t` 28, 통계 24). 줄이려면 통계를 옵션 구조체로 빼야 하는데 그러면 크기가 설정에 따라 변한다.
9. **스레드가 부르는 fire (SMP).** 인터럽트 코어가 아닌 곳에서 부르면 SOFT가 다른 코어에서 돈다. 규칙으로만 막는다.
10. **영역이 여럿.** `kw_err.h`, `kw_irq.c`, `kw_export.h`, `kw_module.c`는 다른 영역 주인의 파일이다. 한 줄씩이지만 T1, T3, T5가 건드린다.
11. 모든 사이클과 바이트는 추정이다. 아무것도 컴파일하지 않았다.

## 14. 열린 것
| | 질문 | 지금 설계가 한 일 | 정해지면 바뀌는 것 |
|---|---|---|---|
| **O1** | 남는 인터럽트 라인이 없는 칩의 soft: 최고 우선순위 스레드(방식 3)인가, soft 없이(방식 0) ISR과 스레드만인가 | 방식 0과 1만 만든다. 그런 칩은 값 0으로 빌드. SOFT의 약속을 두 방식이 모두 지킬 수 있는 만큼만 적었다 (5절) | 방식 3이면 `kw_trig.c` 안에 스레드와 스택(추정 512 B 이상)이 더해진다. API, ABI, 모듈 파일은 그대로 |
| **O2** | fire보다 이른 마감이 필요한가 (vsync 전에 레지스터를 써야 하는 일). 필요하면 어느 인터럽트가 부르는가 | 만들지 않았다. 이름 `kw_trig_close(t)`와 `kw_trig_t`의 1바이트를 비워 두었다 | 필요하면 함수 하나(추정 40 B)와 올리기의 비교 한 번: 닫힌 뒤 다음 프레임 지정은 `KW_ELATE`, `post_in(1)`은 그다음 프레임을 `*got`으로. 기존 호출자는 영향 없음 |
| O3 | `KW_ELATE`의 번호 | -19로 적었다 | `kw_err.h` 주인이 확정. `shared.md` 7절의 "다음 빈 번호 -17"은 낡았다 |
| O4 | `max_jobs` 기본값과 락 시간 한도 | 권장 64 | T6 측정 뒤 |
| O5 | 커널이 못 막는 ISR(BASEPRI보다 급함)에서 프레임 사건을 넘기는 방법 | 없다. 규칙 3이 `kw_arch_irq_pend()`도 막는다 (단일 코어 구현은 NVIC 쓰기 한 번이지만 계약이 아니다) | arch-locks 주인이 "이 함수 하나는 허용"을 정하면 그런 ISR이 fire용 라인을 걸 수 있다 |
| O6 | RISC-V의 soft (방식 2) | 번호만 예약 | RISC-V 포트가 컴파일될 때 |

## 15. 주인 결정 기록
- 12/25 10:49: 트리거는 설계 먼저, 구현은 확인 뒤.
- 12/25: 동적 앱과 모듈도 모든 모드를 쓴다. ISR 모드도 기본 허용.
- 12/25: 10초 앞까지 예약. 기준 주사율 240 Hz, 10초 = 2400프레임.
- 12/25: 바퀴를 없애고 트리거마다 줄 하나. 절대 프레임 번호, 같은 프레임은 FIFO, 프레임당 한도는 넣으면서 센다. 예약 64개일 때 락 시간을 M3에서 잰다.
- 12/25 ("그래"): soft 작업이 프레임을 놓치면 버리고 보고, 작업마다 `RUN_LATE`로 예외. 깨우기와 work 넣기는 ISR 단계. 이름은 `kw_trig_*`.
- 위 "그래"로 정해지지 않은 것: O1, O2.
