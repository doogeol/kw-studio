# kw-rtos

멀티코어 Cortex-M3용 SMP 선점형 RTOS 커널과 이벤트 기반 프레임워크.

- **SMP**: 모든 코어가 하나의 준비 큐를 공유한다. 코어가 N개면 항상 우선순위가 가장 높은 N개 스레드가 실행된다. 코어 수는 1~32 (기본 16).
- **선점형 + 라운드로빈**: 우선순위 32단계(0이 최고). 같은 우선순위끼리는 타임 슬라이스로 돌아가며 실행한다.
- **이벤트 방식**: 액터(스레드 + 이벤트 큐 + 상태 기계), 발행/구독, 시간 이벤트, 풀 기반 이벤트 할당.
- **동적 할당 없음**: 모든 객체와 스택은 사용자가 정적으로 준다.

## 검증 상태 (중요)

| 항목 | 상태 |
|------|------|
| 커널, 동기화 객체, 프레임워크 로직 | PC 시뮬레이션 포트에서 1/2/4/16코어 테스트 통과 (`make test`) |
| Cortex-M3 포트 | `arm-none-eabi-gcc`로 컴파일과 링크만 확인 (`make arm`) |
| 실제 하드웨어 동작 | **미검증.** 보드가 없어 실기에서 돌려 보지 못했다 |
| 보드 연결부 (`examples/smp_demo/board_stub.c`, `link.ld`) | **틀(template).** 레지스터 주소는 임시 값이다 |

실기 투입 전에 아래 "하드웨어 전제"를 SoC 설계와 반드시 대조해야 한다.

## 하드웨어 전제

1. 모든 코어가 같은 코드 이미지와 같은 RAM을 공유한다.
2. **전역 배타 모니터**: 커널 스핀락은 `LDREX/STREX`를 쓴다. 코어 간 상호 배제가 되려면 SoC 버스가 공유 RAM에 대해 전역 배타 모니터를 구현해야 한다. 없다면 하드웨어 락 레지스터 등으로 `kw_lock()`의 스핀락 부분을 바꿔야 한다 (`kernel/kw_internal.h`).
3. 코어마다 자기 NVIC와 SysTick이 있다. 모든 코어가 SysTick을 켠다. 시간 진행과 타이머는 `KW_CFG_TICK_CORE`(기본 0번)만 처리하고, 나머지 코어의 틱은 라운드로빈 계산에만 쓴다.
4. 코어 간 인터럽트(IPI): 다른 코어에 인터럽트를 거는 수단이 있어야 한다. 코어당 인터럽트 선 하나면 충분하다 (사유는 커널이 메모리로 전달).
5. 자기 코어 번호를 빠르게 읽을 수 있어야 한다 (레지스터 한 번 읽기 수준).
6. FPU 문맥은 저장하지 않는다 (Cortex-M3 기준).

## 디렉터리

```
include/kw/kw.h         커널 API
include/kw/kw_fw.h      이벤트 프레임워크 API
include/kw/kw_config.h  설정 기본값
kernel/                 스케줄러, 스레드, 시간, 동기화 객체, IPI/코어 간 호출
fw/                     이벤트 프레임워크
port/armv7m/            Cortex-M3 포트 (문맥 전환, 틱, 코어 시작)
port/sim/               PC 시뮬레이션 포트 (pthread)
tests/                  호스트 테스트
examples/smp_demo/      Cortex-M3 예제와 보드 연결부 틀
```

## 빌드

```
make test    # PC에서 1/2/4/16코어 테스트
make arm     # Cortex-M3 크로스 컴파일 (arm-none-eabi-gcc 필요)
```

## 내 SoC에 올리기

`port/armv7m/kw_board.h`의 함수 두 개와 시작 코드를 구현한다. `examples/smp_demo/board_stub.c`가 틀이다.

| 구현할 것 | 내용 |
|-----------|------|
| `kw_board_core_id()` | 호출한 코어의 번호 (0부터) |
| `kw_board_ipi_send(core)` | 대상 코어에 IPI 발생 |
| IPI 핸들러 | 인터럽트를 해제하고 `kw_ipi_isr()` 호출 |
| 리셋 경로 | 코어마다 별도 MSP 스택 지정. 0번 코어는 `.data/.bss` 초기화 후 `main()`, 나머지는 `kw_kernel_start()` 호출 |
| 벡터 테이블 | `PendSV_Handler`, `SysTick_Handler`(포트 제공), IPI 핸들러 연결 |
| 설정 | `KW_CFG_NUM_CORES`, `KW_CFG_CPU_HZ`, `KW_CFG_TICK_HZ` |

시작 순서:

```c
int main(void) {                 /* 0번 코어 */
    kw_kernel_init();
    /* 스레드, 액터 생성 */
    board_start_secondary_cores();
    kw_kernel_start();           /* 돌아오지 않음 */
}
void secondary_main(void) {      /* 나머지 코어 */
    kw_kernel_start();
}
```

## 커널 API 요약

대기 시간은 틱 단위이며 `KW_NO_WAIT`, `KW_FOREVER`, `KW_MS(ms)`를 쓸 수 있다.

| 분류 | 함수 | ISR에서 호출 |
|------|------|--------------|
| 스레드 | `kw_thread_create` `yield` `sleep` `sleep_until` `exit` `set_priority` `stack_unused` | 불가 (`create`, `set_priority` 제외) |
| 스레드 제어 | `kw_thread_suspend` `resume` `join` | `suspend`(다른 스레드), `resume` 가능 |
| 코어 이동 | `kw_thread_set_affinity` `get_affinity` `migrate` | 가능 (다른 스레드 대상) |
| 상태 조회 | `kw_thread_state` `get_info` `list`, `kw_cores_online` `kw_core_get_info` | 가능 |
| 코어 간 호출 | `kw_smp_call` | 불가 |
| 세마포어 | `kw_sem_init` `take` `give` | `give` 가능 |
| 뮤텍스 | `kw_mutex_init` `lock` `unlock` (재귀, 우선순위 상속) | 불가 |
| 이벤트 플래그 | `kw_evt_init` `set` `clear` `wait` (ANY/ALL, CLEAR) | `set` `clear` 가능 |
| 메시지 큐 | `kw_msgq_init` `send` `recv` | `KW_NO_WAIT`일 때 가능 |
| 메모리 풀 | `kw_pool_init` `alloc` `free` | 가능 |
| 타이머 | `kw_timer_init` `start` `stop` (콜백은 틱 ISR 문맥) | 가능 |

스레드 생성 시 `affinity`로 실행 가능한 코어를 비트마스크로 지정한다 (`KW_AFFINITY_ANY`, `KW_CORE(n)`).

```c
static kw_thread_t t;
static uint32_t stack[256];
kw_thread_create(&t, "ctrl", ctrl_main, NULL, stack, sizeof(stack),
                 5 /* 우선순위 */, KW_CORE(2) | KW_CORE(3));
```

## 이벤트에 의한 선점

세마포어, 뮤텍스, 이벤트 플래그, 메시지 큐, 액터 이벤트, 타이머로 더 급한 스레드가 깨어나면 타임 슬라이스를 기다리지 않고 선점한다. 스레드와 ISR 어느 쪽에서 신호해도 같다.

- 같은 코어: PendSV를 걸어 커널 호출 직후(ISR이면 ISR 종료 후) 전환한다.
- 다른 코어: `KW_IPI_RESCHED` IPI를 보내 그 코어가 전환한다.
- 우선순위가 **같으면** 선점하지 않고 타임 슬라이스 차례를 기다린다.
- 액터 하나는 이벤트를 끝까지 처리한다. 같은 액터에 온 이벤트는 현재 처리를 끊지 않고 큐에 쌓인다. 더 급한 **다른** 액터는 선점한다.
- `KW_CFG_KERNEL_IRQ_PRIO`보다 급한 인터럽트에서는 kw API를 부를 수 없으므로 이벤트도 보낼 수 없다.

## 스레드 상태

| 상태 | 뜻 | 들어가는 경로 |
|------|----|---------------|
| `READY` | 실행 가능, 코어를 기다림 | 생성, 깨어남, 선점당함, 슬라이스 소진 |
| `RUNNING` | 어느 코어에서 실행 중 | 스케줄러가 선택 |
| `BLOCKED` | 세마포어, 뮤텍스, 이벤트, 큐, join 대기 | 대기 호출 |
| `SLEEPING` | 시간만 기다림 (조회 시에만 구분) | `kw_thread_sleep` |
| `SUSPENDED` | `kw_thread_suspend`로 정지 | 실행 중이면 해당 코어가 즉시 내려놓음 |
| `DEAD` | 종료 | `kw_thread_exit` 또는 진입 함수 반환 |

- 대기 중인 스레드를 정지시키면 대기는 계속되고, 깨어나는 순간 `SUSPENDED`가 된다 (`suspend_pending`으로 표시).
- `kw_thread_join`은 대상의 문맥이 완전히 내려간 뒤에 반환하므로, 반환 후 스택과 TCB를 재사용해도 안전하다.
- `kw_thread_list`로 전체 스레드의 상태, 우선순위, 실행 코어, 허용 코어, 스택 여유, 전환 횟수, 코어 이동 횟수, 실행 틱을 한 번에 얻는다. 현황판이나 디버그 셸에 그대로 쓸 수 있다.

## 코어 이동

```c
kw_thread_migrate(&t, 3);                       /* 3번 코어에 고정 */
kw_thread_set_affinity(&t, KW_CORE(2) | KW_CORE(3));
kw_thread_migrate(NULL, 5);                     /* 자기 자신: 반환 시 이미 5번 코어 */
```

- 대상이 허용되지 않게 된 코어에서 실행 중이면 그 코어에 IPI를 보내 즉시 내려놓게 하고, 허용된 코어가 이어받는다.
- 준비 상태면 새로 허용된 코어 중 유휴이거나 덜 급한 일을 하는 코어가 바로 가져간다.
- 지정하지 않아도 스케줄러는 부하에 따라 스레드를 코어 사이로 옮긴다 (`migrations`로 횟수 확인).

## IPI

코어당 하드웨어 인터럽트 선 하나를 쓰고, 사유는 코어별 대기 비트로 전달한다 (`kernel/kw_smp.c`).

| 사유 | 동작 | 쓰이는 곳 |
|------|------|-----------|
| `KW_IPI_RESCHED` | 대상 코어가 스케줄러를 다시 돌림 | 다른 코어의 스레드 깨우기, 선점, 정지, 코어 이동 |
| `KW_IPI_CALL` | 대상 코어가 지정 함수를 실행 | `kw_smp_call` |

```c
static void flush_cache(void *arg) { /* 코어별 레지스터 설정 등 */ }
kw_smp_call(KW_AFFINITY_ANY, flush_cache, NULL);   /* 모든 코어에서 실행 후 반환 */
```

보드 쪽에서는 `kw_board_ipi_send(core)`와, 인터럽트를 해제한 뒤 `kw_ipi_isr()`를 부르는 핸들러만 구현하면 된다.

## 이벤트 프레임워크

액터는 이벤트를 한 번에 하나씩 끝까지 처리하므로, 액터 내부 데이터에는 락이 필요 없다. 액터끼리는 이벤트로만 통신한다.

```c
enum { SIG_START = KW_SIG_USER, SIG_TIMEOUT };
typedef struct { kw_actor_t super; kw_tevent_t timer; } motor_t;

static int st_running(kw_actor_t *a, const kw_event_t *e);

static int st_idle(kw_actor_t *a, const kw_event_t *e) {
    switch (e->sig) {
    case SIG_START: return KW_TRAN(a, st_running);
    }
    return KW_IGNORED;
}
static int st_running(kw_actor_t *a, const kw_event_t *e) {
    motor_t *me = (motor_t *)a;
    switch (e->sig) {
    case KW_SIG_ENTRY: kw_tevent_arm(&me->timer, KW_MS(500), 0); return KW_HANDLED;
    case SIG_TIMEOUT:  return KW_TRAN(a, st_idle);
    }
    return KW_IGNORED;
}
```

- `kw_actor_post(actor, e)`: 한 액터에 전달. ISR에서 호출 가능.
- `kw_subscribe` / `kw_publish(e)`: 신호 번호 기준 발행/구독.
- `kw_event_new(size, sig)`: 풀에서 이벤트 할당. 전달이 끝나면 참조 계수로 자동 반환된다.
- `kw_tevent_arm(te, delay, period)`: 지연 또는 주기 이벤트.

## 설계 요점

- **커널 락 하나**: 인터럽트 차단 + 전역 스핀락 하나로 모든 커널 상태를 보호한다. 단순하고 검증하기 쉽지만, 16코어가 커널 호출을 매우 자주 하면 락 경합이 병목이 된다. 임계 구역은 짧게 유지했다.
- **문맥 전환 경쟁 방지**: 실행 중인 스레드는 준비 큐에 들어가지 않는다. 스레드가 대기에 들어가는 도중 다른 코어가 깨워도, 해당 코어가 문맥을 저장하기 전에는 다른 코어가 그 스레드를 가져갈 수 없다.
- **코어 선택**: 스레드가 준비되면 실행 가능한 코어 중 유휴 코어, 없으면 가장 낮은 우선순위를 돌리는 코어에 IPI를 보낸다.
- **스택 넘침 감지**: 문맥 전환 때 스택 바닥 표식을 확인하고 `kw_fatal_hook(1, thread)`를 부른다.
- **인터럽트 차단 방식**: 기본은 PRIMASK. `KW_CFG_KERNEL_IRQ_PRIO`를 주면 BASEPRI로 바꿔, 그보다 급한 인터럽트는 커널이 막지 않는다 (그 인터럽트에서는 kw API 호출 금지).

## 알려진 한계

- 실기 미검증 (위 표 참조).
- 준비 큐 탐색과 타임아웃 삽입은 스레드 수에 비례하는 시간이 든다. 스레드가 수백 개면 개선이 필요하다.
- 뮤텍스를 쥔 스레드를 정지시키면 그 뮤텍스를 기다리는 스레드도 함께 멈춘다. 커널이 막아 주지 않는다.
- `kw_smp_call`은 한 번에 하나씩 직렬로 처리된다. 대상 코어가 인터럽트를 오래 막고 있으면 그만큼 기다린다.
- 코어를 실행 중에 끄거나 켜는 기능(hotplug)은 없다.
- 틱 없는 저전력 모드(tickless)는 없다. 유휴 코어는 `WFI`로 대기하지만 틱마다 깬다.
- MPU 보호, 사용자/특권 모드 분리는 없다.
- 시뮬레이션에서는 문맥 전환이 커널 호출 지점에서만 일어난다. 임의 명령어 지점에서의 선점은 실기에서만 확인할 수 있다.
