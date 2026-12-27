# 3단계 · 보드를 옮기고 시스템을 진단하기

장치를 쓰는 응용을 직접 짜 봤다면 이제 그 장치를 제공하는 쪽으로 가 보자. 31과 32에서는 빌드할 때 넣는 코드와 실행 중에 올리는 코드를 각각 만든다. 33과 34에서는 코어 수, 시간, 메모리, 폴트 기록을 근거로 동작을 설명한다. 연습을 포함해 약 2시간 30분이 걸린다.

명령은 모두 저장소 맨 위에서 실행한다. 각 실습의 링크에 전체 소스가 있다. 실행 결과는 프로그램의 표준 출력이다. [실습용 종료 함수](../../kw-rtos/tests/target/test_host.h) `test_exit`는 QEMU나 시뮬레이터에 결과를 돌려준다. 실제 보드에서는 이 함수를 쓰지 않는다.

## 31. 보드에 클록을 하나 더 달면 누가 응답할까

**목표 · 45분** — 가상 보드를 하나 파생하고 클록 드라이버를 작성한다. 응용의 별명 하나가 어떤 함수까지 이어지는지 찾는다.

클록은 장치가 동작할 박자를 준다. 두 장치가 같은 클록을 쓴다면 한쪽이 다 썼다고 바로 꺼서는 안 된다. 이번 드라이버는 **사용 횟수**를 센다. 출력은 0번 하나다. RAM에 상태를 두므로 실제로 핀에 신호를 내보내지는 않는다.

**[전체 예제](examples/31-clock/)를 만드는 순서**

1. [board.cmake](examples/31-clock/boards/learn_m3/board.cmake)에 `KW_BOARD_BASE`를 `qemu_m3`로 지정한다. CPU와 실행 명령은 물려받는다. `0x6D01`은 실습용 보드 번호다. [board.dts](examples/31-clock/boards/learn_m3/board.dts)에서 원래 보드를 포함하고 노드 `labclk`와 별명 `auxclk`를 붙인다. [빌드 파일](examples/31-clock/CMakeLists.txt) 옆에 둔 보드와 드라이버는 `--app`이 찾는다.
2. [바인딩](examples/31-clock/dts/bindings/clock/labclk.json)은 노드와 C 코드를 잇는 규칙이다. `compatible`이 `learn,clock`이면 `clock-frequency`를 읽어 `struct labclk_cfg`의 `hz`에 넣는다. 설정은 `dev->cfg`, 바뀌는 [사용 횟수와 잠금](examples/31-clock/drivers/clock/labclk.h)은 `dev->data`에 둔다.
3. [labclk.c](examples/31-clock/drivers/clock/labclk.c)에 표 두 개를 정의한다. `kw_drv_labclk`는 시작할 때 `probe`로 설정을 검사한다. `labclk_api`는 켜기, 끄기, 주파수 읽기를 구현한다. `gate`는 잠금 전과 직후에 준비 상태를 확인한다. 기다리는 사이 장치가 절전 상태가 될 수 있다.
4. [main.c](examples/31-clock/main.c)에서 `kw_dev_init(0)`이 콘솔을, 스레드의 `kw_dev_init(1)`이 클록을 준비한다. `kw_dev_find_class("auxclk", KW_CLASS_CLOCK)`가 장치를 찾으면 `kw_dev_get`과 `kw_dev_put` 사이에서 쓴다. 클래스 번호를 쓰려면 빌드가 만드는 `<kw/class.h>`도 포함한다. 여기서는 `build/learn_m3-make/gen/include/kw/class.h`에 생긴다.

```sh
app=docs/learn/examples/31-clock
python3 kw-rtos/scripts/kw --app "$app" build learn_m3 --make -j1
python3 kw-rtos/scripts/kw -q --app "$app" run learn_m3 lesson --timeout 10
```

```text
auxclk[0] = 2000000 Hz
켜기=0 끄기=0 한 번 더 끄기=-3
```

횟수가 0 → 1 → 0으로 바뀐다. 마지막 끄기는 [`KW_EINVAL`](../../kw-rtos/include/kw/kw_err.h)이다. 0에서 한 번 더 빼면 8비트 부호 없는 수는 255가 된다. 드라이버가 빼기 전에 거절한다.

**보드 이식 확인** · 다음은 장치 목록과 포팅 검사 결과의 마지막 줄이다.

```sh
app=docs/learn/examples/31-clock
grep labclk "$app/build/learn_m3-make/images/lesson/gen/devicetree_report.txt"
CMAKE_BUILD_PARALLEL_LEVEL=1 python3 kw-rtos/scripts/kw -q --app "$app" port check learn_m3 > "$app/build/check.txt"
tail -1 "$app/build/check.txt"
```

```text
   1  labclk    /lab-clock                           labclk    class clock      alias auxclk
learn_m3: 72 DONE, 0 MISSING, 0 PLACEHOLDER, 59 SKIP
```

`MISSING`은 필수 항목 누락, `SKIP`은 검사에서 제외된 항목이다. 이 검사는 포팅에 필요한 정의와 빌드를 확인한다. 실물 보드는 없다. 실제 칩을 옮길 때는 [이식 안내서](../../kw-rtos/doc/porting/GUIDE.md)를 따라 메모리 범위, 클록과 인터럽트 번호부터 대조한다. 핀과 콘솔을 연결하고 코어 하나에서 부팅과 틱을 확인한 뒤 다른 코어를 켠다. 클록을 제어하는 레지스터는 [기존 드라이버](../../kw-rtos/drivers/clock/clk_reg.c)처럼 첫 사용과 마지막 해제 때 바꾼다. 핀 주파수와 절전 후 복구는 여기서 확인할 수 없다.

### 연습과 풀이

1. 두 장치가 차례로 켠 뒤 하나만 끈다. 남은 횟수와 신호 상태는? **풀이** — 2에서 1이 된다. 실물이라면 신호를 유지한다. 사용 횟수를 1비트로만 저장하면 이때 두 번째 장치까지 멈춘다.
2. 별명이 바뀌면 빌드 때 알아내고 싶다. 어디를 고칠까? **풀이** — 고정된 펌웨어에서는 `devicetree_generated.h`를 포함하고 이름 검색 대신 `KW_DT_ALIAS_AUXCLK`를 쓴다. 생성 헤더에서 이 값은 `&kw_dev_labclk`다. 별명을 지우면 매크로도 사라진다.
3. 0번 클록의 주파수 변경을 요청하면? **풀이** — `kw_clkdev_set_rate(clk, 0, 1000000)`는 `KW_ENOTSUP`을 돌려준다. 클래스 표의 선택 항목 `set_rate`를 비워 두었다. 주파수를 고정하려면 DTS의 `clock-frequency`를 고쳐 다시 빌드한다.

**소스 따라가기** · [기본 보드](../../kw-rtos/boards/qemu_m3/board.cmake) → [클래스 목록](../../kw-rtos/dts/bindings/classes.json) → [클록 연산 표](../../kw-rtos/include/kw/drivers/clock.h) · [장치 규약](../../kw-rtos/include/kw/device.h) · [초기화 순서](../../kw-rtos/drivers/core/kw_device.c)

## 32. 모듈의 종료 코드와 메모리 회수 확인하기

**목표 · 40분** — 실행 중에 프로그램 파일을 적재한다. 적재 결과와 계산 결과를 따로 검사한다.

**모듈**은 실행할 위치를 미리 정하지 않은 코드와 데이터 묶음이다. 로더가 올릴 자리를 정하고, 펌웨어가 제공하는 함수의 주소를 연결한다. 이번에는 두 수를 더하는 프로그램을 만든다.

1. [score.c](examples/32-module/score.c)의 `KW_APP("score", 1, sum, 1024, 4)`가 이름, 버전, 진입 함수, 스택 바이트 수, 우선순위를 정한다.
2. [CMakeLists.txt](examples/32-module/CMakeLists.txt)의 `kw_add_module`이 펌웨어의 개발용 헤더와 함수 목록을 사용해 `score.kwm`을 만든다. `EXPORTS libc EXPORTS_FOR score`로 실제 필요한 함수만 내보낸다. [blob.S](examples/32-module/blob.S)는 파일 바이트와 길이를 펌웨어에 싣는다. 이렇게 하면 직렬 전송 없이도 같은 파일을 매번 시험할 수 있다.
3. [main.c](examples/32-module/main.c)의 `kw_mod_init`이 모듈용 RAM 8 KiB를 맡는다. 이 영역은 쓰기와 실행이 모두 가능해야 한다. `kw_mod_load`에 인자 두 개를 주면 로더가 맨 앞에 이름을 붙인다. `sum`이 보는 값은 `score`, `17`, `25`다.
4. `kw_mod_wait("score", &result, KW_MS(500))`가 종료를 기다리고 모듈을 해제한다. `kw_mod_free_bytes()`로 적재 전후에 빈 공간이 같은지 확인한다.

```sh
app=docs/learn/examples/32-module
python3 kw-rtos/scripts/kw --app "$app" build qemu_m3 --make -j1
python3 kw-rtos/scripts/kw -q --app "$app" run qemu_m3 lesson --timeout 10
```

```text
score 적재=0
대기=0 종료 코드=42 메모리 회수=1
```

두 개의 0은 각각 로더 호출과 대기가 성공했다는 뜻이다. 42가 `sum`의 반환값이다. 마지막 1은 모듈용 메모리가 원래만큼 비었다는 뜻이다.

**연결된 함수 찾기** · 펌웨어가 만든 키 목록을 주면 파일에서 함수 이름을 읽을 수 있다. 아래는 마지막 줄이다.

```sh
dir=docs/learn/examples/32-module/build/qemu_m3-make
python3 kw-rtos/scripts/kwmod.py info --keys "$dir/images/lesson/sdk/exports.keys" "$dir/score.kwm" | tail -1
```

```text
  import 0x5742b5d3 atoi: slot 0x20
```

문자열을 정수로 바꾸는 `atoi`의 주소를 로더가 채운다. 선언이나 빌드가 달라지면 키나 위치도 바뀔 수 있다. 파일의 CRC는 손상을 찾는다. 출처를 판별할 수 없으므로 신뢰하는 파일만 적재한다.

### 연습과 풀이

1. 로더에 인자 개수를 1로 주면? **풀이** — 프로그램 쪽 `argc`는 2다. `sum`은 `-1`을 반환한다. 적재와 대기는 성공하더라도 예제의 결과 검사 `result != 42`에 걸린다.
2. 다른 펌웨어에 올렸더니 `KW_ENOSYM`이다. 무엇을 확인할까? **풀이** — 그 펌웨어의 `exports.keys`로 위 명령을 실행해 이름을 못 찾은 키를 확인한다. 실제 내보낸 항목은 `images/lesson/kw_exports.c`에서 대조한다. 필요한 그룹과 함수 선언을 맞춘 뒤 해당 펌웨어의 개발 파일로 다시 빌드한다.
3. 계속 남아 있어야 하는 드라이버라면? **풀이** — `KW_MODULE`에 초기화와 종료 함수를 지정한다. 사용자가 장치 참조를 반납한 뒤 펌웨어가 `kw_mod_unload`를 호출한다. 종료 함수를 0으로 지정한 모듈은 리셋까지 남는다.

**소스 따라가기** · [앱 선언](../../kw-rtos/include/kw/app.h) → [파일과 오류 규약](../../kw-rtos/include/kw/kw_module.h) → [로더와 자원 회수](../../kw-rtos/subsys/module/kw_module.c) · [빌드 규칙](../../kw-rtos/cmake/module.cmake)

## 33. 두 코어가 만든 합계와 비용 재기

**목표 · 35분** — 두 코어에서 같은 값을 안전하게 갱신한다. 스레드가 잠들었다가 돌아올 때까지 걸린 시간과 이미지 크기를 잰다.

**SMP**는 여러 코어가 한 커널과 메모리를 나눠 쓰는 방식이다. [이 보드](../../kw-rtos/boards/emu_m3/board.cmake)는 Cortex-M3 두 개를 시뮬레이션한다. [빌드 설정](examples/33-smp/CMakeLists.txt)에서 [콘솔 설정](../../kw-rtos/soc/emu_m0/console.overlay.dts)을 덧붙인다.

[main.c](examples/33-smp/main.c)는 왼쪽 작업을 `KW_CORE(0)`, 오른쪽을 `KW_CORE(1)`에 고정한다. 이 값은 실행 가능한 코어를 비트로 표시한 **마스크**다. `kw_arch_start_secondaries()`로 시작에 응답한 코어를 확인하고, 실행 중에는 `kw_cores_online()`으로 스케줄링에 참가한 코어를 확인한다.

둘이 7을 읽고 각각 8을 쓰면 증가 한 번이 사라진다. 그래서 `add`는 `total++`만 **스핀락**으로 감싼다. 다른 코어는 잠금이 풀릴 때까지 그 자리에서 기다린다. 잠든 채로 기다리거나 출력하는 코드는 밖에 둔다. 왼쪽은 오른쪽이 끝났다는 것을 `kw_thread_join`으로 확인한 뒤 결과를 읽는다.

```sh
app=docs/learn/examples/33-smp
python3 kw-rtos/scripts/kw --app "$app" build emu_m3 --make -j1
python3 kw-rtos/scripts/kw -q --app "$app" run emu_m3 lesson --timeout 10
python3 kw-rtos/scripts/kw -q --app "$app" size emu_m3
```

```text
온라인 마스크=3 왼쪽 코어=0 오른쪽 코어=1 합계=32
초당 틱=1000 수면 구간=5틱
board   cpu        image    code  rodata  data   bss  stacks  noinit  shared            load           ram  tightest limit
emu_m3  cortex-m3  lesson  10320     232    32  4224    1024     256      28  10584 / 114688  5564 / 65472        load 9 %
```

- **코어** · 3은 이진수 `11`이다. 두 코어가 각각 16번 더해 32가 됐다.
- **시간** · 출력 전에 `kw_thread_sleep(KW_MS(5))` 양쪽에서 `kw_tick_get()`을 읽었다. 관측한 5틱은 커널 시계로 5ms다. 이 구간에는 잠든 시간과 다시 선택되기까지의 대기가 들어간다. 스레드가 CPU를 쓴 시간은 `kw_thread_get_info`의 `run_us`에서 마지막 전환까지 집계된 값을 본다. 사이클 카운터가 없으면 0일 수 있다.
- **크기** · Arm GCC 13.3.1에서 잰 바이트 수다. `load`는 코드 10,320 + 상수 232 + 초기값 32다. `ram`에는 `data` 32와 0으로 시작하는 `bss`, 예외 처리 스택, 초기화하지 않는 영역, 공유 영역이 들어간다. 스레드 스택 배열 두 개는 `bss`에 있다. 컴파일러를 바꾸면 같은 소스도 크기가 달라질 수 있다.

### 연습과 풀이

1. `kw_spin_lock` 대신 `kw_irq_lock`으로 충분할까? **풀이** — 인터럽트를 막아도 다른 코어는 값을 쓴다. 두 코어가 같은 잠금을 사용해야 한다. 한쪽씩 별도 합계를 구하고 `join` 뒤 합치면 이 잠금 자체가 필요 없다.
2. `left_stack[512]`를 `left_stack[640]`으로 바꾸면 어느 열이 늘어날까? **풀이** — 32비트 원소를 128개 더 둔다. `bss`와 `ram`이 512바이트 늘어난다. `stacks`는 코어별 예외 처리용이어서 그대로다.
3. 5틱을 한 번 관측하면 최악의 응답 시간도 5ms일까? **풀이** — 이번에는 상대가 이미 끝났다. 실제 부하, 인터럽트, 잠금 경합을 넣고 여러 번 재야 한다. 그때의 최대 관측값도 모든 상황의 상한을 보장하지 않는다.

**소스 따라가기** · [시작 절차](../../kw-rtos/arch/common/kw_smp_start.c) → [코어와 잠금 API](../../kw-rtos/include/kw/kw.h) → [커널의 시간 집계](../../kw-rtos/kernel/kw_kernel.c) · [예외 스택](../../kw-rtos/arch/arm/kw_arm_boot.c) · [크기 계산](../../kw-rtos/scripts/kwsize.py)

## 34. 예외가 난 명령을 소스 한 줄까지 좁히기

**목표 · 30분** — CPU가 실행을 계속할 수 없을 때 남기는 폴트 기록을 읽고, 같은 빌드의 실행 파일에서 원인을 찾는다.

[main.c](examples/34-fault/main.c)에서 `victim` 스레드는 일부러 정의되지 않은 명령 `udf #7`을 실행한다. 그 자리에 `fault_site`라는 이름을 붙였다. CPU가 저장한 명령 주소를 **PC**라고 한다. 예외 때 레지스터를 보관한 영역이 유효해야 이 주소를 믿을 수 있다.

커널은 가장 최근 기록을 `kw_last_fault`에 넣고 `kw_fault_hook`을 부른다. 기본 정책은 정지다. 이 실습은 지정한 스레드, 예외 번호, PC와 복구 조건이 모두 일치할 때만 `KW_FAULT_KILL_THREAD`를 반환한다. 훅 안에서는 기다리거나 출력하지 않는다. 다른 스레드가 `join`을 마친 뒤 기록을 출력한다.

```sh
app=docs/learn/examples/34-fault
python3 kw-rtos/scripts/kw --app "$app" build qemu_m3 --make -j1
python3 kw-rtos/scripts/kw -q --app "$app" run qemu_m3 lesson --timeout 10
```

```text
스레드=victim 예외 번호=6 원인=undefined instruction
CFSR=0x00010000 PC 일치=1 스레드 종료 가능=1
```

Cortex-M3에서 6은 사용 오류 예외(`UsageFault`)다. 원인 레지스터 `CFSR`에서 16번 비트가 켜졌다. 정의되지 않은 명령이라는 뜻이다. PC가 표시해 둔 위치와 일치했으니 [이 빌드](examples/34-fault/CMakeLists.txt)의 ELF에서 그 위치를 찾는다. ELF는 주소와 디버그 정보를 담은 실행 파일이다.

```sh
app=docs/learn/examples/34-fault
elf="$app/build/qemu_m3-make/images/lesson/lesson.elf"
pc=$(arm-none-eabi-nm "$elf" | awk '$3 == "fault_site" {print "0x" $1}')
printf '%s\n' "$pc"
arm-none-eabi-addr2line -e "$elf" -f "$pc"
arm-none-eabi-objdump -d "$elf" | grep -E 'udf[[:space:]]+#7'
```

```text
0x000017dc
stumble
build/app/main.c:14
    17dc:	de07      	udf	#7
```

`stumble`의 14행, 기계어 `de07`까지 맞는다. 빌드 도구가 경로를 줄여 썼으므로 여기서 열 파일은 [34번의 main.c](examples/34-fault/main.c#L14)다. 빌드가 바뀌면 주소도 바뀐다. 현장에서는 `fault_site`를 미리 알 수 없다. 기록에서 읽은 PC와 그 장치에 배포했던 ELF를 한 쌍으로 보관한다.

### 연습과 풀이

1. `frame_valid`가 0이라면? **풀이** — 저장된 PC와 LR을 근거로 줄 번호를 단정하지 않는다. 스택 포인터가 스레드의 스택 범위를 벗어났는지, `stack_overflow`가 켜졌는지 먼저 살핀다.
2. 인터럽트 처리 중에 난 폴트도 현재 스레드를 종료하면 될까? **풀이** — `recoverable`이 0이다. 커널은 종료 요청을 거절한다. 복구 가능한 스레드라도 쥔 일반 뮤텍스는 자동으로 풀리지 않는다. 이 예제의 `victim`처럼 다른 자원을 들고 있지 않은지 따로 확인해야 한다.
3. 두 번째 폴트가 나면 첫 번째 PC도 남을까? **풀이** — `kw_fault_count`는 증가하지만 `kw_last_fault`는 덮어쓴다. 리셋 뒤 조사하려면 [크래시 기록](../../kw-rtos/include/kw/crash.h)의 `KW_CFG_CRASH_RECORD` 설정과 기록을 둘 메모리부터 확인한다.

**소스 따라가기** · [Arm 예외 진입](../../kw-rtos/arch/arm/kw_arm_fault.c) → [복구 판정](../../kw-rtos/kernel/kw_fault.c) → [기록 구조](../../kw-rtos/include/kw/kw_fault.h) → [원인 해석](../../kw-rtos/arch/arm/kw_arm_fault_text.c)

[이전 · 응용 개발](level2.md) · [길잡이](README.md) · [다음 · 커널과 부팅](level4.md)
