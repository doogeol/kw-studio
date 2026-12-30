# QEMU로 돌려 보기

[16코어 SMP](qemu-smp.md)는 첫 실행에서 전용 QEMU를 자동으로 빌드한다.

보드가 없어도 PC에서 Cortex-M3, M4F, M7F 기계어를 돌려 볼 수 있다. 단일 코어 보드의 `kw run`과 `kw build … -t check-qemu`는 프로젝트에서 빌드한 QEMU를 우선 쓴다. 없으면 시스템의 QEMU를 쓰고, 둘 다 없으면 [프로젝트용 QEMU](qemu-smp.md)를 자동으로 빌드한다. CMake로 단일 코어 보드를 직접 구성할 때는 `PATH`에 `qemu-system-arm`이 있어야 테스트가 등록된다.

- [1분 안에 돌려 보기](#1분-안에-돌려-보기)
- [보드](#보드)
- [실제 칩의 보드: STM32F205](#실제-칩의-보드-stm32f205)
- [테스트](#테스트)
- [무엇을 보여 주나](#무엇을-보여-주나)
- [시간과 재현](#시간과-재현)
- [QEMU가 실제 CPU와 다른 점](#qemu가-실제-cpu와-다른-점)
- [시험 프로그램 추가하기](#시험-프로그램-추가하기)

## 1분 안에 돌려 보기

필요한 것은 CMake, Python 3.11 이상, `arm-none-eabi-gcc`, 그리고 `qemu-system-arm`이다. 시스템 QEMU를 선택한다면 macOS는 `brew install qemu`, Debian과 Ubuntu는 `apt install qemu-system-arm`으로 설치한다. `python3 scripts/kw doctor`가 무엇이 있고 없는지 알려 준다.

```sh
export CMAKE_BUILD_PARALLEL_LEVEL=2
python3 scripts/kw build qemu_m3 -t kern_suite_kernel
python3 scripts/kw run qemu_m3 kern_suite_kernel
```

커널의 호스트 테스트 스위트가 펌웨어로 돈다. 테스트마다 한 줄이 나오고, `0 failures`가 든 줄로 끝나며, 종료 상태는 0이다.

예제는 콘솔로 말한다. 첫 UART가 이 터미널이다. 끝나지 않으므로 `Ctrl-C`를 눌러 끝낸다.

```sh
python3 scripts/kw build qemu_m3 -t smp_demo
python3 scripts/kw run qemu_m3 smp_demo
```

## 보드

| 보드 | QEMU 기계 | CPU | Arm 문서 |
|------|-----------|-----|----------|
| `qemu_m3` | `mps2-an385` | Cortex-M3 | AN385 (DAI 0385D) |
| `qemu_m4f` | `mps2-an386` | Cortex-M4 + FPU | AN386 (DAI 0386C) |
| `qemu_m7f` | `mps2-an500` | Cortex-M7 + FPU, 캐시 | AN500 (DAI 0500B) |
| `netduino2` | `netduino2` | Cortex-M3 (STM32F205) | ST RM0033, PM0056 |

`qemu_*`의 세 기계는 Arm의 FPGA 보드 V2M-MPS2를 본뜬 것이다. 그래서 `soc/mps2/`의 주소, 메모리 크기, 인터럽트 번호, 클록은 이 트리의 다른 보드와 달리 **임시 값이 아니라** 공개 문서의 값이다. 코어는 하나다. `soc/mps2/soc.dtsi`에 공통 부분이, `soc/mps2_an385/` 등에 다른 점이 있다. 실제 MPS2 보드에서 돌려 본 적은 없다.

메모리는 4 MB씩이지만 `budgets.conf`는 `ref_m3`와 같은 한도(코드 112 KB, 데이터 64 KB)를 건다. 이 한도를 넘는 것은 `kern_suite_*`와 `kern_heap_*`뿐이다.

## 실제 칩의 보드: STM32F205

`netduino2`는 파는 칩(ST STM32F205, Cortex-M3 120 MHz, 플래시 1 MB, RAM 128 KB)으로 옮긴 예다. 코드는 플래시에서 바로 돈다. 콘솔은 USART1이고 드라이버는 `drivers/serial/stm32_usart.c`다.

```sh
python3 scripts/kw build netduino2 -t native -t smp_demo
python3 scripts/kw run netduino2 native
python3 scripts/kw run netduino2 smp_demo             # 끝내기: Ctrl-C
```

칩의 값은 `soc/stm32f205/`에, 크리스털과 핀은 `boards/netduino2/`에 있다. 클록은 보드의 `kw_board_clock_init()`(`board_clock.c`)이 맞춘다. 이 함수는 `RCC_CR`을 먼저 읽는다. 도는 칩에서는 0일 수 없으므로, 0이면 RCC가 없는 기계로 보고 아무것도 하지 않는다.

QEMU 11.2의 이 기계는 다음이 칩과 다르다.

| QEMU | 칩 |
|------|-----|
| RCC, GPIO, 플래시 인터페이스, PWR, EXTI, 워치독, DMA, I2C가 없다. 읽으면 0, 쓰면 사라진다 | 있다 |
| 없는 주소를 읽고 써도 폴트가 나지 않는다 | BusFault |
| USART는 `BRR`을 보지 않고 바이트를 곧바로 내보낸다. 넘침, 패리티, 프레이밍 오류가 없다 | 보드레이트대로 걸리고, 오류를 알린다 |
| USART가 꺼져 있는 동안 온 바이트를 버린다. `kw run`에 파이프로 준 입력은 앞부분이 사라질 수 있다 | 같다. 다만 입력이 켜기도 전에 몰려오지 않는다 |
| 타이머 TIM2~5는 클록 트리와 상관없이 1 GHz로 센다 | 60 MHz |
| 인터럽트 선 96개 | 81개 |

그래서 이 보드의 `check-qemu`는 버스 폴트로 시작하는 `kern_faults_*`를 하지 않고, 스레드를 죽이는 시험에는 정의되지 않은 명령을 쓴다. CMSDK 타이머를 직접 쓰는 시험(`kern_mask_*`, `kern_atomic_*`, `kern_cpu`, `kern_drv`, `kern_trig_soft`, `native_cost`)도 없다. RAM이 128 KB라 `kern_suite_*`, `kern_heap_list`, `kern_heap_tlsf`, `kern_ranges`는 들어가지 않는다. 로더는 모듈을 코드 RAM의 빈 곳에 놓는데 여기서는 그곳이 플래시이므로, 모듈을 불러오는 펌웨어(`modhost`, `native_mod`, `kern_malloc_*`)도 만들지 않는다. 같은 까닭으로 `port_conf`의 `boot.regions`(빈 코드 RAM에 쓰고 읽기)는 이 보드에서 실패로 나온다. `time.busy_wait`는 QEMU에 사이클 수가 없어서 `qemu_m3`에서도 실패로 나온다.

**실제 보드에서는 한 번도 돌려 보지 않았다.** 다음은 문서만 보고 쓴 것이다.

- `board_clock.c` 전체: 크리스털 25 MHz에서 120 MHz, 플래시 대기 3번, 버스 분주, USART1의 클록과 핀(PA9, PA10)
- 보드레이트의 정확도, USART의 넘침과 오류, `TC`가 서는 때. 호스트의 모델(`tests/models/stm32_usart_model.c`)로만 시험했다
- 인터럽트 지연과 사이클 수
- 실제 Netduino 2의 배선. 핀 헤더에는 USART6(PC6, PC7)이 나와 있고, 쓸 수 있는 플래시는 768 KB다
- 플래시에 쓰는 방법과 디버거. `KW_RUNNER_FLASH`와 `KW_RUNNER_DEBUG`가 없다

## 테스트

```sh
cmake --preset qemu_m3-make
cmake --build build/qemu_m3-make --target check-qemu          # 전부
cmake --build build/qemu_m3-make --target check-qemu-quick    # 종류마다 하나씩
ctest --test-dir build/qemu_m3-make -R '^qemu\.kern_edge$' -V # 하나만
cmake --build build/host-make --target check-qemu             # 네 보드 모두
```

테스트 레이블은 `qemu`, 빠른 묶음은 `qemu-quick`이다. `check-all`은 QEMU가 있을 때만 네 보드를 포함한다. QEMU는 한 번에 하나만, 화면과 네트워크 없이 돌고, CPU 시간 한도(20초)를 넘기면 프로세스 그룹 전체가 끝난다.

힙 시험 `kern_malloc_list`와 `kern_malloc_tlsf`는 드라이버와 앱을 파일에서 읽는다. 펌웨어에는 `.kwm` 파일 이름만 들어간다. `kw run`과 CTest는 이미지 폴더의 `qemu-modules.txt`에 적힌 상대 경로에서 두 파일을 찾아 매번 새 임시 폴더에서 실행한다. 이미지를 다른 곳으로 옮겨 직접 실행할 때는 `images/`와 `tests/target/qemu/` 아래의 모듈 파일이 같은 빌드 트리 안에서 원래 상대 위치를 유지하도록 복사한다. CMake로 다시 빌드할 때는 옮긴 폴더에서 새로 구성한다.

## 무엇을 보여 주나

| 테스트 | 확인하는 것 |
|--------|-------------|
| `kern_suite_kernel`, `kern_suite_ipc`, `kern_suite_sched` | 호스트의 커널 스위트를 고치지 않고 펌웨어로 실행 (`tests/kernel/`) |
| `kern_heap_list`, `kern_heap_tlsf`, `kern_heap_engines`, `kern_heap_model` | 힙 테스트를 두 엔진으로, 두 엔진에 같은 연산 200만 번, 모든 블록의 자리를 따로 만든 모델과 비교 ([heap.md](heap.md)). 크기 계산이 32비트 CPU에서만 다른 곳이 있다 |
| `kern_malloc_list`, `kern_malloc_tlsf` | 이미지가 남긴 RAM 전체를 `kw_malloc()`으로: 펌웨어, 펌웨어에 넣은 애플리케이션, 불러온 모듈 둘 |
| `kern_app*` | 커널 전체: 스레드, 세마포어, 뮤텍스, 레지스터 보존, 워크 큐, 장치 인터럽트 선, 폴트로 제거되는 스레드. `PRIMASK`와 `BASEPRI`, 스택 가드, 옮긴 벡터 표로도 돈다 |
| `kern_faults_*` | 폴트의 종류마다 기록의 모든 필드. 복구할 수 없는 폴트 여섯 가지(인터럽트 잠금 중, 커널이 쓰지 않는 마스크 레지스터로 막은 중, 처리기 안, 잠금 중의 `SVC`, NMI, 커널이 시작하기 전) |
| `kern_mask_*` | `PRIMASK`, `BASEPRI`, M7 에라타용 형태가 막는 것과 막지 않는 것 |
| `kern_fpu*` | 스레드 셋과 겹친 처리기 둘이 FP 레지스터 전부를 동시에 쓴다. 늦은 저장(lazy stacking)이 남은 채로 스레드가 제거될 때도 본다 |
| `kern_guard_*`, `kern_edge` | 스택 넘침. `kern_edge`는 스택 포인터와 가드 사이의 거리를 0에서 256바이트까지 모두 돌린다 |
| `kern_drv` | 실제 타이머와 인터럽트 선으로 도는 드라이버 코어 |
| `kern_uart_*` | 콘솔과 UART 드라이버(CMSDK, STM32): 폴링과 인터럽트, 링, 절전, 폴트 기록 출력. `kern_uart_early`는 콜백을 달기 전에 온 바이트도 받는지 본다 |
| `kern_pend` | 소프트웨어가 인터럽트 선에 거는 요청 `kw_arch_irq_pend()` |
| `kern_atomic_*`, `kern_lib` | `LDREX`/`STREX`와 마스크 방식의 원자 연산, 문자열 함수, 숫자 변환, 서식 |
| `layout*`, `kern_info*`, `kern_hook`, `kern_warm` | 링커 스크립트, 시작 코드, 정보 블록, 펌웨어가 요청한 리셋 |
| `kern_cpu` | 틱의 주기, 예외 우선순위, RAM에 쓴 코드의 실행 |
| `kern_demo` | 예제 `smp_demo` |
| `kern_trig_soft`, `doc.sample_trig_vsync` | 트리거의 soft 단계: 순서, 늦은 일, 밀린 틱. 예제 `trig_vsync`의 콘솔 출력 전체 ([trigger.md](trigger.md)) |
| `planted` | 아키텍처 코드와 드라이버에 결함을 하나씩 심고(보드에 따라 다르다) 위 프로그램이 찾아내는지 본다 |

## 시간과 재현

테스트에서는 기계의 시간이 명령어 수로 흐른다(`-icount`). 컴퓨터가 느리거나 프로세스가 잠시 멈춰도 결과가 같다. `shift=<n>`은 명령어 하나를 2^n 나노초로 친다. 값이 다르면 틱이 다른 명령어에 떨어지므로, 같은 프로그램을 여러 값으로 돌려 선점되는 자리를 바꾼다.

`kw run`은 실제 시간으로 돈다.

## QEMU가 실제 CPU와 다른 점

QEMU 11.2에서 확인했다. 오른쪽은 ARMv7-M 설명서(DDI 0403)의 동작이다. 테스트가 통과한다는 것은 이 차이를 뺀 나머지에 대한 말이다.

| QEMU | 설명서 |
|------|--------|
| DWT가 없다. 사이클 카운터가 0에 머문다 | 있으면 센다(C1.8). 스레드 CPU 시간을 견주는 검사 두 개는 "판정하지 않음"으로 나온다 |
| 비트 0이 0이고 4의 배수가 아닌 주소로 분기하면 `UNALIGNED` | `INVSTATE` (B1.5.14) |
| Cortex-M3인데 DSP 확장 명령(`SMLAD`, `SSAT16`, `SXTAB` 등)과 `SETEND`를 실행한다 | 정의되지 않은 명령: UsageFault (A5.2, A5.3) |
| NMI와 HardFault 처리기에서 `MSR FAULTMASK, 1`이 듣고, 돌아온 뒤에도 남는다 | 무시된다 (B5.2.3) |
| 인터럽트의 스택 저장이 실패했고 BusFault의 우선순위가 그 인터럽트와 같으면 BusFault가 먼저다 | 인터럽트가 먼저다 (B1.5.11) |
| 정렬되지 않은 접근이 MPU 영역의 경계를 넘어도 통과한다 | 양쪽 영역이 모두 허락해야 한다 (B3.5) |
| 디버거 없는 `BKPT`가 `HFSR.FORCED` | `HFSR.DEBUGEVT`, `DFSR.BKPT` (B3.2.16) |
| MPU 영역에서 꺼 둔 하위 영역(SRD)에 한 번 접근하고 나면, 바로 옆의 켜진 하위 영역에서도 폴트가 나지 않는다 | 하위 영역마다 따로 적용된다 (B3.5) |
| 리셋 뒤 `CCR.STKALIGN`이 1이다 | 초기 Cortex-M3는 0이다. `bench.c`가 시작할 때 지워서 포트가 켜는지 본다 |
| `MMFAR`과 `BFAR`이 따로 있어 `CFSR`의 두 VALID 비트가 함께 설 수 있다 | Cortex-M3는 레지스터가 하나라 뒤의 폴트가 앞의 VALID를 지운다 (Cortex-M3 TRM, `MMFAR`과 `BFAR`의 설명) |
| 벡터를 읽다 실패하면 `HFSR.VECTTBL`과 `HFSR.FORCED`를 함께 세운다 | `VECTTBL`만 (B1.5.14, B3.2.16) |
| 캐시가 없다. 유지 명령은 아무 일도 하지 않고 `CCR.IC`, `CCR.DC`는 0으로 읽힌다 | M7은 캐시가 있다 |
| 버스 폴트가 모두 정확하다(`PRECISERR`) | 버퍼에 들어간 저장은 `IMPRECISERR`일 수 있다 |
| 우선순위 비트 8개, 명령어마다 같은 시간 | 칩마다 3~8개, 사이클 수는 CPU와 메모리에 달렸다 |

명령어와 예외의 차이는 `tests/emu/qemu/oracle.py`가 찾았다. `tests/emu/v7m`의 시험(기대값을 설명서에서 얻은 것)을 QEMU에도 그대로 묻는다. 기계는 보드 `qemu_m3`의 것이 아니라 `mps2-an511`이다. 같은 Cortex-M3이지만 인터럽트 선이 64개이고 RAM이 시험과 같은 128 KB에서 끝나므로, RAM 끝을 넘는 `LDM`/`STM`과 32번 이후의 인터럽트도 물을 수 있다. 64번 이후의 선은 없다. 모두 돌리면 약 30만 개의 검사이고, 다른 것은 `tests/emu/qemu/oracle.known`에 종류마다 누가 맞는지와 함께 적어 둔 것뿐이다. 시뮬레이터 `scripts/kwemu`는 이 시험에서 기대값과 다른 것이 없다. 새로운 차이가 나오면 실패한다.

```sh
python3 tests/emu/qemu/oracle.py            # 고른 것, 십몇 초
python3 tests/emu/qemu/oracle.py --full     # 전부, 몇 분
```

장벽(`DMB`, `DSB`, `ISB`)이 빠진 것, 캐시 유지가 빠진 것, 사이클 수는 QEMU로 알 수 없다.

## 시험 프로그램 추가하기

`tests/target/qemu/CMakeLists.txt`에 이미지와 테스트를 한 줄씩 적는다.

```cmake
qemu_image(kern_mine mine.c CONFIG KW_CFG_DRIVER_MODEL=0)
qemu_test(kern_mine kern_mine shift=5,6 expect=failed_at:0,rounds:100)
```

프로그램은 `finish(<코드>)`로 끝낸다. 실행 스크립트 `tests/emu/qemu/run_qemu.py`는 끝난 뒤의 RAM에서 `expect`의 변수를 읽어 견주고, 핸들러와 유휴 스택이 75 % 넘게 쓰였는지, `VTOR`과 `MSP`가 맞는지 본다. `bench.c`는 칩의 타이머 하나로 `TEST_LINE` 인터럽트를 계속 걸고, 또 하나로 20초(기계의 시간)가 지나면 프로그램을 끝낸다(`bench_timer.h`). 아키텍처 코드를 고쳤으면 `tests/emu/qemu/planted.py`에 그 결함을 한 줄로 적어, 새 시험이 실제로 그것을 찾는지 남겨 둔다.
