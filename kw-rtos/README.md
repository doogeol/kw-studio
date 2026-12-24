# kw-rtos

멀티코어 Cortex-M3용 SMP 선점형 RTOS 커널과 이벤트 기반 프레임워크.

- **SMP**: 코어마다 준비 큐를 두고, 밀어내기(push)와 끌어오기(pull)로 균형을 맞춘다. 코어가 N개면 항상 우선순위가 가장 높은 N개 스레드가 실행된다. 코어 수는 1~32 (기본 16).
- **선점형 + 라운드로빈**: 우선순위 32단계(0이 최고). 같은 우선순위끼리는 타임 슬라이스로 돌아가며 실행한다.
- **이벤트 방식**: 액터(스레드 + 이벤트 큐 + 상태 기계), 발행/구독, 시간 이벤트, 풀 기반 이벤트 할당.
- **동적 할당 없음**: 모든 객체와 스택은 사용자가 정적으로 준다.

## 검증 상태 (중요)

| 항목 | 상태 |
|------|------|
| 커널, 동기화 객체, 프레임워크 로직 | PC 시뮬레이션 포트에서 1/2/4/16코어 테스트 통과 (`check` 타깃) |
| Cortex-M3 포트 | `arm-none-eabi-gcc`로 컴파일과 링크만 확인 (`arm` 타깃). M4, M7은 FPU 문맥 저장 없이 같은 포트로 빌드만 확인 |
| 링커 스크립트와 시작 규약 | Cortex-M0용 작은 시험 프로그램이 명령어 시뮬레이터(`scripts/kwemu`)에서 통과 (`check-emu` 타깃). Cortex-M3 시작 코드(`arch/arm/kw_arm_start.c`)는 같은 소스를 ARMv6-M으로 컴파일해서 돌린다. 벡터 표는 이미지마다 빌드할 때 검사한다 |
| Cortex-M0, RISC-V 커널 포트 | **아직 없다.** 두 CPU용으로는 공통 소스를 컴파일해 보기만 한다 (RISC-V는 컴파일러가 없으면 문법 검사만) |
| 실제 하드웨어 동작 | **미검증.** 보드가 없어 실기에서 돌려 보지 못했다 |
| 보드 연결부 (`soc/kwref_arm/`, `boards/ref_m3/`) | **틀(template).** 레지스터 주소는 임시 값이다 |

실기 투입 전에 아래 "하드웨어 전제"를 SoC 설계와 반드시 대조해야 한다.

## 하드웨어 전제

1. 모든 코어가 같은 코드 이미지와 같은 RAM을 공유한다.
2. **전역 배타 모니터**: 커널 스핀락은 `LDREX/STREX`를 쓴다. 코어 간 상호 배제가 되려면 SoC 버스가 공유 RAM에 대해 전역 배타 모니터를 구현해야 한다. 없다면 하드웨어 락 레지스터 등으로 `kw_lock()`의 스핀락 부분을 바꿔야 한다 (`kernel/kw_internal.h`). 이를 고르는 옵션 `KW_CFG_ATOMIC_BACKEND`는 **아직 효과가 없다.** 무엇을 골라도 이미지는 `LDREX/STREX`를 쓴다.
3. 코어마다 자기 NVIC와 SysTick이 있다. 모든 코어가 SysTick을 켠다. 시간 진행과 타이머는 `KW_CFG_TICK_CORE`(기본 0번)만 처리하고, 나머지 코어의 틱은 라운드로빈 계산에만 쓴다.
4. 코어 간 인터럽트(IPI): 다른 코어에 인터럽트를 거는 수단이 있어야 한다. 코어당 인터럽트 선 하나면 충분하다 (사유는 커널이 메모리로 전달).
5. 자기 코어 번호를 빠르게 읽을 수 있어야 한다 (레지스터 한 번 읽기 수준).
6. FPU 문맥은 저장하지 않는다 (Cortex-M3 기준).

## 디렉터리

```
include/kw/kw.h         커널 API
include/kw/kw_fw.h      이벤트 프레임워크 API
include/kw/kw_config.h  설정 옵션 표: 기본값, 범위, 설명
kernel/                 스케줄러, 스레드, 시간, 동기화 객체, IPI/코어 간 호출,
                        데이터 패싱(kw_ipc.c), 힙(kw_heap.c), 워크큐(kw_work.c)
arch/arm/               Cortex-M3 포트 (문맥 전환, 틱, 코어 시작)
arch/sim/               PC 시뮬레이션 포트 (pthread)
subsys/fw/              이벤트 프레임워크
subsys/module/          동적 모듈 로더
subsys/shell/           마이크로 쉘
subsys/fs/              파일 시스템 연결 계층, SPI NOR 드라이버, 파일 쉘 명령
third_party/littlefs/   littlefs v2.11.3 (외부 코드, BSD-3-Clause)
arch/common/            모든 이미지가 쓰는 링커 스크립트 틀 (image.ld.in)
arch/riscv/             RISC-V 자리 (문법 검사용 선언만 있다)
soc/<칩>/               칩: soc.cmake, 레지스터 정의(kw_soc.h), soc.c
boards/<보드>/          보드: board.cmake, 크기 한도(budgets.conf)
lib/libc/               이미지에 들어가는 문자열 함수
samples/smp_demo/       Cortex-M3 예제
samples/modhost/        모듈을 받는 펌웨어 예제
samples/modules/        예제 모듈 (드라이버, 앱)
boot/                   부트 이미지 자리 (지금은 넣으면 안 되는 심볼 목록만 있다)
tests/                  호스트 테스트, 도구와 빌드 시스템 테스트, 시뮬레이터에서 도는 시험 펌웨어
scripts/                설정, 크기, 명령어 검사, 보드 일괄 빌드, 모듈 변환 도구, Cortex-M0 시뮬레이터(kwemu)
cmake/                  빌드 논리 (툴체인, 컴포넌트와 이미지 함수, 설정 묶음)
doc/                    BUILD.md(빌드 설명서), OPTIONS.md(옵션 표)와 SIZES.md(크기 표)는 자동 생성
CMakeLists.txt          빌드 진입점. 소스 목록은 각 디렉터리의 CMakeLists.txt에 있다
CMakePresets.json       빌드 프리셋: host와 기준 보드마다 하나, 이름 뒤에 -make가 붙은 것은 Unix Makefiles용
```

## 빌드

CMake 3.21 이상, Python 3.12 이상, 호스트 C 컴파일러가 필요하다. 보드용 이미지에는 `arm-none-eabi-gcc`가 더 필요하다. Python 패키지는 필요 없다. 결과물은 모두 `build/` 아래에 생긴다. 자세한 설명은 [doc/BUILD.md](doc/BUILD.md)에 있다.

```sh
export CMAKE_BUILD_PARALLEL_LEVEL=2
cmake --preset host-make
cmake --build build/host-make --target check
cmake --build build/host-make --target arm
```

첫 줄은 동시에 돌릴 컴파일 수를, 둘째 줄은 호스트(PC 시뮬레이션) 빌드 트리 `build/host-make`를 정한다. 호스트 트리의 주요 타깃은 다음과 같다.

| 타깃 | 하는 일 |
|------|---------|
| `check` | 호스트 테스트 49개를 하나씩 실행: 1/2/4/16코어, 틱리스 1/4/16코어 |
| `arm` | `ref_m3` 보드의 이미지와 예제 모듈을 빌드하고 크기 표를 출력 (`arm-none-eabi-gcc` 필요) |
| `boards` | 모든 보드를 빌드하고 결과를 한 표로 출력 |
| `check-emu` | Cortex-M0 시뮬레이터의 자체 테스트와, 그 위에서 도는 시험 펌웨어 |
| `check-all` | 모든 테스트, 모든 보드, 크기 표 (몇 분 걸린다) |

보드 하나만 직접 빌드할 때는 다음과 같이 한다.

```sh
cmake --preset ref_m3-make
cmake --build build/ref_m3-make
cmake --build build/ref_m3-make --target size-report
```

- **Ninja**: Ninja가 있으면 이름에서 `-make`를 뺀 프리셋과 빌드 트리(`host`, `build/host`)를 쓴다. 더 빠르다.
- **빌드 트리 하나는 보드 하나**: 보드는 `KW_BOARD`, CPU 종류는 `KW_CPU`로 고르며, 만든 뒤에는 바꿀 수 없다. 바꾸려고 하면 오류로 멈추고 트리는 그대로 쓸 수 있다.
- **`arm`, `modules`, `boards`**: 호스트 트리에서 부르지만 결과는 `build/<보드>-make`에 생긴다. 직접 만든 보드 트리와 같은 곳이다. `arm`과 `modules`의 보드는 `KW_CROSS_BOARD`로 바꾼다 (기본 `ref_m3`).
- **설정**: 옵션은 `-DKW_CFG_이름=값`으로 준다. 이미지 하나에만 줄 때는 `-D<이미지>_KW_CFG_이름=값`이다. 이름이나 값이 틀리면 오류로 멈춘다. `CMAKE_C_FLAGS`로 옵션을 주면 거부한다. 모든 옵션은 [doc/OPTIONS.md](doc/OPTIONS.md)에 있다.
- **컴파일러 플래그**: 셸의 `CFLAGS`, `LDFLAGS`, `CMAKE_TOOLCHAIN_FILE`은 무시한다. 더할 플래그는 `-DCMAKE_C_FLAGS=...`로 준다.
- **ARM 툴체인**: `PATH`에서 찾는다. 없으면 트리를 처음 만들 때 `-DKW_CROSS_COMPILE=/path/to/bin/arm-none-eabi-`를 준다.
- **검사**: 보드용 이미지는 링크한 뒤 크기 한도, CPU에 없는 명령어, 링커가 버린 섹션을 검사한다. 하나라도 걸리면 빌드가 실패하고 `.bin`을 만들지 않는다.
- **크기**: 보드마다 잰 값은 [doc/SIZES.md](doc/SIZES.md)에 있다.

## 내 SoC에 올리기

칩은 `soc/<칩>/`, 보드는 `boards/<보드>/`에 넣는다. 있는 칩과 거의 같으면 차이만 적은 파생 칩을 만들고, 이 소스 트리 밖에 두어도 된다 ([doc/BUILD.md](doc/BUILD.md)의 "파생 칩과 보드").

`arch/arm/include/kw_board.h`의 함수 두 개를 구현한다. `soc/kwref_arm/soc.c`가 틀이다. 시작 코드는 `arch/arm/kw_arm_start.c`, 링커 스크립트는 `arch/common/image.ld.in`에 있다.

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
| 직접 알림 | `kw_thread_notify` `kw_thread_notify_wait` (스레드마다 알림 비트 32개, 객체 불필요) | `notify` 가능 |
| 읽기-쓰기 락 | `kw_rwlock_init` `read_lock` `write_lock` `unlock` (쓰는 쪽 우선) | 불가 |
| 스레드 추가 제어 | `kw_thread_abort` `wakeup` `set_data` `get_data`, `kw_sched_lock` `unlock` | `abort` `wakeup` 가능 |
| 조건 변수 | `kw_cond_init` `wait` `signal` `broadcast` | `signal` `broadcast` 가능 |
| 여러 객체 대기 | `kw_poll`, `kw_poll_signal_raise` `reset` | `raise` 가능 |
| 스핀락, 인터럽트 | `kw_spin_lock` `unlock`, `kw_irq_lock` `unlock`, `kw_is_in_isr` | 가능 |
| 원자 연산 | `kw_atomic_*` (`kw/kw_atomic.h`) | 가능 |
| 시간 | `kw_uptime_ms` `kw_busy_wait`, `kw_timer_status_get` `status_sync`, `kw_tick_next_timeout` `kw_tick_advance` | `status_sync` 제외 가능 |
| 힙 | `kw_heap_init` `alloc` `free` | `KW_NO_WAIT`일 때 가능 |
| 워크큐 | `kw_work_submit` `cancel`, `kw_dwork_schedule`, `kw_workq_flush`, `kw_sys_workq` (`kw/kw_work.h`) | `submit` `schedule` 가능 |

## 데이터 패싱

| 객체 | 전달 방식 | 특징 | ISR에서 넣기 |
|------|-----------|------|--------------|
| 메시지 큐 `kw_msgq` | 고정 크기 복사 | 꽉 차면 송신자 대기. `peek`, `purge` | `KW_NO_WAIT`일 때 가능 |
| 큐 / FIFO / LIFO `kw_queue` `kw_fifo` `kw_lifo` | 포인터 (복사 없음) | 크기 제한 없음. 항목의 첫 워드를 커널이 연결용으로 씀 | 가능 |
| 스택 `kw_stack` | 워드 값 | 고정 크기, 후입선출 | 가능 |
| 파이프 `kw_pipe` | 바이트 스트림 | 부분 읽기/쓰기, 쓰는 쪽은 다 쓸 때까지 대기 | `KW_NO_WAIT`일 때 가능 |
| 메일박스 `kw_mbox` | 가변 크기, 동기 | 수신자가 받아야 송신이 끝남. 상대 스레드 지정 가능 | 불가 |
| 링 버퍼 `kw_ring` | 바이트 | 락 없음. 생산자 하나, 소비자 하나 전용. 대기 없음 | 가능 |
| 액터 이벤트 | 풀 이벤트 포인터 | 발행/구독, 참조 계수 자동 반환 | 가능 |

`kw_poll`은 세마포어, 메시지 큐, 큐, 이벤트 플래그, poll 신호 중 하나라도 준비되면 깨어난다. 값을 가져가지는 않으므로 깨어난 뒤 `KW_NO_WAIT`로 꺼낸다.

```c
kw_poll_event_t ev[2];
kw_poll_event_init(&ev[0], KW_POLL_MSGQ, &rx_queue, 0);
kw_poll_event_init(&ev[1], KW_POLL_SEM, &stop_sem, 0);
kw_poll(ev, 2, KW_FOREVER);
if (ev[0].ready) kw_msgq_recv(&rx_queue, &msg, KW_NO_WAIT);
```

ISR에서 긴 작업을 미룰 때는 워크큐를 쓴다.

```c
static kw_work_t rx_work;
static void rx_handler(kw_work_t *w) { /* 스레드 문맥에서 실행 */ }
void UART_IRQHandler(void) { kw_work_submit(&kw_sys_workq, &rx_work); }
```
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

- **락 구조**: 락을 두 층으로 나눴다.
  - **객체 락**: 세마포어, 뮤텍스, 큐 같은 객체마다 자기 상태(개수, 소유자, 버퍼)를 지키는 락이 따로 있다.
  - **커널 락**: 스레드를 재우고 깨우는 일, 문맥 전환, 타임아웃에만 쓴다.

  아무도 기다리지 않는 객체에 대한 연산은 객체 락만 잡고 끝난다. 누군가를 재우거나 깨워야 할 때만 커널 락을 잡는다.

  | 연산 | 커널 락 |
  |------|---------|
  | 뮤텍스 잠금/해제 (경합 없을 때), 재귀 잠금 | 안 잡음 |
  | 세마포어, 메시지 큐, 큐/FIFO/LIFO, 스택, 파이프, 이벤트 플래그, 읽기-쓰기 락 (기다리는 스레드가 없을 때) | 안 잡음 |
  | 조건 변수 signal/broadcast (기다리는 스레드가 없을 때) | 안 잡음 |
  | 메모리 풀, 힙, 현재 시각, 틱 인터럽트 (할 일 없을 때) | 안 잡음 |
  | 스레드가 실제로 대기에 들어감, 대기 중인 스레드를 깨움 | 잡음 |
  | 문맥 전환, 타임아웃 만료, 우선순위 상속, 스레드 생성/종료/정지 | 잡음 |

  - 대기와 깨우기가 엇갈려 놓치지 않도록, 기다리려는 쪽은 객체의 대기자 수를 먼저 올린 뒤 상태를 마지막으로 확인하고, 상태를 바꾸는 쪽은 객체 락 안에서 대기자 수를 본다.
  - 락 순서는 항상 커널 락 → 객체 락이다. 객체 락만 잡은 상태에서 커널 락을 잡지 않는다.
  - 우선순위 상속은 스레드가 실제로 뮤텍스를 기다릴 때만 동작하므로, 경합 없는 잠금은 상속 처리를 거치지 않는다.
  - 객체 락만 쓰는 경로에서는 나중에 온 스레드가 줄 서 있던 스레드보다 먼저 받을 수 있다.
  - **남은 것**: 재우기와 깨우기 자체는 여전히 커널 락 하나를 거친다. 여러 코어가 동시에 서로를 재우고 깨우는 부하에서는 이 락이 경합 지점이다. 이것까지 없애려면 코어별 스케줄러 락이 필요하다.
- **문맥 전환 경쟁 방지**: 실행 중인 스레드는 준비 큐에 들어가지 않는다. 스레드가 대기에 들어가는 도중 다른 코어가 깨워도, 해당 코어가 문맥을 저장하기 전에는 다른 코어가 그 스레드를 가져갈 수 없다.
- **코어별 준비 큐**: 준비된 스레드는 한 코어의 큐에만 들어간다.
  - **자리 고르기**: 직전에 돌던 코어가 받을 수 있으면 거기로 간다 (캐시가 따뜻하다). 아니면 유휴 코어, 그다음은 가장 덜 급한 일을 하는 코어로 가고 IPI로 깨운다. 받을 코어가 없으면 직전 코어나 가장 짧은 큐에서 기다린다.
  - **끌어오기**: 코어가 다음 스레드를 고를 때 다른 코어의 큐에 더 급한 스레드가 있으면 가져온다.
  - **밀어내기**: 코어가 스케줄할 때마다 자기 큐에 남은 스레드 중 다른 코어가 지금 돌릴 수 있는 것을 넘긴다.
  - **시간 나누기**: 타임 슬라이스가 끝나면 다른 코어의 큐에서 같은 우선순위로 기다리는 스레드에게도 자리를 내준다.
  - 이 규칙들로 "스레드가 기다리는 동안, 그 스레드를 돌릴 수 있는 코어가 놀거나 덜 급한 일을 하지 않는다"가 유지된다.
- **스택 넘침 감지**: 문맥 전환 때 스택 바닥 표식을 확인하고 `kw_fatal_hook(1, thread)`를 부른다.
- **인터럽트 차단 방식**: 기본은 PRIMASK. `KW_CFG_KERNEL_IRQ_PRIO`를 주면 BASEPRI로 바꿔, 그보다 급한 인터럽트는 커널이 막지 않는다 (그 인터럽트에서는 kw API 호출 금지).

## 동적 모듈 (insmod / rmmod / lsmod)

펌웨어 이미지는 그대로 두고, 따로 빌드한 모듈을 실행 중에 RAM에 올려 실행한다. 모듈 파일(`.kwm`)은 ELF가 아니라 다음만 담은 작은 바이너리다.

| 구성 | 크기 | 내용 |
|------|------|------|
| 헤더 | 32바이트 | 매직, 커널 빌드 ID, 이미지/BSS 크기, 재배치 개수, CRC32 |
| 이미지 | 가변 | 코드, 상수, 초기값 있는 데이터 |
| 재배치 표 | 항목당 2바이트 | 로드 주소를 더해야 하는 워드의 위치 |

예제 드라이버는 ELF 11,648바이트가 `.kwm` 428바이트가 된다.

**동작 원리**

- 모듈은 주소 0 기준으로 링크한다. 모듈 내부 참조는 PC 상대 주소이거나 재배치 표에 오른 32비트 워드라서 **어느 주소에 올려도 실행된다.**
- 커널 함수는 펌웨어 ELF의 주소로 직접 호출한다 (`--just-symbols`). 심볼 이름을 싣지 않으므로 파일이 작다.
- 대신 모듈은 **그 펌웨어 이미지 전용**이다. 빌드 ID는 펌웨어의 모든 전역 심볼 이름과 주소의 CRC라서, 함수 하나라도 주소가 바뀌면 ID가 달라지고 로더가 `KW_EVERSION`으로 거부한다.
- 로더는 CRC, 크기, 재배치 범위, 진입 함수 주소를 검사한 뒤에만 실행한다.

**두 종류**

| 종류 | 선언 | 수명 |
|------|------|------|
| 상주 모듈 (드라이버) | `KW_MODULE(name, version, init, exit)` | 로드 시 `init()`, `kw_mod_unload` 시 `exit()`. 그 사이 계속 상주 |
| 앱 | `KW_APP(name, version, main, stack, prio)` | `main()`이 자기 스레드에서 실행되고, 반환하면 메모리 회수 |

```c
/* 모듈 소스 */
static int my_init(void) { return demo_dev_register(&ops); }
static void my_exit(void) { demo_dev_unregister(&ops); }
KW_MODULE("mydrv", 1, my_init, my_exit);
```

```c
/* 펌웨어 쪽 */
kw_mod_init(arena, sizeof(arena), build_id);
kw_mod_load(file, size, NULL);          /* insmod, 또는 앱 실행 */
kw_mod_list(status, 8);                 /* lsmod */
kw_mod_unload("mydrv");                 /* rmmod */
```

UART처럼 조각으로 들어오는 경우 `kw_mod_load_begin` / `write` / `end`를 쓴다. 파일을 따로 저장하지 않고 받은 바이트를 바로 최종 위치에 쓴다.

**빌드**

```sh
cmake --build build/host-make --target modules
python3 scripts/kwmod.py info build/ref_m3-make/samples/modules/hello_drv.kwm
cmake --build build/host-make --target test-modules-unicorn
```

`modules`는 펌웨어(`modhost`)와 예제 모듈을 `build/ref_m3-make/samples/`에 만든다. `test-modules-unicorn`은 그것을 Cortex-M3 에뮬레이터에서 로드하고 실행하며, Python 패키지 `unicorn`이 필요하다 (`pip install unicorn`).

모듈 도구(`kwmod.py`)와 `test-modules-unicorn`를 돌릴 파이썬은 `KW_PYTHON`으로 정한다 (예: `-DKW_PYTHON=/home/me/venv/bin/python`). 프로그램 이름이나 절대 경로를 준다.

모듈 컴파일 옵션은 `-mlong-calls -mword-relocations`가 필수다. 펌웨어는 `--gc-sections` 없이 링크해야 모듈이 쓸 커널 함수가 빠지지 않는다. 전체 옵션은 `cmake/module.cmake`(모듈)와 `samples/modhost/CMakeLists.txt`(펌웨어)를 참고한다.

**검증 범위**

- 에뮬레이터(Unicorn)에서 실제 ARM 기계어로 확인: 서로 다른 5개 주소에 로드, 데이터/BSS/포인터 표/함수 포인터 표, 모듈에서 커널 호출, insmod/rmmod/lsmod, 참조 중 rmmod 거부, 조각 로드, 메모리 반환, 손상되거나 다른 커널용 이미지 거부.
- 확인하지 못한 것: 에뮬레이터에는 인터럽트가 없어 스케줄러가 돌지 않는다. 앱 스레드는 테스트 스크립트가 대신 실행했다. **앱 종료 후 자동 회수와 실행 중인 앱의 rmmod는 실기에서 확인이 필요하다.**

**제한**

- 모듈은 RAM에서 실행된다. 모듈 영역(`kw_mod_init`에 준 메모리)이 실행 가능해야 한다.
- 모듈끼리 심볼을 직접 주고받을 수 없다. 펌웨어가 제공하는 등록 함수를 거친다 (`samples/modhost`).
- 모듈 이미지는 256KB까지.
- 서명 검증은 없다. CRC는 손상만 잡는다. 신뢰할 수 없는 경로로 받는 모듈은 실행 전에 서명을 따로 확인해야 한다.
- C++ 전역 생성자(`.init_array`)는 지원하지 않는다.

## 마이크로 쉘

UART 같은 문자 스트림 위에서 도는 작은 명령줄이다 (`kw/kw_shell.h`, 코드 약 4.9KB).

```
kw> ps
ID       NAME         STATE     PRI CPU AFFINITY STACK-FREE SWITCHES TICKS
20000a10 worker       running    20   3 0000ffff        412     1840 5210
20000b58 shell        running     6   0 0000ffff       2104      312 4
kw> taskset worker 0x3
ok
kw> insmod 428
send 428 bytes
ok
kw> lsmod
NAME            VER TYPE   STATE   REFS ADDRESS  SIZE
hello             3 driver live       0 20002308 408
```

| 명령 | 내용 |
|------|------|
| `help` | 명령 목록 (등록된 명령 포함) |
| `ps` | 스레드 목록: 상태, 우선순위, 코어, 허용 코어, 스택 여유, 전환 횟수, 실행 틱 |
| `cores` | 코어별 상태, 실행 중인 스레드, 전환 횟수, 유휴 비율 |
| `kill` `suspend` `resume` `<스레드>` | 스레드 종료, 정지, 재개 |
| `prio <스레드> <n>` | 우선순위 변경 |
| `taskset <스레드> <마스크>` | 허용 코어 변경 (코어 이동) |
| `uptime` | 가동 시간 |
| `lsmod` | 로드된 모듈과 남은 모듈 메모리 |
| `insmod <크기> [인자]` | 모듈 로드 또는 앱 실행. 명령 뒤에 `.kwm` 파일을 그대로 보낸다 |
| `rmmod <모듈>` | 모듈 언로드, 실행 중인 앱 중단 |
| `echo` | 인자 출력 |

`<스레드>`는 이름이나 `ps`가 보여 주는 ID다. 커널이 현재 목록에 가진 스레드만 대상이 되므로 잘못된 ID는 거부된다.

**붙이는 방법**: 입출력 함수 두 개만 준다.

```c
static int uart_getc(void *ctx, uint32_t timeout) { /* 한 바이트, 시간 초과면 음수 */ }
static void uart_putc(void *ctx, char c) { /* 한 바이트 송신 */ }

static kw_shell_t shell;
static uint32_t shell_stack[512];
kw_shell_io_t io = { uart_getc, uart_putc, NULL };
kw_shell_init(&shell, &io);
kw_shell_start(&shell, shell_stack, sizeof(shell_stack), 6);
```

스레드 없이 쓰려면 `kw_shell_feed(&shell, c)`로 받은 바이트를 직접 넣는다.

**명령 추가**: 펌웨어와 모듈 모두 가능하다. 모듈은 `exit()`에서 반드시 해제한다 (`samples/modules/shellcmd_drv.c`).

```c
static int cmd_led(kw_shell_t *sh, int argc, char **argv) {
    kw_shell_printf(sh, "led %s\n", argc > 1 ? argv[1] : "?");
    return KW_OK;
}
static kw_shell_cmd_t led = { "led", "<on|off>  LED 제어", cmd_led, 0 };
kw_shell_register(&led);
```

**편집 기능**: 백스페이스, Ctrl-C(줄 취소), 위/아래 화살표(최근 4줄). 탭 완성, 줄 중간 편집, 파이프, 따옴표는 없다.

**insmod 전송**: `insmod <크기>` 뒤의 바이트는 모두 파일로 취급한다. 3초간 입력이 없으면 전송을 취소하고 명령 모드로 돌아온다. PC 쪽에서는 명령 한 줄을 보낸 뒤 `.kwm` 파일을 그대로 쓰면 된다.

**주의**: 쉘에는 인증이 없다. `kill`, `insmod`를 누구나 쓸 수 있으므로 양산 제품의 외부 포트에 그대로 노출하면 안 된다.

## 파일 시스템 (littlefs)

SPI 플래시 등에 파일을 저장한다. 파일 시스템 본체는 [littlefs](https://github.com/littlefs-project/littlefs) v2.11.3을 `third_party/littlefs`에 그대로 넣었고 (BSD-3-Clause, 수정 없음), kw-rtos 쪽은 연결 계층이다 (`kw/kw_fs.h`).

- **전원 차단 안전**: 파일을 쓰다 전원이 끊겨도 재부팅하면 이전 내용이나 새 내용 중 하나가 온전히 남는다.
- **마모 평준화**, 디렉터리, 임의 위치 읽기/쓰기.
- **동적 할당 없음**: 버퍼는 `kw_fs_t`, `kw_file_t` 안에 있다.
- **스레드 안전**: 파일 시스템마다 뮤텍스 하나로 보호한다.

```c
static kw_spinor_t nor = { .select = spi_cs, .xfer = spi_xfer, .ctx = &spi1 };
static kw_fs_t fs;

kw_spinor_init(&nor, 0);                    /* JEDEC ID로 용량 인식 */
kw_fs_mount(&fs, &nor.dev, 1);              /* 포맷 안 된 칩이면 포맷 */
kw_fs_write_file(&fs, "/cfg", &cfg, sizeof(cfg));
kw_fs_load_modules(&fs, "/mod");            /* 부팅 시 /mod/*.kwm 자동 로드 */
kw_fs_shell_init(&fs);                      /* 쉘에 ls, cat 등 추가 */
```

| 구성 | 내용 |
|------|------|
| 파일 API | `kw_fs_open` `read` `write` `seek` `size` `sync` `close`, `kw_fs_read_file` `write_file` |
| 이름 API | `kw_fs_remove` `rename` `mkdir` `stat` `opendir` `readdir` `closedir` `usage` |
| SPI NOR 드라이버 | `kw_spinor_init`: 표준 JEDEC 명령(읽기 03h, 페이지 쓰기 02h, 4KB 섹터 지우기 20h), 3바이트 주소, 16MB까지. SPI 전송 함수와 칩 선택 함수만 주면 된다 |
| RAM 디스크 | `kw_ramdisk_init`: 테스트용 |
| 다른 저장 장치 | `kw_blockdev_t`에 읽기, 쓰기, 지우기 함수를 채우면 된다 (내장 플래시 등) |
| 모듈 연동 | `kw_fs_load_module(fs, path, arg)`, `kw_fs_load_modules(fs, dir)` |

쉘 명령 (`kw_fs_shell_init` 호출 시 추가):

| 명령 | 내용 |
|------|------|
| `ls [dir]` `cat <file>` `rm <path>` `mv <a> <b>` `mkdir <dir>` `df` | 일반 파일 조작 |
| `put <file> <size>` | 파일 받기. 명령 뒤에 내용을 그대로 보낸다 |
| `load <file.kwm> [arg]` | 파일에서 모듈 로드 또는 앱 실행 |

```
kw> put /mod/hello.kwm 428
send 428 bytes
ok
kw> load /mod/hello.kwm
ok
```

**빌드**: `lfs.c`와 `kw/kw_fs.h`를 포함하는 모든 파일에 같은 littlefs 옵션을 줘야 한다. 다르면 구조체 크기가 어긋난다. 옵션은 `include/kw/kw_config.h`에만 있다. CMake 빌드는 그 헤더를 모든 파일(`lfs.c` 포함)에 강제로 포함시키고, 옵션이 빠지면 `kw/kw_fs.h`가 컴파일을 멈춘다.

**크기** (Cortex-M3, `-Os`): littlefs 약 16.1KB, 연결 계층과 드라이버 약 2.0KB, 쉘 명령 약 2.0KB. RAM은 파일 시스템당 약 0.4KB, 열린 파일당 약 0.2KB.

**검증**

- 호스트: RAM 디스크와 **SPI NOR 칩 모델** 위에서 파일/디렉터리 조작, 20KB 파일, 재마운트, 디스크 가득 참과 복구, 4개 스레드 동시 사용. 칩 모델은 "쓰기 허용 없이 쓰기", "지우지 않은 곳에 쓰기", "페이지 경계 넘기"를 위반으로 세는데 0건이었다.
- 전원 차단: 파일을 교체하는 도중 플래시 동작 17개 지점마다 전원을 끊고 재부팅했다. 매번 포맷 없이 마운트되고, 파일은 이전 내용 그대로였으며, 다른 파일도 온전했다.
- 에뮬레이터: 쉘로 파일 올리기, `ls`/`cat`/`mv`/`rm`, 파일에서 모듈 로드, 재부팅 후 자동 로드, 디스크 가득 참.
- **확인하지 못한 것**: 실제 SPI 플래시 칩. 칩 모델은 바쁨 상태(지우기 약 50ms)를 흉내 내지 않고, 칩마다 다른 보호 비트나 4바이트 주소 모드도 다루지 않는다.

**제한**

- 파일을 닫거나 `kw_fs_sync`를 해야 내용이 플래시에 확정된다.
- 닫은 파일 핸들을 다시 쓰거나 같은 핸들을 두 번 여는 실수는 막아 주지 않는다 (littlefs의 검사를 크기 때문에 껐다).
- 파일 이름은 63자까지.
- littlefs는 스택을 많이 쓴다. 파일 시스템을 부르는 스레드(쉘 포함)는 스택을 2KB 이상 잡는다. 정확한 필요량은 실기에서 `ps`의 STACK-FREE로 확인한다.
- 지우기를 기다리는 동안 기본 동작은 `kw_thread_yield` 반복이라 우선순위가 낮은 스레드는 그동안 못 돈다. `wait` 함수에 `kw_thread_sleep(1)`을 넣으면 해결된다.

## 틱리스, 시간, CPU 사용 시간

**틱리스** (`KW_CFG_TICKLESS=1`)

- 시간은 모든 코어가 공유하는 시계에서 읽는다. 할 일이 없는 코어는 주기 틱을 끄고 잔다.
- 가장 가까운 타임아웃 시각에 일회성 알람을 걸어 둔다. 모든 코어가 자고 있어도 알람이 깨운다.
- 스레드를 돌리는 코어만 주기 틱을 받는다 (타임 슬라이스용).
- **보드가 두 가지를 제공해야 한다** (`arch/arm/include/kw_board.h`): 모든 코어가 같은 값을 읽는 카운터 `kw_board_clock_cycles()`와 일회성 알람 `kw_board_alarm_set()`. 코어마다 따로 있는 SysTick만으로는 코어 간 시간을 맞출 수 없어서 틱리스를 쓸 수 없다. 기본값은 꺼짐이다.

**시간**: `kw_time_us()`는 부팅 후 마이크로초를 돌려준다. 해상도는 보드 시계를 따른다. 공유 시계가 없으면 틱 단위(기본 1ms)다.

**CPU 사용 시간**: 문맥 전환 때마다 코어의 사이클 카운터(Cortex-M3의 DWT)로 스레드별 실행 시간을 잰다. `kw_thread_get_info`의 `run_us`와 쉘 `ps`의 CPU-MS 열에 나온다. 실행 중인 스레드는 마지막 전환이나 슬라이스 종료 시점까지만 반영된다. SoC에 DWT가 없으면 0으로 나온다.

## 폴트 처리와 스택 가드

**폴트 처리기** (`kw/kw_fault.h`): HardFault, MemManage, BusFault, UsageFault를 포트가 받아 원인, 스레드, 코어, 레지스터를 `kw_fault_info_t`에 담는다.

```c
int kw_fault_hook(const kw_fault_info_t *info) {       /* 재정의 */
    kw_fault_print(info, uart_putc, NULL);
    return KW_FAULT_KILL_THREAD;    /* 복구 가능하면 그 스레드만 종료 */
}
```

```
*** MemManage: data access violation
  thread worker  core 03  (thread can be killed)
  pc 00001234  lr 00000a51  sp 20001f80  psr 61000000
  cfsr 00000082  hfsr 00000000  address dead0000
```

- 기본 동작은 정지다. `KW_FAULT_KILL_THREAD`를 돌려주면 폴트를 낸 스레드만 종료하고 시스템은 계속 돈다. 모듈이나 앱이 잘못된 주소를 건드려도 커널이 살아남는다.
- 인터럽트 핸들러 안이거나 커널 임계 구역 안에서 난 폴트는 복구하지 않는다.
- 종료된 스레드가 쥐고 있던 뮤텍스는 풀리지 않는다.
- 마지막 폴트는 `kw_last_fault`에 남는다.

**MPU 스택 가드** (`KW_CFG_MPU_STACK_GUARD=1`): 문맥 전환 때마다 실행할 스레드의 스택 바닥 근처 32바이트를 쓰기 금지로 건다. 스택이 넘치는 순간 폴트가 나고 "stack overflow"로 보고된다. MPU가 없는 SoC에서는 자동으로 건너뛴다. 한 번에 32바이트 넘게 건너뛰는 넘침은 못 잡으므로, 문맥 전환 때의 표식 검사도 그대로 둔다.

## Zephyr 대비 구현하지 않은 것

| 항목 | 이유 |
|------|------|
| 사용자 모드, 시스템 콜, 메모리 도메인 | MPU 설정이 SoC마다 달라 보드 없이 검증할 수 없다 |
| 전원 관리 | 하드웨어 의존 |
| 협력형 우선순위, EDF, 메타 IRQ | 선점형 우선순위와 `kw_sched_lock`으로 대체 |
| futex, 스레드 로컬 저장소, errno, `SYS_INIT`, 트레이싱 | 필요할 때 추가 |

## 알려진 한계
- 64비트 나눗셈을 쓰므로 링크 시 `libgcc`가 필요하다 (`-lgcc`).
- 힙은 커널 락을 잡은 채 빈 블록 목록을 훑는다. 단편화가 심하면 인터럽트 지연이 늘어난다. 실시간 경로에서는 메모리 풀(`kw_pool`)을 쓴다.
- `kw_thread_abort`는 대상이 쥔 뮤텍스를 풀어 주지 않는다.
- `kw_busy_wait`는 보정된 루프라 정확하지 않다.

- 실기 미검증 (위 표 참조).
- 타임아웃 삽입은 대기 중인 스레드 수에 비례하는 시간이 든다. 스레드가 수백 개면 개선이 필요하다.
- 객체 상태는 객체별 락으로 나눴지만, **스레드를 재우고 깨우는 일과 문맥 전환은 커널 락 하나**를 거친다. 코어별 스케줄러 락으로 나누는 것이 남은 단계다.
- 뮤텍스를 쥔 스레드를 정지시키면 그 뮤텍스를 기다리는 스레드도 함께 멈춘다. 커널이 막아 주지 않는다.
- `kw_smp_call`은 한 번에 하나씩 직렬로 처리된다. 대상 코어가 인터럽트를 오래 막고 있으면 그만큼 기다린다.
- 코어를 실행 중에 끄거나 켜는 기능(hotplug)은 없다.
- 틱 없는 저전력 모드(tickless)는 없다. 유휴 코어는 `WFI`로 대기하지만 틱마다 깬다.
- MPU 보호, 사용자/특권 모드 분리는 없다.
- 시뮬레이션에서는 문맥 전환이 커널 호출 지점에서만 일어난다. 임의 명령어 지점에서의 선점은 실기에서만 확인할 수 있다.
