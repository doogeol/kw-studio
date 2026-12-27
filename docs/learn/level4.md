# 4단계 · 실행 결과에서 원인까지 추적하기

스레드와 장치 코드를 읽을 수 있다면 약 2시간 30분을 잡자. 여기서는 **어느 순간에 무슨 상태가 보장되는가**를 묻는다. 측정한 시점, 값을 출력한 시점, 매체에 값이 남는 시점이 다를 수 있다.

모든 명령은 저장소 맨 위에서 실행한다. 각 절의 전체 코드와 빌드 설정을 함께 열자. 40강과 42강은 00강과 같은 [시작 코드](../../kw-rtos/samples/native/main.c)를 링크한다. 41강과 43강에는 각자 `main`이 있다.

## 40. 깨웠는데 왜 아직 실행되지 않을까

**목표 · 35분** — 세마포어를 기다린 스레드가 준비 큐를 거쳐 CPU를 얻는 순간을 찾는다. 그 과정에서 커널이 지켜야 할 조건을 설명한다.

[전체 코드](examples/40-switch/main.c) · [빌드 설정](examples/40-switch/CMakeLists.txt) · [실행 기록](examples/40-switch/expected.txt)

우선순위 4인 `observe`가 더 급한 `high`(1)를 만든다. `high`가 선점했다가 빈 세마포어에서 멈춘다. 이제 `observe`가 `kw_sched_lock()`으로 선점을 잠시 미룬다. 이때 신호를 보내면 `high`는 어떤 상태일까?

```sh
app=docs/learn/examples/40-switch
python3 kw-rtos/scripts/kw --app "$app" build qemu_m3 --make -j2
python3 kw-rtos/scripts/kw -q --app "$app" run qemu_m3 lesson --timeout 10
```

```text
1. give 전 BLOCKED=1
2. high 실행
3. 잠금 중 READY=1, 해제 후 DEAD=1
```

마지막 줄의 앞쪽 값은 잠금 **안에서 저장**했다. `kw_sched_unlock()`에서 선점이 허용되자 `high`가 2번을 출력하고 끝났다. 그 뒤에 `observe`가 돌아와 두 값을 한 줄로 출력했다. 잠긴 구간에 출력 함수를 넣으면 전송을 기다리면서 실험 조건이 바뀔 수 있다.

### 소스는 이 순서로 읽는다

1. [공개 헤더](../../kw-rtos/include/kw/kw.h)에서 `enum kw_thread_state`와 `kw_sem_take`를 찾는다. [동기화 구현](../../kw-rtos/kernel/kw_sync.c)에서 같은 이름을 찾고 `sem_take_slow`까지 간다. 받을 신호가 없으면 이 스레드를 대기열에 넣는다. `sem_give_slow`는 기다리던 첫 스레드에 신호를 바로 넘긴다. 카운트는 증가하지 않는다.
2. [커널](../../kw-rtos/kernel/kw_kernel.c)에서 `kw_unblock → make_ready → enqueue_ready`를 따라간다. 대기열과 시간 제한을 정리하고 준비 큐에 넣는다. [코어 자료구조](../../kw-rtos/kernel/kw_internal.h)의 `ready_map`에서 비트 p가 켜져 있으면 우선순위 p 큐에 스레드가 있다. `rq_best`는 켜진 비트 중 번호가 가장 작은 것을 찾아 그 큐의 맨 앞을 고른다.
3. `kw_sched_unlock`에서 마지막 잠금을 풀면 `resched_core`가 다시 고르라고 요청한다. [Arm 포트](../../kw-rtos/arch/arm/include/kw_arch_cpu.h)의 `kw_arch_pend_switch`가 **PendSV**를 건다. PendSV는 급한 인터럽트 처리가 끝난 뒤에 실행할 수 있는 낮은 우선순위의 예외다.
4. [PendSV_Handler](../../kw-rtos/arch/arm/kw_arm_v7m.S)에서 `KW_CFG_FPU`가 꺼진 쪽을 읽는다. **문맥 전환**은 현재 스레드가 나중에 이어서 실행할 값을 저장하고 다음 스레드의 값을 복원하는 일이다. CPU가 r0~r3, r12, lr, pc, xPSR을 저장한다. 처리기는 스레드 스택 포인터(PSP)를 읽고 r4~r11을 더 저장한다. `kw_sched_swap`이 다음 스택 주소를 돌려주면 역순으로 복원한다. 처음 실행할 스레드도 [kw_arch_stack_init](../../kw-rtos/arch/arm/kw_arm_port.c)이 이 모양으로 만들어 둔다.

**두 코어에서 특히 중요한 규칙**이 있다. 준비 큐에 들어간 스레드는 어떤 코어에서도 실행 중이면 안 된다. 대기에 들어간 직후, 레지스터를 다 저장하기 전에 다른 코어가 깨우면 어떻게 될까? `make_ready`는 여전히 코어를 가진 스레드를 그 자리에서 실행 상태로 되돌린다. 두 코어가 같은 스택을 이어받는 일을 막는다. 다른 코어에 일을 보낼 때는 `push_waiting`, 일이 급한 스레드를 가져올 때는 `steal`에서 허용 코어 비트도 확인한다.

### 연습과 풀이

1. `kw_sched_lock`과 `kw_sched_unlock`을 둘 다 빼면 어떤 검사가 먼저 틀릴까? **풀이** — 이 단일 코어에서는 `give` 직후 `high`가 먼저 끝난다. `during`을 읽을 때 이미 `DEAD`라서 `READY` 검사가 실패한다. 잠금 해제 뒤에 읽은 종료 상태만 보면 이 차이를 놓친다.
2. 신호가 쌓여 있는 세마포어에서 하나 가져올 때도 전역 잠금이 필요할까? **풀이** — 기다리는 스레드가 없으면 객체 잠금만 잡아 개수를 줄인다. 대기와 깨우기는 먼저 짧은 경로의 잠금을 놓고 커널 잠금, 객체 잠금 순으로 다시 잡는다. [잠금 순서](../../kw-rtos/kernel/kw_internal.h)에서 `nwait`가 언제 올라가는지도 찾자. 두 경로가 서로의 변화를 놓치지 않게 한다.
3. 33강의 두 코어가 공유하는 합계를 `kw_sched_lock`으로 보호해도 될까? **풀이** — 다른 코어는 계속 돈다. 짧은 갱신에는 양쪽 모두 같은 `kw_spin_lock`과 `kw_spin_unlock`을 쓴다. 긴 작업은 공유 구역 밖에서 한다.

## 41. 인터럽트가 기다린 시간 재기

**목표 · 30분** — 인터럽트 요청부터 처리기 안의 첫 측정까지 걸린 시간을 두 번 재고, 무엇이 지연에 포함됐는지 설명한다.

[전체 코드](examples/41-irq/main.c) · [빌드 설정](examples/41-irq/CMakeLists.txt) · [가상 인터럽트 선](../../kw-rtos/tests/target/kernel/prio.overlay.dts) · [실행 기록](examples/41-irq/expected.txt)

인터럽트 요청을 **IRQ**라고 줄여 쓴다. `emu_m3_s`는 코어가 하나다. 이 펌웨어는 `KW_CFG_DRIVER_MODEL=0`으로 빌드해 장치 인터럽트를 직접 받는다. [인터럽트 제어기 코드](../../kw-rtos/arch/arm/kw_arm_irq.c)의 `kw_arch_irq_enable`로 8번 선을 켠다. 장치 없이 `kw_arch_irq_pend`로 CPU에 요청을 남긴다. 이런 요청을 **보류 중**이라고 한다.

| 측정 순서 | 두 실험에서 공통으로 하는 일 |
|---|---|
| 요청 전 | `kw_irq_lock()`으로 이 코어의 인터럽트를 가리고 이전 설정을 보관한다. `kw_arch_cycles_local()`로 시작 값을 읽는다 |
| 요청 직후 | 한 번은 반복 없이, 다음에는 `nop`이 든 반복문을 32번 돈다. 그동안 처리기가 실행되지 않았는지 검사한다 |
| 잠금 해제 | `kw_irq_unlock(key)`로 설정을 복원한다. [예외 진입 코드](../../kw-rtos/arch/arm/kw_arm_vectors.S)가 `kw_irq_dispatch`를 부르면 그 안에서 카운터 값을 기록한다 |
| 두 번 모두 끝난 뒤 | 각 기록에서 시작 값을 뺀다. 출력은 측정 구간 밖에서 한다 |

```sh
app=docs/learn/examples/41-irq
python3 kw-rtos/scripts/kw --app "$app" build emu_m3_s --make -j2
python3 kw-rtos/scripts/kw -q --app "$app" run emu_m3_s lesson --timeout 10 -- --schedule cycles
```

```text
IRQ 8, 횟수 2, 지연 49 → 305 사이클
```

`--` 뒤는 [시뮬레이터](../../kw-rtos/scripts/kwemu/__main__.py) 옵션이다. `cycles`는 명령에 따라 다른 비용을 부여한다. 기본 `lockstep`은 한 명령에 한 클록을 쓴다. 두 값을 섞어 비교하면 안 된다.

차이는 256사이클이다. 반복 횟수 검사와 분기도 포함된다. 49에도 요청 함수, 잠금 해제, 예외 진입과 처리기 분기 비용이 들어 있다. 측정한 것은 이 빌드와 모델에서의 두 구간이다. 컴파일러나 최적화 옵션이 달라지면 수치가 달라질 수 있다. 실제 입력 핀부터의 최악 지연을 보장하려면 실물에서 가장 긴 잠금 구간, 더 급한 인터럽트, 메모리 대기가 겹치는 조건을 재야 한다.

### 연습과 풀이

1. 시간을 틱으로 읽으면 왜 차이가 사라질 수 있을까? **풀이** — 두 구간이 모두 한 틱 안에서 끝나면 차이가 0틱이다. 여기서는 [DWT 사이클 카운터를 켜는 코드](../../kw-rtos/arch/arm/kw_arm_port.c)와 [읽는 코드](../../kw-rtos/arch/arm/include/kw_arch_cpu.h)를 함께 확인한다. 카운터가 없는 포트에서 읽은 0은 지연 0을 뜻하지 않는다.
2. 마스크를 푸는 대신 잠금을 한 겹 더 쌓았다가 안쪽만 풀면? **풀이** — 안쪽의 `key`는 이미 막혀 있던 상태다. 바깥쪽까지 역순으로 풀어야 요청이 처리된다. 그 전에 `hits`를 기다리면 실습이 멈춘다.
3. 같은 선에 연달아 두 번 요청하면 두 번 처리할까? **풀이** — [아키텍처 계약](../../kw-rtos/include/kw/kw_arch.h)에 따르면 첫 처리를 시작하기 전에 쌓인 요청은 하나가 된다. 횟수를 보존하려면 장치의 카운터나 큐에서 따로 읽어야 한다.

**잠금 선택** · 선점만 미루려면 `kw_sched_lock`, 이 코어의 커널 관련 인터럽트를 막으려면 `kw_irq_lock`, 다른 코어도 같은 데이터에서 제외하려면 스핀락을 쓴다. 이 이미지의 마스크는 PRIMASK다. [설정](../../kw-rtos/include/kw/kw_config.h)에서 `KW_CFG_KERNEL_IRQ_PRIO`를 0이 아닌 값으로 정한 Cortex-M3는 BASEPRI로 덜 급한 범위만 막는다. 그 범위 밖에서 선점하는 처리기는 커널을 호출하면 안 된다.

## 42. 잘못된 요청 뒤에 정상 쓰기도 실패한다면

**목표 · 35분** — 저장 범위를 검사하는 여러 지점을 구분하고, 최초 거절 기록을 읽어 다음 행동을 결정한다.

[전체 코드](examples/42-guard/main.c) · [빌드 설정](examples/42-guard/CMakeLists.txt) · [실행 기록](examples/42-guard/expected.txt)

**가드**는 장치나 메모리로 내보낼 범위가 맞는지 확인하는 코드다. 상위 계층에서 한 번 확인했어도 단위를 바꾸거나 주소를 더하는 사이에 값이 틀릴 수 있다.

이 실험에서만 쓰는 [RAM 디스크](../../kw-rtos/include/kw/blockdev.h)는 64바이트씩 두 블록이다. 배열은 세 블록 크기로 잡고 마지막 64바이트가 바뀌지 않았는지도 검사한다. 먼저 0번을 지워 `0xFF`로 만든다. 이어서 존재하지 않는 2번을 지워 본다. 다음에는 **실험용 객체의 블록 수만** 3으로 바꿔 같은 요청을 보낸다. 장치에 처음 등록한 128바이트 한도는 별도로 남아 있다. 제품에서는 이 필드를 직접 고치지 않는다.

```sh
app=docs/learn/examples/42-guard
python3 kw-rtos/scripts/kw --app "$app" build qemu_m3 --make -j2
python3 kw-rtos/scripts/kw -q --app "$app" run qemu_m3 lesson --timeout 10
```

```text
입구 거절=-3, 쓰기 차단=0
최종 거절=-20, 위치=8, 시작=128, 길이=64
쓰기 차단=1, 정상 범위 지우기=-20, 읽기=0, 값=255
```

[ramdisk.c](../../kw-rtos/drivers/block/ramdisk.c)의 `ram_op`에서는 블록 단위로, `ram_at`에서는 바이트 단위로 본다. 첫 요청은 입구에서 `KW_EINVAL`로 끝난다. 둘째 요청은 입구를 통과한다. 마지막 검사에서 시작 128, 길이 64인 구간이 디스크를 벗어난다. 위치 8은 검사 지점 `KW_GUARD_SITE_RAMDISK`를 가리킨다. 블록 번호는 2다.

`KW_CFG_STORAGE_GUARD=2`에서는 [최초 기록](../../kw-rtos/lib/guard/kw_guard.c)을 보존하고 발생 횟수를 센다. `KW_CFG_STORAGE_GUARD_LATCH=1`이면 한 번 걸린 뒤 다음 리셋까지 모든 저장 장치의 쓰기와 지우기를 차단한다. 그래서 블록 수를 복구해도 0번 지우기가 `KW_EGUARD`로 끝난다. 안전한 읽기는 가능하다. 이때는 쓰기 재시도를 멈추고 `kw_guard_get`으로 첫 기록을 확보한다. 기록용 훅 안에서 저장 장치에 다시 쓰면 같은 잠금에서 막힐 수 있다.

### 어느 계층의 문제일까

| 검사 | 기준 | 문제가 있을 때 |
|---|---|---|
| L1 연결 | 보고된 용량과 별도 근거를 맞춘다. 여기서는 블록 크기 × 개수를 실제 배열 크기와 비교한다 | 장치 연결을 거절한다 |
| L2 입구 | 호출자가 넘긴 블록·바이트 번호와 길이 | `KW_EINVAL` |
| L3 구획 | 파티션, 파일 시스템, 부트 슬롯의 경계. 이번에는 블록 장치를 직접 불러 이 층을 생략했다 | 범위 오류면 `KW_EINVAL` |
| 쓰기 권한 | 주소가 유효해도 닫힌 부트 슬롯, 읽기 전용 구역인지 확인한다 | `KW_EPERM` |
| L4 명령 직전 | 실제 명령의 주소·길이, 별도 한도와 그 반전값, 명령 형식의 한계 | `KW_EGUARD`와 검사 지점 |

메모리 쪽도 따라가자. [M1](../../kw-rtos/include/kw/guard.h)은 읽어 온 데이터가 실행 중인 이미지에 덮어써지는지 본다. [M2](../../kw-rtos/include/kw/dma_map.h)는 장치가 버퍼에 닿을 수 있는지 살핀다. [M3](../../kw-rtos/drivers/dma/dma_core.c)는 전송을 시작하기 직전 실제 버스 범위를 본다. 이 방어는 해당 드라이버를 통과하는 요청을 전제로 한다. 직접 레지스터에 쓰는 코드를 격리하지는 않는다.

### 연습과 풀이

1. 32비트 변수에서 `start + count <= limit`만 검사하면 왜 위험할까? **풀이** — `start=0xfffffff0`, `count=32`면 합이 16으로 돌아온다. [kw_span_ok](../../kw-rtos/include/kw/span.h)는 `start <= limit`부터 확인한 다음 `count <= limit - start`를 검사한다.
2. 부트 슬롯 쓰기가 `KW_EPERM`으로 실패했다. 버퍼 크기를 줄이면 될까? **풀이** — [영역 검사](../../kw-rtos/lib/guard/kw_guard_area.c)와 [파티션 속성](../../kw-rtos/include/kw/partition.h)을 본다. 업데이트 API가 작업할 슬롯만 열고 닫게 둔다. 수동으로 연 구역은 모든 스레드에 열리며 읽기 전용 구역은 열 수도 없다.
3. 23강의 eMMC 파티션에서 시작 단위 2, 길이 3은 몇 바이트일까? **풀이** — 파티션 기준 1,024바이트부터 1,536바이트다. [파티션 API](../../kw-rtos/include/kw/storage.h)의 단위는 eMMC에서 512바이트다. 파일 시스템용 블록을 1,024바이트로 묶어도 이 단위는 그대로다.

## 43. 새 펌웨어가 멈추면 무엇이 부팅될까

**목표 · 50분** — ROM부터 응용까지 기계어를 연결한다. 설치 도중 전원이 끊긴 경우와 시험 부팅 뒤 확정하지 못한 경우를 나눠 설명한다.

[전체 펌웨어](examples/43-chain/main.c) · [빌드 설정](examples/43-chain/CMakeLists.txt) · [장치 설정](../../kw-rtos/samples/boot_shell/kwref_arm_m3.overlay.dts) · [다섯 시험의 기록](examples/43-chain/expected.txt)

**슬롯**은 이미지 하나를 둘 저장 구역이다. `ref_m3`에서는 BL1에 1·2번, 펌웨어에 3·4번을 쓴다. ROM은 리셋 직후 실행되는 코드다. BL1은 그 뒤 클록을 맞추고 펌웨어를 고르는 선택 단계다. 워치독은 정한 시간 안에 응답이 없으면 시스템을 다시 시작시키는 타이머다. 세 프로젝트가 따로 빌드되므로 이미지 형식, 위치, RAM에 남기는 정보가 [부트 계약](../boot-contract.md)과 맞아야 한다.

### 세 파일을 만들고 한 번에 실행한다

`ref_m3`의 eMMC, UART와 두 코어를 함께 다루려면 [chain-test](../../chain-test/README.md)를 쓴다. 첫 두 줄에서 경로를 정한 뒤 같은 셸에서 이어서 실행한다. 괄호 안에서만 폴더를 바꾼다.

```sh
app=docs/learn/examples/43-chain
b="$PWD/$app/build"
(cd kw-rom && cmake --preset ref_m3-make -B "$b/rom" && cmake --build "$b/rom" -j2 --target rom_bin)
(cd kw-bl1 && cmake --preset ref_m3-make -B "$b/bl1" && cmake --build "$b/bl1" -j2 --target image)
python3 kw-rtos/scripts/kw --app "$app" build ref_m3 --make -j2
python3 chain-test/run.py --board ref_m3 --rom "$b/rom/rom.bin" --bl1 "$b/bl1/bl1.img" \
  --fw "$b/ref_m3-make/images/lesson/lesson.img" \
  --scenario good direct trial-by-firmware fw-trial-hang install-cut
```

마지막 명령의 표준 출력이다. 펌웨어의 UART는 시험기가 사용한다. 화면에 보이는 것은 시험기의 판정이다. 대괄호 안 시간은 PC에 따라 바뀐다.

```text
chip kwref_arm_m3 4B03, 2 x cortex-m3, board ref_m3, medium emmc-boot, 16384 bytes of ROM
ok      image bl1.img: BL1 version 0x1 for 4B03:0011
ok      image lesson.img: firmware version 0x1 for 4B03:0011; no stand-in
ok      good                      ROM, BL1 slot 1, firmware slot 3; core 1 released  [3.0 s]
ok      direct                    ROM, firmware slot 3, bl1_slot 0  [0.6 s]
ok      trial-by-firmware         trial word, request with 10 s, reset; slot 4 once with how 2; confirmed, how 1; on both paths  [5.2 s]
ok      fw-trial-hang (C4 C5)     once with how 2 behind the BL1, once on the direct path; then always the old firmware  [5.6 s]
ok      install-cut               30 cuts on both paths: never a header without its payload or its trial word; after 3 of them the BL1 tries the new image once; then, and after all others at once, slot 3; a second installation works  [27.7 s]
5 passed, 0 failed, 0 not run
```

`4B03:0011`은 칩과 보드 번호다. `no stand-in`은 이번에 만든 `lesson.img`가 실제 kw-rtos 펌웨어라는 뜻이다. 장애를 넣는 시험에서는 [시험 코드](../../chain-test/scenarios.py)가 따로 만든 짧은 정지 이미지도 쓴다.

| 시험 | 어떤 상태를 만들었나 | 확인한 행동 |
|---|---|---|
| `good` | 네 슬롯이 모두 확정됨 | ROM → BL1 1번 → 펌웨어 3번. 두 번째 코어도 시작한다 |
| `direct` | BL1이 없고 펌웨어가 직접 부팅을 허용함 | ROM → 펌웨어 3번. `bl1_slot`은 0이다 |
| `trial-by-firmware` | 3번에서 실행 중에 같은 펌웨어의 버전을 높인 이미지를 4번에 둔다 | 셸로 `update trial 4 10`을 요청한다. 4번에서 시험 시작(`how 2`) 후 `update confirm`을 보내면 다음에는 확정 시작(`how 1`)이다 |
| `fw-trial-hang` | 4번이 시험 중 멈춰 확정하지 못함 | 시험기가 리셋을 일으킨다. 이 빌드에서는 한 번 시도한 뒤 3번으로 돌아온다 |
| `install-cut` | 짧은 이미지를 전송하고 쓰기마다 전부·절반·4분의 1만 반영해 다시 시작한다 | 두 경로에서 총 30회. 본문이나 시험 표시가 빠진 새 헤더를 채택하지 않는다. 재설치도 된다 |

### 코드에서 부팅과 갱신을 따라간다

1. [ROM의 시작](../../kw-rom/subsys/boot/rom_main.c)에서 `request_take`와 `scan`을 읽고 [이미지 선택](../../kw-rom/subsys/boot/rom_image.c)으로 넘어간다. 칩과 보드, 크기, 버전 조건, 데이터 손상을 찾는 검사값(CRC)을 확인한다. CRC로 작성자를 인증할 수는 없다.
2. [BL1 시작](../../kw-bl1/subsys/boot/bl1_main.c)과 [펌웨어 선택](../../kw-bl1/subsys/boot/bl1_image.c)을 읽는다. BL1은 시험 시작을 매체에 기록할 수 있다. 직접 부팅 경로의 ROM은 매체에 쓰지 않는다. RAM의 일회성 요청은 전원이 끊기면 사라진다.
3. [공유 RAM 배치](../../kw-rtos/include/kw/boot_share.h)에서 +4는 정보, +36은 다음 시작 요청, +48부터는 다른 코어를 깨우는 자리다. [리셋 코드](../../kw-rtos/arch/arm/kw_arm_reset.S)가 `main` 전에 [kw_boot_init](../../kw-rtos/subsys/boot/kw_boot.c)을 부른다. [코어 시작 코드](../../kw-rtos/arch/common/kw_smp_start.c)가 각 코어의 응답을 확인한다. 실습의 `inspect`는 `kw_boot_info()`가 돌려준 복사본을 읽는다.
4. [업데이트 헤더](../../kw-rtos/include/kw/update.h)에서 호출 순서를 보고 [구현](../../kw-rtos/subsys/boot/kw_update.c)에서 쓰기 순서를 본다. 매번 저장 장치를 준비한 뒤 `kw_update_init()`을 호출한다. `kw_update_begin`으로 대상 슬롯을 고른다. `kw_update_write`는 이미지 파일을 조각별로 받고 처음 512바이트에서 헤더를 검사한다. `kw_update_finish`는 본문을 다시 읽어 CRC를 확인한 뒤 **시험 표시를 먼저, 유효한 헤더를 마지막에** 쓴다.
5. [셸 명령 구현](../../kw-rtos/subsys/boot/kw_update_shell.c)과 [시험기가 보내는 명령](../../chain-test/bench.py)을 대조한다. 설치를 마치면 바로 `kw_update_trial`을 호출하거나 취소할 슬롯을 확인하고 `kw_update_revoke`로 철회한다. BL1 경로에서는 다른 원인의 리셋도 새 펌웨어의 시험을 시작할 수 있다. 새 이미지에서 `kw_update_result()`를 읽고 필수 장치와 데이터가 정상일 때만 `kw_update_confirm()`으로 확정한다. 시험 중인 워치독을 먼저 재설정하거나 계속 연장하면 복귀 기회를 잃을 수 있다.

이 시험은 10초 요청이 전달됐는지 검사한다. 기준 칩의 실제 워치독, 전원 회로와 실제 eMMC의 정전 동작은 확인할 수 없다. `install-cut`에서 서로 다른 시점의 매체 내용을 만들어 보는 일과 실제 전압을 끊어 보는 일에는 차이가 있다.

### 연습과 풀이

1. 설치 중 본문 절반이 쓰인 뒤 정전이 났다. 새 버전 번호가 더 높으니 부팅될까? **풀이** — 정상 갱신은 먼저 대상의 이전 헤더를 무효화한다. 본문 검사와 시험 표시가 끝나기 전에는 유효한 새 헤더가 없다. 확정된 3번을 유지한 시험에서는 3번으로 간다.
2. `kw_update_finish`가 성공하자마자 전원이 끊겼다. 4번의 시험 표시와 RAM 요청 중 무엇이 남을까? **풀이** — 매체의 표시는 남고 RAM 요청은 사라진다. BL1은 그 표시를 보고 4번을 시험할 수 있다. 직접 경로에서는 확정된 3번이 있고 새 요청이 없으므로 3번이 선택된다.
3. 새 이미지가 셸을 띄웠지만 필수 장치가 응답하지 않는다. 확정해도 될까? **풀이** — 확정하지 않는다. 실제 제품이라면 필요한 장치와 데이터 검증을 통과한 뒤 확정한다. 기존 이미지로 돌아왔을 때는 갱신 결과와 `kw_update_slot`의 상태를 함께 읽는다. 정전으로 RAM의 요청 표시가 사라졌다면 결과에 복귀가 표시되지 않을 수 있다.

**혼자 읽을 때의 출발점** · 응용에서 궁금한 함수 하나를 고른다. `include/kw`에서 인자·호출 위치·실패 조건을 적고, `kernel`이나 `subsys`에서 상태가 바뀌는 곳을 찾는다. CPU가 바뀌는 지점은 `arch`로, 실제 명령은 `drivers`로 따라간다. 마지막으로 해당 보드 설정과 [시험의 판정 코드](../../chain-test/contract.py)를 대조한다. 예를 들어 43강에서 4번이 왜 거절됐는지 찾을 때는 정보 블록의 `reject[3]`부터 거꾸로 읽어도 된다.

[이전 단계](level3.md) · [과정 지도](README.md) · [API 빠른 찾기](cheatsheet.md)
