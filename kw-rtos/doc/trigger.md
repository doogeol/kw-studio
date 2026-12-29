# 트리거: 프레임에 맞춰 일하기

Kairos Works의 kw-rtos에서 화면의 수직 동기(vsync)처럼 되풀이되는 신호에 맞춰 일을 시키는 방법이다. 카이로스(kairos)는 "알맞은 때"라는 뜻이다. 트리거(`kw_trig_t`, `kw/kw_trig.h`)는 프레임 번호를 세고, 번호마다 정해진 일을 정해진 순서로 실행한다.

120Hz와 240Hz에서 수직 블랭킹 안에 설정을 끝내는 실습은 [코어 고정, 긴급 선점과 VSYNC](scheduling-vsync.md)에 있다.

- [무엇을 쓸까](#무엇을-쓸까)
- [1분 안에 돌려 보기](#1분-안에-돌려-보기)
- [프레임 하나의 순서](#프레임-하나의-순서)
- [켜기](#켜기)
- [상시 목록](#상시-목록)
- [작업 하나 예약하기](#작업-하나-예약하기)
- [매 프레임 도는 작업](#매-프레임-도는-작업)
- [여러 가지를 한 프레임에](#여러-가지를-한-프레임에)
- [놓친 일](#놓친-일)
- [기다리기](#기다리기)
- [모듈에서 쓰기](#모듈에서-쓰기)
- [걸리는 시간과 크기](#걸리는-시간과-크기)
- [잘 안 될 때](#잘-안-될-때)
- [하지 않는 것](#하지-않는-것)

이 문서의 소스는 모두 트리 안의 파일에서 옮긴 것이다. 빌드가 그 파일을 컴파일하고 실행해서 출력을 견준다 (`tests/doc/snip/trig.c`).

## 무엇을 쓸까

| 하려는 일 | 고를 것 |
|------|------|
| 프레임마다, 또는 몇 프레임 뒤에 정확히 그 프레임에서 할 일 | 트리거 |
| 몇 밀리초 뒤에 할 일 | `kw_timer_start()`. 프레임 수는 시간이 아니다. 주사율이 바뀌거나 신호가 멈추면 함께 바뀐다 |
| 인터럽트에서 넘기는 긴 일, 프레임과 상관없음 | 워크 큐 `kw_work_submit()` |
| 여러 곳에 알리는 사건 | 액터의 `kw_publish()` |

일은 두 군데에 적는다.

| | 상시 목록 `kw_trig_set_t` | 작업 `kw_trig_job_t` |
|------|------|------|
| 누가 | 애플리케이션이 장면마다 하나 | 스레드, 인터럽트 처리기, 드라이버, 모듈 |
| 어디에 | `const` 배열. 플래시에 둘 수 있다 | 올리는 쪽의 구조체, 하나에 40바이트 |
| 바꾸기 | 통째로, 프레임과 프레임 사이에서 | 아무 때나 올리고 취소한다 |

## 1분 안에 돌려 보기

예제 `samples/trig_vsync`는 화면 하나를 흉내 낸다. 장면마다 목록이 있고, 붙여 둔 작업 열 개와 한 프레임에만 도는 작업 몇 개가 함께 돈다. QEMU가 있으면 Cortex-M3 기계어로 돌린다 ([qemu.md](qemu.md)).

```sh
python3 scripts/kw build qemu_m3 -t trig_vsync
python3 scripts/kw run qemu_m3 trig_vsync            # 끝내기: Ctrl-C
```

Arm 컴파일러 없이 컴퓨터에서 바로 돌릴 수도 있다.

```sh
cmake --preset host-make
cmake --build build/host-make --target sample_trig_vsync_1
build/host-make/tests/doc/sample_trig_vsync_1
```

<!-- from samples/trig_vsync/expected.txt -->
```text
frame  ISR stage   soft stage   thread  work
    1  ABC01234    abcde56789   *       *
    2  ABC01234    abcde56789   *       *
    3  ABC!01234   abcde56789   *       *
    4  ABCm01234   abcde56789M  *       *
    5  ABC01234    abcde56789   *       *
    6  TN01234     nog56789     *       *
    7  N01234      nog56789     *       *
    8  N01234      nog56789     *       *
    9  N?01234     no56789      *       *
   10  N01234      no56789      *       *
   11  N01234      no5678       *       *
   12  N01234      no5678       *       *
post for frame 7 in frame 7: too late
post for two frames later: result 0, frame 9
cancel of job 9: removed, does not run from frame 11 on
missed: 0
```

글자 하나가 함수 하나다. 대문자와 소문자는 목록의 함수, 숫자는 붙여 둔 작업이다. 프레임 3의 `!`는 한 번만 도는 작업이고, 프레임 4의 `m`은 같은 프레임의 soft 단계에 `M`을 올렸다. 프레임 6에서 장면이 바뀐다. 그 장면의 표를 쓰는 `T`가 맨 먼저, 세 프레임 동안 도는 `g`가 같은 프레임에 시작한다.

## 프레임 하나의 순서

신호의 인터럽트 처리기가 `kw_trig_fire()`를 부르면 프레임 번호가 1 늘고 다음 순서로 실행된다. 첫 프레임은 1번이다.

1. **ISR 단계.** `kw_trig_fire()` 안, 곧 인터럽트 안이다. 순서는 `KW_TRIG_F_FIRST` 작업, 목록의 앞 `n_hard`개, 나머지 작업이다.
2. **soft 단계.** 다른 인터럽트 처리기가 끝난 뒤, 스레드보다 먼저 돈다. 순서는 같다. `KW_TRIG_F_FIRST` 작업, 목록의 뒤 `n_soft`개, 나머지 작업이다.
3. **스레드.** ISR 단계에서 깨운 스레드와 워크 큐가 우선순위대로 돈다. 코어가 여럿이면 다른 코어의 스레드는 soft 단계와 함께 돌 수 있다.

같은 자리의 작업끼리는 줄에 들어온 순서다. 되풀이하는 작업은 한 번 돌 때마다 줄에 다시 들어간다.

| 모드 | 하는 일 | 단계 | 알맞은 일 |
|------|------|------|------|
| `KW_TRIG_ISR` | `fn`을 부른다 | ISR | 이 프레임에 써야 하는 레지스터 |
| `KW_TRIG_SOFT` | `fn`을 부른다 | soft | 수백 마이크로초까지의 계산. 다른 인터럽트가 끼어들 수 있다 |
| `KW_TRIG_NOTIFY` | `kw_thread_notify()` | ISR | 기다릴 일이 있는 스레드를 깨운다 |
| `KW_TRIG_SEM` | `kw_sem_give()` | ISR | 위와 같다 |
| `KW_TRIG_WORK` | `kw_work_submit()` | ISR | 급하지 않고 오래 걸리는 일 |

`fn`은 두 단계 모두 인터럽트 문맥이다. 기다릴 수 없다.

`kw_trig_fire()`가 불리는 순간이 그 프레임의 마감이다. 그 뒤에 그 프레임으로 올린 작업은 `KW_ELATE`로 거절된다. 작업이 부탁한 것과 다른 프레임에서 조용히 도는 일은 없다. 예외가 하나 있다. SOFT 작업은 그 프레임의 ISR 단계가 도는 동안에도 받는다 ([아래](#매-프레임-도는-작업)).

## 켜기

컴포넌트 `trig`와 옵션이 필요하다.

<!-- from samples/trig_vsync/CMakeLists.txt: image -->
```cmake
kw_add_image(trig_vsync COMPONENTS kernel work trig arch arch_kernel arch_common soc board boot libc crc fmt print
             SOURCES main.c vsync.c DT_DEVICES early DT_OVERLAYS ${soc}.overlay.dts
             CONFIG KW_CFG_TRIG=1 KW_CFG_TRIG_SOFT=1 KW_CFG_HANDLER_STACK_SIZE=1024)
```

`${soc}.overlay.dts`는 예제가 칩마다 하나씩 둔 디바이스트리 조각이다. 자기 보드라면 `board.dts`에 적고 `DT_OVERLAYS`를 뺀다.

| 옵션 | 뜻 |
|------|------|
| `KW_CFG_TRIG=1` | 트리거. 끄면 이미지는 1바이트도 커지지 않는다 |
| `KW_CFG_TRIG_SOFT=1` | soft 단계. 아무 하드웨어도 쓰지 않는 인터럽트 선이 하나 필요하다. 0이면 SOFT 작업은 `KW_ENOTSUP`이고 목록의 `n_soft`는 0이어야 한다 |
| `KW_CFG_TRIG_STATS=1` | 걸린 시간과 놓친 수를 `stats`에 센다 (`kw_trig_stats_t`) |
| `KW_CFG_TRIG_HORIZON=2400` | 몇 프레임 앞까지 예약할 수 있나. 240 Hz에서 10초다. 늘려도 RAM은 그대로다 |
| `KW_CFG_HANDLER_STACK_SIZE` | soft 단계의 선은 처리기가 겹치는 층을 하나 늘린다. 모자라면 빌드가 멈추고 필요한 크기를 알려 준다 |

선은 디바이스트리에 적는다. 라벨 `trig_soft`는 정해진 이름이고, 신호가 오는 선은 마음대로 부른다. 다음은 화면이 없는 QEMU 보드에서 타이머의 선을 빌리는 예다.

<!-- from samples/trig_vsync/mps2.overlay.dts: lines -->
```dts
/delete-node/ &timer1;

/ {
	soc {
		vsync: timer@40001000 {
			compatible = "arm,cmsdk-timer";
			reg = <0x40001000 0x1000>;
			interrupts = <9 3>;
		};

		trig_soft: trig-soft {
			compatible = "kw,trig-soft";
			interrupts = <30 7>;	/* less urgent than vsync, the least urgent of all */
		};
	};
};
```

`trig_soft`의 우선순위 숫자는 `kw_trig_fire()`를 부르는 선보다 커야 한다(덜 급해야 한다). 칩에서 가장 덜 급한 단계가 가장 좋다. 코어가 여럿이면 코어 사이 인터럽트와 같게 한다 ([devicetree.md](devicetree.md#인터럽트)). 남는 선이 없는 칩에서는 `KW_CFG_TRIG_SOFT=0`으로 두고, 그 일을 NOTIFY로 깨운 급한 스레드에 맡긴다.

트리거 하나를 만든다.

<!-- from tests/doc/snip/trig.c: trigger -->
```c
static void on_miss(const kw_trig_ctx_t *c, int reason);

static kw_workq_t display_wq;
static kw_trig_t vsync;
static const kw_trig_cfg_t vsync_cfg = {
    .name = "vsync",                    /* modules look for it with kw_trig_find() */
    .wq = &display_wq,                  /* for entries of mode WORK */
    .on_miss = on_miss,
    .max_hard = 8, .max_soft = 8,       /* jobs in one frame: in the ISR stage, in the soft stage */
    .max_jobs = 32,                     /* jobs that are posted at the same time */
};
```

신호의 처리기에서 프레임을 시작한다. 드라이버가 있는 장치라면 드라이버의 처리기에서, 없는 하드웨어라면 `kw_soc_irq()`에서 부른다. 한 트리거는 한 곳에서만 부른다.

<!-- from tests/doc/snip/trig.c: source -->
```c
int kw_soc_irq(uint32_t line)
{
    if (line != KW_DT_VSYNC_IRQ)
        return 0;
    /* a real display: clear the interrupt at its controller here */
    kw_trig_fire(&vsync);
    return 1;
}
```

시작할 때 한 번 준비한다. 신호의 선은 맨 끝에 켠다.
트리거가 여럿이면 `kw_trig_init()`은 모두 한 스레드에서 차례로 부른다. 첫 호출이 soft 단계의 선을 켜는데, 두 코어에서 첫 호출이 겹치는 경우는 시험하지 않았다.

<!-- from tests/doc/snip/trig.c: start -->
```c
(void)kw_workq_start(&display_wq, "display", work_stack, sizeof work_stack, 4, KW_AFFINITY_ANY);
if (kw_trig_init(&vsync, &vsync_cfg) != KW_OK)              /* the soft stage did not get its line: a mistake of the board */
    kw_fatal_hook(2, NULL);
(void)kw_thread_create(&control, "control", control_main, NULL, control_stack, sizeof control_stack, 1, KW_AFFINITY_ANY);
(void)kw_trig_set_swap(&vsync, &day, NULL);
(void)kw_arch_irq_enable(KW_DT_VSYNC_IRQ, KW_DT_VSYNC_IRQ_PRIO);
```

## 상시 목록

매 프레임 하는 일을 순서대로 적은 배열이다. 앞의 `n_hard`개는 ISR 단계, 뒤의 `n_soft`개는 soft 단계다.

<!-- from tests/doc/snip/trig.c: list -->
```c
static kw_thread_t control;

static void lut_isr(const kw_trig_ctx_t *c, void *arg)          /* registers that count in this frame */
{
    (void)c;
    (void)arg;
    did("lut");
}

static void gain_soft(const kw_trig_ctx_t *c, void *arg)        /* arithmetic for the next one */
{
    (void)c;
    (void)arg;
    did("gain");
}

static const kw_trig_ent_t day_ent[] = {
    { .fn = lut_isr, .mode = KW_TRIG_ISR },
    { .arg = &control, .bits = 1u, .mode = KW_TRIG_NOTIFY },    /* behind the functions whose results the thread reads */
    { .fn = gain_soft, .mode = KW_TRIG_SOFT },
};
static const kw_trig_set_t day = { .ent = day_ent, .n_hard = 2, .n_soft = 1 };
```

**커널은 목록을 검사하지 않는다.** 두 수가 틀리면 SOFT 함수가 인터럽트 안에서 돈다. 깨우는 항목은 그 스레드가 읽을 값을 쓰는 함수 뒤에 둔다.

깨어난 스레드는 이렇게 생겼다.

<!-- from tests/doc/snip/trig.c: thread -->
```c
static void control_main(void *arg)
{
    uint32_t bits;

    (void)arg;
    for (;;) {
        (void)kw_thread_notify_wait(1u, KW_FOREVER, &bits);
        /* The frame is kw_trig_frame(&vsync). With one core its soft stage has ended, too. */
    }
}
```

목록은 통째로 바꾼다. 다음 프레임부터 새 목록이고, 한 프레임이 두 목록을 섞어 쓰는 일은 없다. 옛 목록의 메모리를 다시 쓰려면 반환값을 본다.

<!-- from tests/doc/snip/trig.c: swap -->
```c
static void show(const kw_trig_set_t *scene)
{
    uint32_t from;

    if (kw_trig_set_swap(&vsync, scene, &from) != 0)            /* the frame before `from` still uses the old list */
        (void)kw_trig_wait(&vsync, from - 1u, KW_FOREVER);
    /* The memory of the old list is free from here on. */
}
```

목록이 `const` 데이터면 기다릴 필요가 없다. 목록을 바꿔도 올려 둔 작업은 그대로다. 장면에 딸린 작업은 취소하거나 그룹으로 묶는다. `KW_TRIG_F_GROUP(n)`을 단 작업은 지금 목록의 `groups`에 비트 n이 켜져 있을 때만 돈다.

## 작업 하나 예약하기

작업은 올리는 쪽의 구조체다. 커널은 메모리를 할당하지 않는다. 다 돌 때까지, 또는 취소할 때까지 구조체를 그대로 둔다. 스레드의 스택에 두지 않는다.

<!-- from tests/doc/snip/trig.c: once -->
```c
static kw_trig_job_t flash;             /* belongs to the kernel until the job has run */

static void flash_isr(const kw_trig_ctx_t *c, void *arg)
{
    (void)c;
    (void)arg;
    did("flash");
}

static int flash_soon(void)
{
    static const kw_trig_ent_t e = { .fn = flash_isr, .mode = KW_TRIG_ISR };
    uint32_t frame;
    int r;

    kw_trig_job_init(&flash, &e, 0, 0);                         /* period 0: one run */
    r = kw_trig_post_in(&vsync, &flash, 2, &frame);             /* two frames from now; 1 is the next one */
    if (r == KW_OK)
        doc_print("flash will run in frame %u\n", frame);
    return r;
}
```

프레임을 번호로 정할 수도 있다. 이미 시작한 프레임이면 아무것도 걸리지 않고 `KW_ELATE`가 온다.

<!-- from tests/doc/snip/trig.c: exact -->
```c
static int flash_at(uint32_t frame)
{
    int r = kw_trig_post(&vsync, &flash, frame, NULL);

    if (r == KW_ELATE)
        doc_print("frame %u has started already\n", frame);     /* nothing is posted: another frame, or not at all */
    return r;
}
```

| 결과 | 뜻 | 할 일 |
|------|------|------|
| `KW_OK` | `*got`의 프레임에서 돈다 | |
| `KW_ELATE` | 그 프레임이 이미 시작했다 | 다음 프레임에 하거나 그만둔다. `kw_trig_post_in()`에서는 나오지 않는다 |
| `KW_ENOSPC` | 그 프레임의 `max_hard`, `max_soft` 또는 전체의 `max_jobs`가 찼다 | 한도를 늘린다. 되풀이하는 작업은 주기가 길어도 모든 프레임에서 한 자리를 차지한다 |
| `KW_EBUSY` | 이 작업이 이미 걸려 있다. 또는 취소된 채 아직 돌고 있다 | 먼저 취소하고 `kw_trig_job_wait()`로 기다린다 |
| `KW_EINVAL` | `KW_CFG_TRIG_HORIZON`보다 멀다, NOTIFY의 비트 31, 모르는 모드, `frames`가 0 | 프로그램의 잘못 |
| `KW_ENOTSUP` | SOFT인데 soft 단계가 없다. WORK인데 `wq`가 없다 | 옵션, `kw_trig_cfg_t` |
| `KW_EPERM` | 이 트리거가 모듈에 허락하지 않는 일이다 | [모듈에서 쓰기](#모듈에서-쓰기) |

프레임 번호는 32비트이고 240 Hz에서 약 207일 뒤에 0을 지난다. 두 번호는 `a < b`가 아니라 `(int32_t)(a - b) < 0`으로 견준다.

## 매 프레임 도는 작업

`kw_trig_job_init()`의 마지막 두 인자가 주기와 횟수다.

| 주기 | 횟수 | 도는 프레임 |
|------|------|------|
| 0 | | 한 번 |
| 1 | 0 | 매 프레임, 취소할 때까지 |
| 1 | 3 | 이어지는 세 프레임 |
| 4 | 0 | 네 프레임마다 |

<!-- from tests/doc/snip/trig.c: attach -->
```c
static kw_trig_job_t meter;

static void meter_isr(const kw_trig_ctx_t *c, void *arg)
{
    (void)c;
    (void)arg;
    did("meter");
}

static int meter_on(void)
{
    static const kw_trig_ent_t e = { .fn = meter_isr, .mode = KW_TRIG_ISR };

    kw_trig_job_init(&meter, &e, 1, 0);                         /* every frame, without an end */
    return kw_trig_attach(&vsync, &meter, NULL);
}

static void meter_off(void)
{
    if (kw_trig_cancel(&meter, NULL) == KW_TRIG_RUNNING)        /* another core is in the function */
        (void)kw_trig_job_wait(&meter, KW_FOREVER);
    /* The memory of the job is free from here on. */
}
```

`kw_trig_cancel()`이 돌아오면 그 작업은 새로 시작하지 않는다. 결과가 `KW_TRIG_RUNNING`일 때만 함수가 아직 돌고 있다. 그 함수 자신이 불러도 된다.

ISR 단계의 함수는 **같은 프레임**의 soft 단계에 작업을 올릴 수 있다. 재고 나서 계산할 것을 정할 때 쓴다.

<!-- from tests/doc/snip/trig.c: now -->
```c
static kw_trig_job_t measure, evaluate;

static void evaluate_soft(const kw_trig_ctx_t *c, void *arg)
{
    (void)arg;
    if (c->late != 0u)                                          /* only with KW_TRIG_F_RUN_LATE: the next frame runs already */
        return;
    did("evaluate");
}

static void measure_isr(const kw_trig_ctx_t *c, void *arg)
{
    (void)arg;
    did("measure");
    (void)kw_trig_post(c->trig, &evaluate, c->frame, NULL);     /* for the soft stage of this very frame */
}
```

함수는 자기 작업을 다시 올려도 된다. 간격이 고르지 않은 일은 그렇게 만든다. 그때는 저절로 되풀이하지 않는다.

## 여러 가지를 한 프레임에

장면을 바꿀 때는 목록과 표와 계산이 같은 프레임에 시작해야 한다. 묶음은 전부 걸리거나 하나도 걸리지 않는다.

<!-- from tests/doc/snip/trig.c: bundle -->
```c
static const kw_trig_ent_t night_ent[] = { { .fn = night_soft, .mode = KW_TRIG_SOFT } };
static const kw_trig_set_t night = { .ent = night_ent, .n_hard = 0, .n_soft = 1 };
static kw_trig_job_t table, fade;

static int go_to_night(uint32_t *from)
{
    static const kw_trig_ent_t e_table = { .fn = table_isr, .mode = KW_TRIG_ISR, .flags = KW_TRIG_F_FIRST };
    static const kw_trig_ent_t e_fade = { .fn = fade_soft, .mode = KW_TRIG_SOFT };
    kw_trig_txn_t x;

    kw_trig_job_init(&table, &e_table, 0, 0);
    kw_trig_job_init(&fade, &e_fade, 1, 3);                     /* every frame, three times */
    kw_trig_txn_begin(&x, &vsync);
    (void)kw_trig_txn_add(&x, &table);                          /* an error comes back from kw_trig_txn_commit() */
    (void)kw_trig_txn_add(&x, &fade);
    kw_trig_txn_set(&x, &night);
    return kw_trig_txn_commit(&x, kw_trig_frame(&vsync) + 1u, from);    /* KW_ELATE: that frame has started meanwhile */
}
```

실패한 묶음은 그대로 남는다. 다른 프레임으로 `kw_trig_txn_commit()`을 다시 부르면 된다. 묶음에 넣은 작업을 그 사이에 다른 호출이 올렸으면 `KW_EBUSY`이고, 이때는 묶음을 처음부터 다시 만든다.

기다리는 목록 교체는 하나뿐이다. 새 교체가 오면 앞의 교체는 둘 중 하나가 된다.

- **아직 기다리는 중이면 취소된다.** 그 목록은 한 번도 쓰이지 않았고 바로 비워도 된다. 그 목록이 바꾸려던 옛 목록은 새 교체의 프레임까지 계속 쓰인다.
- **이미 자리를 잡았으면 취소되지 않는다.** 다음 프레임의 교체는 도는 프레임이 없는 순간부터 자리를 잡은 것으로 본다. 더 먼 프레임의 목록은 그 뒤에 이어지고, 자리를 잡은 목록은 자기 프레임부터 돈다. 같은 프레임의 다른 목록만 그 자리를 대신한다.

자리를 잡는 경우는 셋이다. 도는 프레임이 없을 때 바꾼 목록, 프레임 안에서 바꾸었고 그 프레임이 이미 끝난 목록, 먼 프레임으로 예약했는데 그 프레임이 이제 바로 다음이 된 목록이다. 어느 쪽인지 모르겠으면 늦은 쪽을 기다린다. 묶음이 `KW_OK`를 받은 뒤 `kw_trig_done()`이 묶음의 프레임 바로 앞까지 오면, 그 사이에 다른 목록을 넣지 않은 한 앞서 준 목록은 모두 비워도 된다.

도는 프레임의 목록이 다음 프레임부터 바뀌기로 되어 있으면, 더 먼 프레임의 목록을 담은 묶음은 `KW_EBUSY`다. 옛 목록이 이 프레임으로 끝난다고 이미 답했기 때문이다. 그 프레임이 끝난 뒤에 같은 묶음을 다시 부른다. 두 프레임 이상 앞의 목록 교체는 다른 교체가 대신할 수 있으므로, 그런 예약은 한 곳에서만 한다.

위의 예들을 차례로 부른 프로그램은 이렇게 출력한다.

<!-- from tests/doc/snip/trig.out -->
```text
frame 1: lut gain
flash will run in frame 3
frame 2: lut meter gain
frame 3: lut flash meter gain
frame 3 has started already
frame 4: lut measure gain evaluate
night from frame 5 on
frame 5: table night fade
frame 6: night fade
frame 7: night fade
frame 8: night
frame 9: lut gain
missed: 0
```

## 놓친 일

프레임을 놓친 SOFT 일은 다음 프레임으로 밀리지 않고 **버려진다**. 늦더라도 해야 하는 작업에는 `KW_TRIG_F_RUN_LATE`를 단다. 한 프레임 늦으면 `c->late`가 1인 채로 돌고, 두 프레임 늦으면 버려진다. 버려진 되풀이 작업은 자기 주기를 지킨다. 밀린 만큼 몰아서 돌지 않는다.

모든 놓침은 `on_miss`로 온다.

<!-- from tests/doc/snip/trig.c: miss -->
```c
static uint32_t misses[KW_TRIG_MISS_REFIRE + 1];

static void on_miss(const kw_trig_ctx_t *c, int reason)         /* in a handler: short, never waits */
{
    (void)c;                                                    /* c->frame, c->job and c->ent say which work it was */
    misses[reason]++;
}
```

| 이유 | 무슨 일이 있었나 |
|------|------|
| `KW_TRIG_MISS_DROP` | SOFT 일이 다음 프레임 전에 시작하지 못해 버려졌다 |
| `KW_TRIG_MISS_LATE` | 같은 일이지만 `KW_TRIG_F_RUN_LATE`가 있어 지금 돈다 |
| `KW_TRIG_MISS_OVERRUN` | 앞 프레임의 soft 단계가 끝나기 전에 프레임이 시작했다 |
| `KW_TRIG_MISS_SET` | 목록의 SOFT 항목이 그 프레임에서 모두 버려졌다 |
| `KW_TRIG_MISS_DEADLINE` | SOFT 일이 `soft_deadline` 안에 시작하지 못했다 |
| `KW_TRIG_MISS_BUDGET` | ISR 단계가 `isr_budget`보다 오래 걸렸다. 끝난 뒤에 안다 |
| `KW_TRIG_MISS_WORK` | 워크가 앞 프레임부터 아직 큐에 있다 |
| `KW_TRIG_MISS_WAKE` | 깨우지 못했다: 세마포어가 최댓값이거나 NOTIFY 항목에 스레드가 없다. 스레드가 아직 받지 않은 알림 비트는 보고하지 않는다 |
| `KW_TRIG_MISS_REFIRE` | ISR 단계가 도는 동안 `kw_trig_fire()`가 또 왔다. 프레임을 시작하지 않았다 |

`isr_budget`과 `soft_deadline`은 CPU 사이클이다. 0이면 보지 않는다. 사이클 카운터가 없는 Cortex-M0에서는 검사하지 않는다. 깨어난 **스레드**가 제때 돌았는지는 커널이 모른다. 스레드가 `kw_trig_frame()`으로 스스로 확인한다. 스레드가 한 프레임 밀린 것을 보고받으려면 NOTIFY 대신 최댓값이 1인 세마포어를 SEM으로 쓴다.

## 기다리기

| 함수 | 기다리는 것 |
|------|------|
| `kw_trig_wait(t, 프레임, 시간)` | 그 프레임의 ISR 단계와 soft 단계가 끝나기를 |
| `kw_trig_job_wait(j, 시간)` | 지금 도는 함수가 끝나기를. 걸려 있기만 한 작업은 기다리지 않는다 |
| `kw_trig_done(t)` | 기다리지 않는다. 두 단계가 모두 끝난 마지막 프레임 |

시간의 단위는 커널의 다른 대기와 같이 틱이고, 두 단계의 함수 안에서 부르면 `KW_EISR`이다. 신호가 멈추면 프레임도 오지 않는다. 화면이 꺼질 수 있으면 `KW_FOREVER` 대신 시간을 준다.

## 모듈에서 쓰기

펌웨어가 묶음 `trig`를 내보내면 모듈도 같은 함수를 쓴다. 트리거는 이름으로 찾는다. 내릴 때는 자기 작업을 취소하고 끝나기를 기다린다.

<!-- from tests/target/trig/mod_scene.c: exit -->
```c
static int scene_init(void)
{
    kw_trig_t *vs = kw_trig_find("vsync");

    return vs != NULL ? on_scene_change(vs) : KW_ENOENT;
}

static void scene_exit(void)
{
    (void)kw_trig_cancel(&j_lut, NULL);
    (void)kw_trig_cancel(&j_gain, NULL);
    (void)kw_trig_job_wait(&j_lut, KW_FOREVER);
    (void)kw_trig_job_wait(&j_gain, KW_FOREVER);
}

KW_MODULE("scene", 1, scene_init, scene_exit);
```

`on_scene_change()`는 위의 묶음과 같은 일을 한다. 파일 전체는 `tests/target/trig/mod_scene.c`에 있다. 모듈이 `exit()`에서 이 일을 빠뜨려도, 로더가 모듈의 메모리를 가리키는 작업과 목록을 모두 떼고 나서 메모리를 돌려준다. 함수가 도는 중이면 끝나기를 기다린다.

모듈의 함수도 인터럽트 안에서 돌 수 있다. 막으려면 `kw_trig_cfg_t`의 `flags`에 `KW_TRIG_MOD_NO_ISR`(ISR 모드), `KW_TRIG_MOD_NO_ATTACH`(끝없는 되풀이)를 준다. 걸린 모듈은 `KW_EPERM`을 받는다.

## 걸리는 시간과 크기

Cortex-M3의 클록 수다. 이 트리의 시뮬레이터 `scripts/kwemu`에서 `-Os`, 한 코어, 대기 상태 0으로 쟀다 (`tests/emu/run_trig.py`). **실제 칩에서는 재지 않았다.** 읽기와 쓰기는 대부분 설명서의 가장 큰 값이고, 분기 뒤의 시간은 추정이다.

인터럽트를 막는 가장 긴 시간:

| 호출 | 클록 | 작업 64개일 때 150 MHz에서 |
|------|------|------|
| 한 번 도는 작업을 새 맨 뒤 프레임에 올리기 | 266 | 1.77 µs |
| 되풀이하는 작업이 다음 프레임의 줄에 들어가기, 비어 있던 다음 프레임에 올리기 | 315 | 2.10 µs |
| 취소 | 92 ~ 101 | 0.61 ~ 0.67 µs |
| 다른 작업들보다 앞 프레임에 올리기 | 약 260 + 지나치는 작업마다 36 | 약 17 µs |
| 되풀이하는 작업을 처음 올리기 | 약 240 + 걸린 작업마다 57 | 약 26 µs |
| 가장 나쁜 올리기: 이미 찬 프레임의 맨 앞 | 약 270 + 걸린 작업마다 62 | 약 28 µs |
| `kw_trig_fire()`가 프레임을 닫기 | 약 85 + **그 프레임의** 작업마다 74 | 32.13 µs (64개 모두 한 프레임일 때), 약 5.5 µs (10개) |

걸린 작업이 255개면 가장 나쁜 올리기가 16021, 모두 한 프레임일 때의 닫기가 18954클록이다. 150 MHz에서 각각 106.81 µs와 126.36 µs다. 240 Hz, 블랭킹 5%이면 한 번의 닫기에만 208.33 µs 중 약 61%를 쓴다. 그래서 `max_jobs`는 필요한 만큼만 준다. 한 번 도는 작업을 다른 모든 작업보다 뒤의 프레임에 올리면 언제나 첫 줄의 시간이다. 맨 뒤 프레임에 이미 작업이 있으면 같은 프레임의 작업마다 약 26클록이 더 든다. 모두 한 프레임에 있는 63개 뒤에 올리면 1908클록이다. 주기가 긴 되풀이 작업은 돌 때마다 줄을 걸어 자리를 찾는다. 다른 작업이 63개 있으면 2438클록이다.

프레임마다 커널이 쓰는 시간, 부르는 함수는 빼고:

| | 클록 |
|------|------|
| 아무 일도 없는 프레임 | 291 |
| 한 번 도는 ISR 작업 하나 | 약 310 |
| 한 번 도는 SOFT 작업 하나 | 약 341 |
| 매 프레임 도는 작업 하나 | 약 442 |
| ISR 함수 3개, SOFT 함수 5개, 깨우기, 워크로 된 목록 | 1234 |
| 그 목록과 매 프레임 도는 작업 10개 | 5615. 150 MHz, 240 Hz에서 한 프레임의 0.90 %, 블랭킹 5% 구간의 약 18 % |

Cortex-M0의 값은 `run_trig.py`의 한도와 [generated/paths.md](generated/paths.md)에 있다. 코어가 여럿인 빌드에서 `kw_trig_cancel()`은 커널 락도 잡는다. 다른 코어가 작업의 트리거를 `kw_trig_destroy()`로 없애거나 모듈과 함께 내리는 중일 수 있기 때문이다. 여러 코어에서 락을 다투는 시간은 재지 않았다.

| 크기 | 바이트 |
|------|------|
| `kw_trig_t` | RAM 156 |
| 작업 `kw_trig_job_t` | RAM 40 |
| 묶음 `kw_trig_txn_t` | 스택 32 |
| 상시 목록 | 플래시에 둘 수 있다. 머리 8, 항목마다 16 |
| 코드, Cortex-M3 | 4500 (예제 `trig_vsync`: soft 단계, 묶음, 목록 교체). 쓰지 않는 함수는 링커가 뺀다 |

보드마다 잰 예제의 크기는 [SIZES.md](SIZES.md)에 있다.

## 잘 안 될 때

| 증상 | 까닭 |
|------|------|
| `kw_trig_init()`이 `KW_EINVAL` | `trig_soft`의 우선순위를 이 칩에서 쓸 수 없다. 코어가 여럿이면 코어 사이 인터럽트보다 덜 급할 수 없다. 또는 `max_jobs`가 0이다 |
| 빌드가 `handler stack`으로 멈춘다 | `KW_CFG_HANDLER_STACK_SIZE`를 메시지가 말하는 만큼 늘린다 |
| 프레임이 쉬지 않고 이어진다 | 처리기가 하드웨어의 인터럽트를 지우지 않았다 |
| soft 함수가 `kw_trig_fire()`보다 먼저 끼어든다 | `trig_soft`가 신호의 선보다 급하다 |
| 틱이 밀린다 | soft 단계가 1틱보다 길다. 가장 덜 급한 단계에서는 틱이 soft 단계의 끝을 기다린다. 긴 일은 워크나 스레드로 옮긴다 |
| 작업이 한 번 돌고 `KW_EBUSY` | 되풀이하는 작업이라 아직 걸려 있다 |
| `KW_ENOSPC`인데 그 프레임은 비어 있다 | 되풀이하는 작업은 주기와 상관없이 모든 프레임에서 한 자리씩 센다 |
| 작업을 올리다가 폴트 | `kw_trig_job_init()`을 부르지 않은 구조체다. 또는 구조체가 끝난 함수의 스택에 있었다 |

## 하지 않는 것

- **시간을 재지 않는다.** "10 ms 뒤"는 타이머의 일이다.
- **프레임보다 이른 마감이 없다.** 마감은 `kw_trig_fire()`다. 신호가 오기 전에 끝내야 하는 일은 앞 프레임에 건다.
- **늦은 스레드를 잡아내지 않는다.** 깨우기까지가 트리거의 일이다.
- **`KW_CFG_KERNEL_IRQ_PRIO`보다 급한 인터럽트에서는 부를 수 없다.** 커널의 다른 함수와 같다.
- **soft 단계를 스레드로 대신하지 않는다.** 남는 인터럽트 선이 없으면 soft 단계도 없다.
- **RISC-V에는 soft 단계가 없다.** 소프트웨어가 선을 걸 방법이 PLIC에 없다. 빌드가 멈추고 알려 준다.
