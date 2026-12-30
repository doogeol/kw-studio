# Cortex-M3 16코어를 QEMU로 돌리기

`qemu_m3_c16` 보드는 메모리 하나를 함께 쓰는 Cortex-M3 코어 16개에서 kw-rtos를 SMP로 돌린다. 첫 실행 때 QEMU 공식 Git에서 소스를 받고 이 저장소의 `kw-emu-m3` 머신을 넣어 자동으로 빌드한다. 이미 설치한 QEMU는 건드리지 않는다. 코어 하나짜리 기계는 [qemu.md](qemu.md)에 있다.

기본 클록은 **150MHz**다. 보드의 `KW_CFG_CPU_HZ`가 이미지와 QEMU의 `cpu-hz`에 함께 적용된다. 각 코어에서 SysTick은 150,000사이클마다 인터럽트를 발생시킨다. 1,000Hz에서 1ms다. `smp_policy`는 16개 코어의 리로드 레지스터가 149,999인지 확인한다.

- [QEMU 빌드하기](#qemu-빌드하기)
- [돌려 보기](#돌려-보기)
- [셸과 인터럽트 배정](#셸과-인터럽트-배정)
- [1ms 스케줄링과 VSYNC](scheduling-vsync.md)
- [기계](#기계)
- [두 가지 실행 방식](#두-가지-실행-방식)
- [테스트](#테스트)
- [무엇을 보여 주지 않나](#무엇을-보여-주지-않나)
- [라이선스](#라이선스)

## QEMU 빌드하기

처음 한 번은 네트워크와 빌드 도구가 필요하다. 펌웨어에는 Python 3.11 이상과 CMake 3.21 이상, QEMU 11.2.0에는 Python 3.12 이상과 venv가 필요하다.

```sh
# Ubuntu
sudo apt install git build-essential cmake ninja-build pkg-config python3-dev python3-venv python3-pip flex bison patch libglib2.0-dev libpixman-1-dev libfdt-dev gcc-arm-none-eabi
# macOS. Xcode 명령줄 도구와 Arm 배포판의 arm-none-eabi-gcc도 필요하다 (BUILD.md)
brew install cmake ninja pkgconf glib pixman python@3.12
```

`kw-rtos` 디렉터리에서 다음 두 명령으로 확인한다. 첫 명령은 펌웨어만 빌드한다. 둘째 명령은 QEMU가 없으면 준비한 뒤 바로 펌웨어를 실행한다.

```sh
python3 scripts/kw build qemu_m3_c16 -t smp_stress_swlock
python3 scripts/kw run qemu_m3_c16 smp_stress_swlock
```

- `scripts/kwqemu_build.py`가 QEMU의 `v11.2.0` 태그만 얕게 복제하고 커밋을 확인한다. QEMU의 구성 단계에서 필요한 하위 프로젝트도 받는다.
- Git 작업 트리는 `build/kwqemu/src/qemu-11.2.0`, 실행 파일은 `build/kwqemu/build/qemu-system-arm`이다. 이 디렉터리들은 Git에 올리지 않는다. 다음 실행부터는 같은 소스를 쓰고 Ninja가 변경분만 빌드한다.
- 머신을 수정할 때는 [kw-emu-m3.c](../third_party/qemu-kw-emu-m3/files/hw/arm/kw-emu-m3.c)를 직접 편집하고 같은 실행 명령을 반복한다. [파일 추가와 패치 관리](../third_party/qemu-kw-emu-m3/README.md)에 자세한 절차가 있다.
- QEMU의 자동 빌드는 논리 CPU 수의 절반(최소 1개)과 `CMAKE_BUILD_PARALLEL_LEVEL` 중 작은 값으로 작업 수를 정한다. 직접 지정하려면 `python3 scripts/kwqemu_build.py --jobs 2 --vblank`를 실행한다. 실행 파일의 경로가 표준 출력에 나온다. 이미 빌드한 전용 QEMU를 쓰려면 `KW_QEMU_SMP`에 그 경로를 지정한다. 이때 자동 빌드는 생략된다.
- 소스 압축 파일이 있으면 첫 빌드 때 `python3 scripts/kwqemu_build.py --tarball /경로/qemu-11.2.0.tar.xz`로 SHA-256을 확인하고 사용할 수 있다. `--dir DIR`을 주면 별도 트리에 빌드하고 `DIR/install/bin`에 설치한다.

### 가상환경이나 QEMU 기능 확인

`VENV creation subprocess failed`가 나오면 `build/kwqemu/build/kw-configure.log`에서 선택한 Python 경로와 먼저 실패한 명령을 확인한다. 자동 검색에 실패하면 Python 3.12 이상을 지정한다. 아래 명령은 임시 위치에서 가상환경 생성을 시험한 다음 실제 QEMU 빌드를 재시도한다.

```sh
unset KW_QEMU_SMP
export PYTHON="$(command -v python3.12)"
"$PYTHON" -B build/kwqemu/src/qemu-11.2.0/python/scripts/mkvenv.py create "$(mktemp -d)/pyvenv"
"$PYTHON" scripts/kwqemu_build.py --vblank
```

첫 빌드가 소스를 받기 전이면 마지막 명령을 먼저 실행한다. Ubuntu에서는 선택한 Python 버전에 맞는 `venv` 패키지를 설치한다. macOS의 Homebrew에서는 `$(brew --prefix python@3.12)/bin/python3.12`도 쓸 수 있다.

직접 지정한 `KW_QEMU_SMP`를 검사하려면 `python3 scripts/kw doctor --require qemu_m3_c16`을 쓴다. 기본 패킷 모드는 `ipi-ack`와 `ipi-packet`, VSYNC 예제는 `frame-irq`, 수직 블랭킹 예제는 `vblank`까지 확인한다. 기존 32라인 이미지만 확인할 때는 `python3 scripts/kwqemu_build.py --legacy`를 쓴다.

## 돌려 보기

샘플을 계속 출력하는 예제는 다음과 같이 실행한다.

```sh
python3 scripts/kw build qemu_m3_c16 -t smp_demo
python3 scripts/kw run qemu_m3_c16 smp_demo             # 끝내기: Ctrl-C
```

앞에서 실행한 `smp_stress_swlock`은 다음과 같은 결과를 출력한다. 호스트가 바쁠 때는 더 오래 걸린다. 하나라도 틀리면 `BAD`가 나오고 종료 상태가 0이 아니다.

```text
ok   cores that met 65535
ok   cores that did all their rounds and were woken 16
ok   count under the spinlock 480000
ok   pairs seen half written 0
ok   atomic count 480000
ok   count under the mutex 20000
ok   calls on other cores 10240
ok   moves 10000
ok   threads on a wrong core 0
```

- `cores that met`: 코어마다 고정한 스레드 16개가 인터럽트를 막은 채 서로를 기다린다. 16개가 동시에 돌지 않으면 끝나지 않는다. 65535는 비트 16개다.
- `count under the spinlock`: 스레드 24개가 스핀락 안에서 보통 변수를 20000번씩 더한 합이다. 한 번이라도 겹치면 모자란다. `atomic count`는 `kw_atomic_inc()`로 센 합이다.

## 셸과 인터럽트 배정

`kw-rtos`에서 전체 빌드 후 셸을 실행한다. 이전 QEMU로 띄운 셸에는 변경이 적용되지 않는다. `KW_QEMU_SMP`로 외부 실행 파일을 지정한 경우 아래 명령을 실행하기 전에 `unset KW_QEMU_SMP`로 자동 빌드를 사용한다.

```sh
export CMAKE_BUILD_PARALLEL_LEVEL=2 CTEST_PARALLEL_LEVEL=1
python3 scripts/kw build qemu_m3_c16 -j2
python3 scripts/kw run qemu_m3_c16 native_mod
```

`kw>`에서 `cores`로 온라인 코어를, `irqs`로 빌드에 적용된 배정표를 본다. `ps`는 셸 스레드가 실행된 코어와 전환 횟수를 보여 준다. 기본 설정은 스레드를 만들 때 코어를 고른 뒤 그대로 유지한다. `taskset`으로 명시적으로 변경할 수 있다. Ctrl-C로 종료한다.

| 항목 | 담당 코어 |
|------|-----------|
| 콘솔 수신 IRQ 0 | 코어 0. 부팅 초기에 켜고 수신한 바이트를 256바이트 링에 넣는다. 입력이 없으면 셸은 세마포어에서 기다린다. |
| 전역 시간 갱신 | `native_mod`에서 코어 1이 담당한다. 각 코어의 SysTick과 PendSV는 로컬로 유지한다. |
| IRQ 1~223 | IRQ 번호를 16으로 나눈 나머지. 예를 들어 IRQ 3과 19는 코어 3에 배정된다. |
| IPI 224~239 | 수신 코어 번호에 224를 더한 전용 IRQ를 쓴다. 예를 들어 코어 7은 IRQ 231만 IPI로 활성화한다. |

`irqs`의 첫 표에는 코어마다 일반 IRQ 14개와 전용 IPI 번호가 표시된다. 장치가 연결되지 않은 라인도 나온다. 현재 셸에서 발생하는 외부 장치 IRQ는 콘솔 하나다. 같은 라인은 항상 같은 코어가 처리한다. 각 코어의 부하는 실제로 들어오는 IRQ 빈도와 처리 시간에 따라 달라진다.

둘째 표는 [패킷 메일박스](qemu-ipi-design.md)의 목적지별 통계다. `REQ`는 수락한 요청 수, `MERGED`는 그중 이미 대기 중인 빠른 요청에 병합한 수다. `PEAK`는 깨우기 큐의 최대 깊이, `FULL`은 포화로 거절한 수, `STALE`은 무효화된 수면 요청 수다. `QUEUED`는 남은 깨우기 수, `WOKEN`은 성공한 깨우기 수, `CALLS`는 원격 호출 수, `IPI_ASSERT`는 장치가 IPI 입력을 올린 횟수다. 동기 세마포어 해제 등은 `WOKEN`에 포함되지 않는다.

`KW_CFG_IRQ_AFFINITY=1`은 이 보드의 [kw_irq_affinity.h](../boards/qemu_m3_c16/kw_irq_affinity.h)에서 라인별 담당 코어를 정한다. 새 장치를 추가할 때는 QEMU 머신의 인터럽트 신호도 해당 코어의 NVIC에 연결한다. 초기 장치의 IRQ는 코어 0에 둔다. 모든 코어가 시작해야 하며, 아직 온라인이 아닌 코어의 라인은 활성화할 수 없다. 기본 설정을 쓰는 다른 보드는 기존 `KW_CFG_IRQ_CORE`를 유지한다.

## 기계

`scripts/kwemu`의 칩 `emu_m3_c16`과 기본 레지스터를 공유한다. QEMU의 콘솔에 인터럽트 마스크 레지스터를 추가했다.

| 주소 | 내용 |
|------|------|
| `0x00000000` | ROM 16 KB. 실행기가 `tests/target/kernel/stub.S`를 넣는다. ROM 코드 대신 부트 규약대로 펌웨어를 시작한다 |
| `0x10000000` | 코드 RAM 128 KB (`code-ram-size`) |
| `0x20000000` | 데이터 RAM 64 KB (`data-ram-size`) |
| `0x40000000` | 콘솔. `+0` 출력, `+4` 종료 코드, `+8` 입력, `+12` 상태, `+16` IRQ 마스크(비트 0 수신, 비트 1 송신 가능, 초기값 0) |
| `0x40001000` | 코어 번호, 코어 수, [패킷 전송·수신, 가상 시간 및 통계](qemu-ipi-design.md#4-qemu-레지스터). `ipi-packet=on,ipi-irq=224` |
| `0x40002000` | 락 셀. `KW_ATOMIC_SYNCLOCK`용 |
| `0x40010000` | `frame-irq=on`에서 화면 타이머와 버퍼 교체. IRQ 3, 코어 3 |
| `0x40010040` | 독립적인 캡처 타이머. IRQ 11, 코어 11 |
| `0x40010080` | `vblank=on`에서 [블랭킹 설정과 반영 통계](scheduling-vsync.md#qemu-레지스터) |

코어마다 NVIC, SysTick, MPU가 따로 있다. 코어 수는 `-smp 1`부터 `-smp 16`까지이고 실행기가 이미지의 `KW_CFG_NUM_CORES`에 맞춘다. 실행기는 장치 트리에서 패킷 모드를 선택한다. 이 모드의 NVIC에는 외부 라인이 240개 있다. IRQ 224~239는 일반 장치가 등록할 수 없다. [기존 모드용 오버레이](../tests/target/qemu_smp/legacy.overlay.dts)를 사용하는 비교 이미지에서는 외부 라인이 32개이고 IPI가 IRQ 31이다. 기존 모드에서만 `ipi-ack=on`으로 요청을 핸들러가 거둘 때까지 유지할 수 있다.

패킷 모드에서 `kw_time_us()`와 `kw_arch_busy_wait()`는 공용 가상 시계를 쓴다. 전역 틱 담당 코어는 인터럽트가 막혀 있는 동안 지난 주기도 반영한다. 다른 코어의 SysTick은 계속 로컬 스케줄링에 쓰인다.

보드는 `KW_CFG_SMP_START_POLLS`를 크게 잡는다. 코어 하나가 호스트 스레드 하나라서, 호스트가 바쁘면 첫 명령이 몇 밀리초 늦게 실행되기 때문이다. 기본값이면 코어 0이 늦은 코어를 빼고 시작하는 일이 있다.

## 두 가지 실행 방식

| 방식 | 뜻 | 쓸 곳 |
|------|-----|-------|
| `mode=mt` | 코어마다 호스트 스레드 하나. 코어들이 정말로 동시에 돈다. 실행할 때마다 순서가 다르다. `kw run`도 이 방식이다 | 락과 메모리 배리어의 잘못 찾기 |
| `mode=icount` | 스레드 하나가 코어를 번갈아 돌리고 시간을 명령 수로 센다. 같은 `shift`면 결과가 늘 같다 | 문제 재현, 디버깅 |

실행기를 직접 부르면 방식을 고르고 변수도 볼 수 있다. 모든 인수는 `run_qemu_smp.py --help`에 나온다.

```sh
R="tests/emu/qemu/run_qemu_smp.py build/qemu_m3_c16/images"
python3 $R/smp_stress_swlock/smp_stress_swlock.elf mode=mt repeat=20
python3 $R/smp_demo/smp_demo.elf mode=icount seconds=60 "text=sample 100" "expect=work_done[*]:+"
```

(zsh에서는 `$R` 대신 `${=R}`로 쓴다.)

`cpu-hz=150000000`은 타이머와 펌웨어 계산의 기준이다. `icount`에서는 실행 명령 하나에 `2^shift` ns를 배정한다. 같은 주파수에서도 `shift`에 따라 작업이 점유하는 가상 시간이 달라진다. 실제 Cortex-M3의 명령별 지연과 버스 대기 시간은 대상 장치에서 측정한다.

`kw-emu-m3`에서 `mt-yield=on`이 기본이다. 잠금을 기다리는 Cortex-M3가 `YIELD`를 실행하면 해당 호스트 스레드가 실행 순서를 양보한다. 호스트의 실행 가능한 CPU가 16개보다 적을 때 잠금을 쥔 코어에 실행 기회가 돌아오는 데 도움이 된다. 게스트 IRQ를 만들거나 틱을 추가하지 않는다. `-machine kw-emu-m3,mt-yield=off`로 종전 동작과 비교할 수 있다. `icount`는 기존 QEMU의 순환 실행을 그대로 쓴다.

`smp_app_native`는 0번 코어와 보조 코어가 한 쌍씩 같은 값에 각각 4,096번 더한 뒤 합이 8,192인지 확인한다. 계산 시점을 엇갈리게 하는 짧은 지연은 Cortex-M에서 `NOP`을 쓴다. 상대 코어의 완료를 기다릴 때만 `YIELD`를 쓴다. 정상 부팅은 `st_rounds = 15`, `started = 65535`다. `smp_planted_atomic`은 마지막 코어에서 증가 한 번을 누락시킨다. `st_rounds = 14`, `st_word = 8191`, 종료 코드 `0xf005`가 모두 확인돼야 이 대조 시험을 통과한다.

`mt`에서는 호스트 스레드 16개가 바쁘다. 틱은 호스트 시계를 따르므로 걸린 시간으로 판정하지 않는다. `smp_demo`의 `work_done`은 `mt`에서 코어마다 크게 다를 수 있고, 어떤 코어는 거의 0이다. 작업 스레드가 뮤텍스 하나를 두고 줄을 서서 쉬는 코어가 많고, 기본 설정에서 깨어난 스레드는 생성 시 배정한 코어로 돌아가기 때문이다. 모든 코어가 도는지는 스레드를 코어에 고정한 `smp_stress_*`로 본다.

## 테스트

```sh
python3 scripts/kw build qemu_m3_c16 -t check-qemu
```

전체 빌드를 마쳤다면 일부 시험만 골라 실행할 수도 있다. `-V`로 처리 건수와 측정값을 확인한다.

```sh
ctest --test-dir build/qemu_m3_c16 -R 'smp_(routes|mailbox|irq|wake|slots|pressure|bench|deadline|policy|urgent|vsync|vblank|cost|fan|port_conf)' -V
```

보드 전체를 빌드하면 다음 명령으로 실행 파일의 벡터를 따로 검증할 수 있다. CI도 같은 검사를 실행한다.

```sh
python3 -B tests/emu/qemu/check_smp_vectors.py build/qemu_m3_c16/images
```

검사기는 각 `.bin`의 외부 인터럽트 벡터를 같은 이름의 ELF 핸들러 주소와 비교한다. 패킷 이미지에서는 IRQ 0~223이 일반 진입점이고 224~239가 코어별 IPI다. 기존 방식은 마지막 31번만 IPI다. 단일 코어 이미지에서는 IPI 핸들러가 없어야 한다. 벡터 테이블 크기, 정렬과 Thumb 주소의 최하위 비트도 확인한다.

전체 시험 시간은 호스트의 부하에 따라 달라진다. QEMU를 준비할 수 없으면 테스트 시작 전에 오류를 알린다.

| 테스트 | 보는 것 |
|--------|---------|
| `smp_port_conf` | `icount`의 `shift=3,4`에서 코어 4의 IRQ 20과 36으로 마스킹, 중첩, 활성화를 검사하고 시간 대기와 SMP 동작을 확인한다 |
| `smp_mailbox*` | 송신자·목적지, 오프라인, 포화, 병합, FIFO 순서와 순환, 신호가 올라간 상태의 보드 리셋과 4틱 동안 인터럽트를 막은 뒤의 시간 보정을 검사한다 |
| `smp_routes_*` | 자신을 제외한 240개 송수신 조합에서 실제 예외 번호와 실행 코어를 확인한다 |
| `smp_wake_*` | 만료·종료·재사용, FIFO 포화 중 CALL과 재스케줄링, 변경한 코어 배정을 확인한다. 이어 송신 코어 15개가 코어 7의 서로 다른 수면에 각각 32회 요청해 스레드 15개만 한 번씩 깨는지 검사한다 |
| `smp_slots_*` | 등록 슬롯 64개, 동일 스레드 재수면, 마지막 POP 직후 SEND를 확인한다 |
| `smp_pressure_*` | 15개 코어가 계속 보내는 중에도 수신 코어에서 일반 스레드가 실행되고 수락한 패킷이 전부 집계되는지 검사한다 |
| `smp_bench*` | 기존 모드와 패킷 모드에서 IPI·PendSV 진입 수, 원격 깨우기 지연과 처리량을 비교한다 |
| `smp_deadline`, `smp_planted_deadline` | 빈 FIFO에서 연속 처리 이력이 사라지는지 확인하고, 기존 결함을 다시 넣었을 때 한 건의 만료를 검출한다 |
| `smp_cost*`, `smp_fan*` | 유효한 수면 토큰으로 한 건과 15개 목적지의 지연 분포, 만료와 실패 건수를 확인한다 |
| `smp_policy_*`, `smp_migrate_*` | 32개 스레드의 1ms 할당량과 고정 배치, 명시적 이동과 선택적 자동 이동을 시험한다. `smp_policy`는 마지막에 SysTick과 PendSV를 함께 대기시켜 새 스레드가 차감된 틱 없이 첫 전환에 실행됐는지 확인한다(`first_turn=1`) |
| `smp_urgent*` | 2ms 이내의 긴급 선점과 양보·대기·취소·원격 요청을 확인한다. 전환 전 대기하던 틱과 2,150µs 코어 정지를 따로 시험한다 |
| `smp_vsync*`, `smp_vblank*` | 60Hz 버퍼 교체와 120·240Hz의 5%·10% 블랭킹에서 설정 반영과 기한 초과 처리를 확인한다 |
| `smp_irq_shell` | 실제 셸 프롬프트에서 `irqs`를 보내 배정표와 다음 프롬프트를 확인한다 |
| `smp_irq_mt`, `smp_irq_icount` | IRQ 0~223을 소프트웨어로 요청한다. IRQ 224~239와 범위 밖 240을 일반 IRQ로 쓸 수 없는지도 확인한다. 부팅 중 대기, 정상 처리, 비활성화와 동기화 후 재활성화에서 각 라인이 지정한 코어에서 한 번씩 실행되는지 확인한다 |
| `smp_boot_*` | 코어 16개가 응답하고, 정보 블록이 맞고, 스케줄러 시작 전에는 아무도 온라인이 아니다 |
| `smp_stress_*` | 위의 스트레스 이미지. `KW_ATOMIC_SWLOCK`, `SYNCLOCK`, `NATIVE`마다 `mt`와 `icount` |
| `smp_app_*` | 커널 시험 `app.c`의 스레드, 코어 간 호출, 작업 큐, IRQ 48회, 폴트 복구를 확인한다. 시험용 외부 라인은 소프트웨어로 pending한다 |
| `smp_planted_atomic` | 마지막 원자 증가를 한 번 생략한 빌드에서 8,192 대신 8,191과 오류 코드 `0xf005`를 검출한다 |
| `smp_planted_no_lock` | 스핀락을 생략한 이미지가 카운터 오류를 보고하는지 확인한다 |
| `smp_planted` | 정상 소프트웨어 잠금을 먼저 실행하고, 배리어·작은 번호 검사·큰 번호 대기 중 하나씩 생략한 세 가지 구현에서 실제 동시 진입을 확인한다 |
| `smp_demo_*` | 예제가 콘솔에 샘플을 계속 출력한다 |
| `doc.*` | 문서 예제 23개가 종료 코드 0과 함께 각 페이지에서 보여 주는 출력 전체를 생성하는지 확인한다 |

이 보드에서 `check-qemu`는 SMP 시험 61개와 문서 예제 23개를 함께 실행한다. 패킷 IPI를 쓰는 예제는 같은 계열의 일반 에뮬레이터에서 메일박스에 접근할 수 없으므로 `kw-emu-m3`에서 실행한다. 전체 빌드 후 예제만 확인하려면 다음 명령을 쓴다.

```sh
ctest --test-dir build/qemu_m3_c16 -L '^qemu$' -R '^doc[.]' --no-tests=error --output-on-failure -j1
```

`doc.trig`는 CPU 0의 IRQ 16과 32에 소프트웨어로 인터럽트를 요청해 트리거의 순서를 검사한다. 프레임 타이머의 하드웨어 IRQ 3과 11은 `smp_vsync*`와 `smp_vblank*`가 검사한다.

`smp_planted`는 임시 빌드에만 [소유자 검사](../tests/target/qemu_smp/watch_swlock.c)를 넣는다. 진입할 때 이미 소유자가 있으면 `0xf061`, 잠금을 풀기 전에 소유자가 바뀌었으면 `0xf062`다. 종료 코드와 해당 CPU가 RAM에 남긴 단계·소유자 값이 모두 맞아야 결함을 검출한 것으로 센다. 시간 초과와 QEMU 실행 오류는 시험 실패다. 실제 펌웨어에는 이 검사에 드는 RAM과 명령이 추가되지 않는다.

## 무엇을 보여 주지 않나

- **`KW_ATOMIC_NATIVE`가 통과해도 실제 칩에서 된다는 뜻이 아니다.** QEMU의 `LDREX`/`STREX`는 코어 사이에서도 동작한다. 버스에 전역 배타 모니터가 없는 칩에서는 그렇지 않다. 또 QEMU는 `STREX`를 값 비교로 처리해서, 다른 코어가 값을 바꿨다가 되돌린 것을 알아채지 못한다. 보드의 기본은 `emu_m3`과 같은 소프트웨어 락이다.
- 사이클 수, 버스 경합, 인터럽트 지연은 맞지 않는다. 그런 시험은 `scripts/kwemu`로 한다.
- 빠진 배리어가 `mt`에서 드러나는지는 호스트 CPU에 달렸다. arm64 호스트에서 확인했다. x86-64는 메모리 순서가 더 엄격해서 덜 드러날 수 있다.
- 공유 타이머 `timer0`이 없다. 틱리스와 `KW_CFG_TICK_FROM_SYSTIMER`는 여기서 시험하지 못한다.
- 상태 저장(`savevm`)과 마이그레이션은 되지 않는다.
- 로컬 macOS(arm64)와 GitHub Actions의 Ubuntu 환경은 호스트 스레드 수가 다르다. `mt` 지연 분포는 각 실행 환경별로 해석한다.

## 라이선스

QEMU 머신 소스와 패치는 [third_party/qemu-kw-emu-m3](../third_party/qemu-kw-emu-m3/README.md)에 따로 두며 **GPL-2.0-or-later**다. 나머지 코드는 Apache-2.0이다. 펌웨어에는 패치의 어떤 것도 들어가지 않는다. 빌드한 QEMU를 남에게 주려면 GPL에 따라 소스와 패치도 함께 제공해야 한다.
