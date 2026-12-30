# kw-rtos

멀티코어 Cortex-M(M0, M0+, M3, M4, M7)용 SMP 선점형 RTOS 커널과 이벤트 기반 프레임워크.

- **SMP**는 1~32개 코어를 지원한다. 기본값은 16개다. 스레드를 만들 때 부하를 분산하고 고른 코어에 고정한다. 자동 이동은 `KW_CFG_SMP_AUTO_MIGRATE=1`로 켠다.
- **선점형 라운드로빈**은 32단계 우선순위(0이 최고)를 쓴다. 기본 할당 시간은 1ms다. [한 번만 먼저 실행하기와 VSYNC 설정](doc/scheduling-vsync.md)도 지원한다.
- **이벤트 방식**: 액터(스레드 + 이벤트 큐 + 상태 기계), 발행/구독, 시간 이벤트, 풀 기반 이벤트 할당.
- **동적 할당 없음**: 모든 객체와 스택은 사용자가 정적으로 준다.

## 검증 상태 (중요)

| 항목 | 상태 |
|------|------|
| 커널, 동기화 객체, 프레임워크 로직 | PC 시뮬레이션 포트에서 1/2/4/16코어 테스트 통과 (`check` 타깃) |
| 소프트웨어 락, 락 IP를 쓰는 커널 | PC 시뮬레이션에서 1/2/3/4/16코어 통과 (`check-backends` 타깃). 소프트웨어 락의 규칙은 2~4코어의 모든 상태를 모델로 확인했다 (`tests/emu/kwlockmc.py`). 락 IP는 레지스터 사양이 없어 모델뿐이다 |
| 드라이버 코어 | 합성 하드웨어로 호스트에서 시험하고(스레드 하나, 여러 스레드의 경쟁), 같은 소스를 Cortex-M3과 Cortex-M0의 기계어로 `scripts/kwemu`에서 돌려 통과 (`check`, `check-emu` 타깃). 이 시험들은 커널 대신 대역을 쓴다. 실제 커널 위에서는 호스트의 `drivers_kernel`이 1~4코어로, 기계어로는 `emu.drvmod_1`과 `emu.drvmod_2`가 시험한다 |
| eMMC (호스트 드라이버 둘) | 호스트에서 컨트롤러와 장치의 모델로 같은 시험 묶음이 두 드라이버에서 통과 (`check` 타깃): 명령마다 오류 하나, 레지스터 접근마다 멈추는 컨트롤러, 정전. Cortex-M0과 M3의 기계어로는 실제 커널 위에서 시작, 전송, 오류 복구를 시뮬레이터에서 통과 (`check-emu` 타깃). 실제 장치로는 확인하지 못했다 ([doc/drivers/mmc.md](doc/drivers/mmc.md)) |
| 저장 장치를 지키는 검사 | 주소, 크기, 닫힌 자리를 층마다 따로 본다: 함수의 입구, 파티션, 명령 바로 앞, SPI와 eMMC와 DMA의 드라이버. 층을 하나씩 뺀 빌드와 결함을 심은 빌드를 시험이 알아채는지도 본다 (`check` 타깃과 `tests/tools/guard_mutants.py`, [doc/storage.md](doc/storage.md#범위를-지키는-장치)). 컨트롤러의 레지스터에 직접 쓰는 코드는 막지 못한다 |
| 부팅과 업데이트 | 이 트리의 `boot_shell`을 ROM 코드와 BL1의 완성된 파일과 이어서 시뮬레이터에서 돌린다: 설치, 시험 시작, 확정, 되돌아오기, 쓰기마다 끊는 전원 ([doc/boot.md](doc/boot.md#사슬-전체의-시험)). 워치독과 실제 직렬 포트로는 해 보지 못했다 |
| 아직 대역뿐인 것 | 링크는 되지만 일을 하지 않는다: 클래스 `hwlock`의 코어. 켜도 아무 일도 없는 옵션은 지금 없다. 생기면 [옵션 표](doc/OPTIONS.md)에 `NO EFFECT YET`로 적힌다 |
| 동적 모듈 | 로더를 호스트에서 1/2/4코어로, 기계어로는 Cortex-M0과 M3에서 돌려 통과 (`check`, `check-emu`, `test-modules` 타깃). 드라이버 모듈의 적재, 두 스레드의 사용, 절전, 언로드까지 실제 커널 위에서 확인했다. 캐시가 있는 칩과 RISC-V에서는 확인하지 못했다 |
| Cortex-M3 포트 (주 사용 CPU) | 커널 전체를 기계어로 시뮬레이터(`scripts/kwemu`)에서 돌려 통과 (`check-emu` 타깃, 보드 `emu_m3`, `emu_m3_s`, `emu_m3_c16`): 1~4코어(예제 `smp_demo`는 16코어에서도), 소프트웨어 락과 락 셀, 전역 배타 모니터가 있는 버스의 `LDREX`/`STREX`, 실행 순서 세 가지, 코어 시작의 여러 상황(이전 부팅의 찌꺼기, 늦게 오는 코어, 없는 코어), 락 포화, 인터럽트 선, `PRIMASK`와 `BASEPRI`, 폴트 기록과 스레드 제거, MPU 스택 가드, 스레드 CPU 시간. 실제 칩과는 아직 견주지 않았다 |
| Cortex-M0, M0+ 포트 | 같은 시험을 보드 `emu_m0`, `emu_m0_s`, `emu_m0p`에서 통과 (`LDREX`/`STREX`, `BASEPRI`처럼 ARMv6-M에 없는 것은 빼고). `smp_demo`도 리셋부터 돈다 |
| Cortex-M3, M4F, M7F를 QEMU에서 | 한 코어로 QEMU(`mps2-an385`, `an386`, `an500`)에서 돌려 통과 (`check-qemu` 타깃): 호스트의 커널 스위트와 커널 전체, 폴트 기록, `BASEPRI`, FPU 문맥, MPU 스택 가드, `LDREX`/`STREX`, 드라이버 코어. 결함을 심어 시험이 찾아내는지도 본다. **QEMU로 알 수 없는 것**: 캐시, 장벽, 사이클 수, 여러 코어 ([doc/qemu.md](doc/qemu.md)) |
| STM32F205 (보드 `netduino2`) | 실제 칩으로 옮긴 예. QEMU(`netduino2`)에서 예제와 커널 시험을 돌려 통과 (`check-qemu` 타깃): 스레드와 인터럽트, MPU 스택 가드, 콘솔의 송수신. **실제 보드에서는 돌려 보지 않았다.** 클록, 핀, 보드레이트는 QEMU로 알 수 없다 ([doc/qemu.md](doc/qemu.md#실제-칩의-보드-stm32f205)) |
| 링커 스크립트와 시작 코드 | 시뮬레이터에서 통과 (`check-emu` 타깃). 시작 코드는 모든 Cortex-M이 같은 소스를 쓴다. 벡터 표는 이미지마다 빌드할 때 검사한다 |
| RISC-V 포트 (`arch/riscv/`, `soc/kwref_rv32/`, `boards/ref_rv32/`) | xPack GCC 15.2로 실험용 이미지 5개를 빌드했다. 시작 코드와 트랩은 해석기로 시험한다 (`tests/emu/test_riscv.py`). 실제 칩에서 검증하지 않아 `boards` 타깃과 `kwbuild.py --boards all`에서 제외한다. |
| 실제 하드웨어 동작 | **미검증.** 보드가 없어 실기에서 돌려 보지 못했다 |
| 보드 연결부 (`soc/kwref_arm/`, `boards/ref_m3/`) | **틀(template).** 레지스터 주소는 임시 값이다 |

실기 투입 전에 아래 "하드웨어 전제"를 SoC 설계와 반드시 대조해야 한다.

## 하드웨어 전제

1. 모든 코어가 같은 코드 이미지와 같은 RAM을 공유한다.
2. **코어 간 락**: 원자 연산과 스핀락을 만드는 방법을 `KW_CFG_ATOMIC_BACKEND`로 고른다. 코어가 둘 이상이면 SoC나 보드가 반드시 골라야 하고, 고르지 않으면 빌드가 멈춘다.

   | 값 | 방법 | 하드웨어에 필요한 것 |
   |----|------|----------------------|
   | `KW_ATOMIC_NATIVE` | `LDREX/STREX` (RISC-V는 LR/SC) | 공유 RAM에 대한 전역 배타 모니터. Cortex-M0에는 명령이 없다 |
   | `KW_ATOMIC_SWLOCK` | 일반 읽기, 쓰기, `DMB`로 만든 소프트웨어 락 하나 | 코어끼리 저장 순서가 지켜지는, 캐시되지 않는 공유 RAM. 이웃한 바이트를 따로 저장할 수 있어야 한다 |
   | `KW_ATOMIC_SYNCLOCK` | 락 IP의 셀 하나 | `kw_soc.h`의 `kw_soc_synclock_try()`, `kw_soc_synclock_release()` |
   | `KW_ATOMIC_UP` | 인터럽트 막기 | 한 코어 전용 |

   소프트웨어 락은 자기 깃발을 올리고, 다른 코어의 깃발이 있는지 보고, 혼자일 때만 들어간다. 동시에 잡았으면 스스로 내리고 다시 시도한다. 모두가 똑같이 물러나면 영원히 반복할 수 있어서, 번호가 낮은 코어는 깃발을 내리지 않는다. 차례를 적은 단어가 하나 더 있어 어느 코어도 굶지 않는다 (`arch/common/kw_swlock.c`).
3. 코어마다 자기 NVIC와 SysTick이 있다. 모든 코어가 SysTick을 켠다. 시간 진행과 타이머는 `KW_CFG_TICK_CORE`(기본 0번)만 처리하고, 나머지 코어도 라운드로빈, 긴급 실행 예산과 로컬 IPI 처리량을 관리한다.
4. 코어 간 인터럽트(IPI): 다른 코어에 인터럽트를 거는 수단이 있어야 한다. 코어당 인터럽트 선 하나면 충분하다 (부탁할 일은 커널이 메모리로 전달).
5. 자기 코어 번호를 알 수 있어야 한다. 시작할 때는 레지스터 하나를 읽는다. 그다음에는 같은 레지스터를 읽거나, 그것이 느리거나 불확실하면 지금 쓰는 핸들러 스택의 주소로 안다 (`KW_SOC_CORE_ID_FROM_MSP`).
6. 0번이 아닌 코어는 리셋 뒤에 ROM이나 이 이미지의 시작 코드에서 기다린다. 펌웨어는 데이터 RAM의 맨 앞에 있는 공유 블록(`kw/boot_share.h`)의 문으로 하나씩 풀어 준다. 이전 부팅이 RAM에 남긴 값으로는 풀리지 않는다. 기다리는 코어가 몇인지는 ROM이 같은 블록에 적어 둔 정보로 안다 (`kw/boot.h`). 그 정보가 없으면(디버거로 올렸을 때) 0번 코어만 돈다. 그런 ROM이 없는 칩의 펌웨어는 `KW_CFG_BOOT=0`으로 빌드한다.
7. `VTOR`가 없는 Cortex-M0에서는 ROM이 예외를 받아, 같은 블록의 첫 단어가 가리키는 벡터 표로 넘겨 준다 (`KW_CFG_VECTOR_MODE`).
8. FPU가 있는 CPU 종류로 빌드하면 FPU 레지스터도 스레드 문맥에 든다. FPU를 쓴 스레드만 저장한다. `KW_CFG_FPU=0`이면 FPU를 켜지 않는다.

## 디렉터리

```
include/kw/kw.h         커널 API
include/kw/kw_fw.h      이벤트 프레임워크 API
include/kw/kw_config.h  설정 옵션 표: 기본값, 범위, 설명
include/kw/device.h     드라이버 모델. reg.h(레지스터), drv_os.h(잠금, 기다리기),
                        dma_map.h(DMA 버퍼), partition.h와 함께 드라이버가 쓰는 헤더
include/kw/kw_export.h  모듈에 내보내는 함수의 줄(KW_EXPORT)과 묶음
include/kw/arch/        CPU 특수 레지스터 (아키텍처, SoC, 보드 코드용)
include/kw/heap_impl.h  프로그램 안의 malloc
kernel/                 스케줄러, 스레드, 시간, 동기화 객체, IPI/코어 간 호출,
                        데이터 패싱(kw_ipc.c), 힙(kw_heap.c, kw_sys_heap.c), 워크큐(kw_work.c),
                        프레임에 맞춘 실행(kw_trig.c)
arch/arm/               Cortex-M 포트: 시작 코드, 벡터 표, 문맥 전환, 인터럽트 선, 폴트, 스택 가드, 캐시
arch/sim/               PC 시뮬레이션: 커널 포트(pthread), 드라이버를 시험하는 가짜 레지스터 버스(kw_sim_bus.c)
subsys/boot/            시작: ROM이나 로더가 남긴 정보 블록 읽기, 다음 시작에 할 요청 (kw/boot.h). 현장 업데이트: 이미지를 슬롯에 쓰고, 시험 시작하고, 확정한다 (kw/update.h, `KW_CFG_UPDATE`), 쉘 명령 `boot`와 `update` (`KW_CFG_UPDATE_SHELL`)
subsys/fw/              이벤트 프레임워크
subsys/module/          동적 모듈 로더
subsys/emmc/            eMMC 프로토콜, 재시도와 복구, 파티션 연결 (kw/emmc.h, doc/drivers/mmc.md)
subsys/diag/            이미지의 이름표, 상태 보기, 파일 받기, 로그, 폴트 기록, 감독, 복구 (kw/diag.h)
subsys/shell/           마이크로 쉘
dts/                    디바이스트리: 코어 공통 파일(common/), 드라이버 바인딩(bindings/)
drivers/core/           드라이버 코어: 장치 켜기, 인터럽트 배분, 절전, 모듈 드라이버, 기다리기, 레지스터 폴링, DMA 매핑
drivers/<클래스>/       장치 드라이버: serial, i2c, spi, spmi, dma, flash(SPI NOR), mmc(eMMC), clock, block, timer, watchdog. 이름이 x로 시작하는
                        드라이버는 지어낸 IP용 본보기다. hwlock은 아직 링크만 되는 임시 파일이다
subsys/fs/              파일 시스템 연결 계층, 파일 쉘 명령
subsys/storage/         파티션: NOR, eMMC, RAM 디스크를 같은 함수로 (kw/storage.h, doc/storage.md)
third_party/littlefs/   littlefs v2.11.3 (외부 코드, BSD-3-Clause)
third_party/tlsf/       TLSF 힙 엔진, mattconte/tlsf v3.2 (외부 코드, BSD). 바꾼 곳은 KW-CHANGES.md
third_party/qemu-kw-emu-m3/  QEMU용 16코어 머신 소스와 패치 (GPL-2.0-or-later, 펌웨어에 들어가지 않음)
arch/common/            링커 스크립트 틀(image.ld.in), 원자 연산과 코어 간 락 (kw_atomic_emul.c, kw_swlock.c, kw_synclock.c),
                        다른 코어 시작(kw_smp_start.c)
arch/riscv/             RISC-V(RV32, 머신 모드) 포트. 실물 검증 전
soc/<칩>/               칩: soc.cmake, 하드웨어 기술(soc.dtsi), 레지스터와 훅(kw_soc.h, kw_soc_asm.inc, soc_*.c)
boards/<보드>/          보드: board.cmake, 하드웨어 기술(board.dts), 크기 한도(budgets.conf)
lib/libc/               이미지에 들어가는 문자열 함수와 숫자 변환(strtol), C 표준 헤더(include/)
lib/libgcc/             모듈이 펌웨어와 함께 쓰는 컴파일러 도움 함수의 내보내기 줄
lib/guard/              저장 장치에 명령을 내기 직전의 마지막 주소 검사가 쓰는 기록 (kw/guard.h, doc/storage.md)
lib/utils/              커널 없이 쓰는 작은 함수: CRC-32 (kw/crc.h), 문자열 서식 (kw/fmt.h)
samples/native/         첫 애플리케이션: 같은 소스를 펌웨어에 넣기도, 프로그램 파일로 만들기도 한다
samples/smp_demo/       스레드와 액터가 여러 코어에서 도는 예제
samples/i2c_target/     I2C 타깃(슬레이브) 예제: 레지스터, 함수가 길이와 답을 정하는 커맨드, 스레드가 잇는 프레임
samples/boot_shell/     ROM이나 BL1이 시작하고 현장에서 업데이트하는 펌웨어의 시작 순서와, 명령 boot와 update가 있는 쉘
samples/emmc_fs/        eMMC의 파티션에 파일 시스템을 올리는 예제: 켜진 횟수와 기록
samples/two_users/      두 스레드가 플래시 칩 하나와 콘솔 하나를 함께 쓰는 예제: 드라이버가 지키는 것과 쓰는 쪽이 지킬 것
samples/trig_vsync/     화면의 프레임에 맞춰 일하는 예제: 장면마다 목록, 붙여 둔 작업, 한 프레임에만 도는 작업
samples/modhost/        모듈을 받는 펌웨어 예제
samples/modules/        예제 모듈 (드라이버, 앱)
tests/                  호스트 테스트(models/는 하드웨어 모델), 도구와 빌드 시스템 테스트, 시뮬레이터에서 도는 시험 펌웨어
scripts/                앞단 명령(kw, doc/COMMANDS.md), 설정, 디바이스트리 생성기(kwdtgen.py), 크기, 명령어 검사, 부팅용 이미지 파일(kwimg.py), DMA-330 프로그램 해석(kwpl330.py), 보드 일괄 빌드, 모듈 변환 도구, Cortex-M3, M0 시뮬레이터(kwemu)
cmake/                  빌드 논리 (툴체인, 컴포넌트와 이미지 함수, 설정 묶음)
doc/                    BUILD.md(빌드 설명서), porting/(포팅 안내서와 계약), ops/(운영 안내서, 증상 표), devicetree.md(보드와 칩을 기술하는 법), applications.md(애플리케이션 작성 안내서), drivers.md(드라이버를 쓰고 만드는 안내서), spi-flash.md(SPI와 SPI NOR 플래시), storage.md(저장 장치와 파티션), drivers/mmc.md(eMMC), serial.md(직렬 포트와 콘솔), boot.md(부팅, 펌웨어 업데이트, 공장에서 준비할 것), trigger.md(프레임에 맞춰 일하기), heap.md(힙과 `kw_malloc`), modules.md(모듈 작성 안내서), OPTIONS.md(옵션 표)와 SIZES.md(크기 표)는 자동 생성
CMakeLists.txt          빌드 진입점. 소스 목록은 각 디렉터리의 CMakeLists.txt에 있다
CMakePresets.json       빌드 프리셋: host와 기준 보드마다 하나, 이름 뒤에 -make가 붙은 것은 Unix Makefiles용
```

## 빌드

CMake 3.21 이상, Python 3.11 이상, 호스트 C 컴파일러가 필요하다. 보드용 이미지에는 `arm-none-eabi-gcc` 10.3 이상이 더 필요하다. 10.3부터 15.3까지 돌려 보았다. Python 패키지는 필요 없다. 결과물은 모두 `build/` 아래에 생긴다. 자세한 설명은 [doc/BUILD.md](doc/BUILD.md)에 있다.

```sh
export CMAKE_BUILD_PARALLEL_LEVEL=2
cmake --preset host-make
cmake --build build/host-make --target check
cmake --build build/host-make --target arm
```

첫 줄은 동시에 돌릴 컴파일 수를, 둘째 줄은 호스트(PC 시뮬레이션) 빌드 트리 `build/host-make`를 정한다. 호스트 트리의 주요 타깃은 다음과 같다.

| 타깃 | 하는 일 |
|------|---------|
| `check` | 호스트 테스트를 하나씩 실행: 1/2/4/16코어, 틱리스 1/4/16코어, 드라이버 테스트 |
| `check-backends` | 같은 호스트 테스트를 다른 락 방식으로 실행: 한 코어, 소프트웨어 락, 락 IP |
| `arm` | `ref_m3` 보드의 이미지와 예제 모듈을 빌드하고 크기 표를 출력 (`arm-none-eabi-gcc` 필요) |
| `boards` | ARM 보드 21개를 빌드하고 결과를 한 표로 출력한다. 실험용 `ref_rv32`는 이름을 지정해 따로 빌드한다 |
| `check-emu` | Cortex-M3, M0 시뮬레이터의 자체 테스트와, 그 위에서 도는 드라이버 코어 시험과 시험 펌웨어 |
| `check-qemu` | Cortex-M3, M4F, M7F 기계어 시험을 QEMU에서 실행 (`qemu-system-arm` 필요) |
| `check-all` | 모든 테스트, 모든 보드, 크기 표. 한 시간이 넘게 걸리고, 다른 일로 바쁜 컴퓨터에서는 몇 시간이 걸린다. 평소에는 `check`를 쓴다 |

**QEMU로 1분 안에 돌려 보기.** `qemu-system-arm`이 있으면 보드 없이 Cortex-M3 펌웨어를 돌린다. 자세한 것은 [doc/qemu.md](doc/qemu.md)에 있다. [16코어 SMP](doc/qemu-smp.md)는 첫 실행 때 QEMU 공식 Git에서 소스를 받아 자동으로 빌드한다.

```sh
python3 scripts/kw build qemu_m3 -t kern_suite_kernel
python3 scripts/kw run qemu_m3 kern_suite_kernel
python3 scripts/kw build qemu_m3 -t smp_demo
python3 scripts/kw run qemu_m3 smp_demo              # 끝내기: Ctrl-C
```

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
- **ARM 툴체인**: `PATH`에서 찾는다. 없으면 트리를 처음 만들 때 `-DKW_CROSS_COMPILE=/path/to/bin/arm-none-eabi-`를 준다. 10.3보다 오래되면 구성이 멈춘다. 여러 버전을 함께 돌려 보는 명령은 `kw matrix`다 ([doc/BUILD.md](doc/BUILD.md)의 "컴파일러 버전").
- **검사**: 보드용 이미지는 링크한 뒤 크기 한도, CPU에 없는 명령어, 링커가 버린 섹션을 검사한다. 하나라도 걸리면 빌드가 실패하고 `.bin`과 `.img`를 만들지 않는다.
- **부팅용 파일**: 저장 장치에 쓸 파일은 `<이미지>.img`다. 버전은 `-DKW_CFG_BOOT_VERSION=<번호>`로 준다. 자세한 것은 [doc/BUILD.md](doc/BUILD.md)의 "부팅용 이미지 파일"에 있다.
- **크기**: 보드마다 잰 값은 [doc/SIZES.md](doc/SIZES.md)에 있다.

## 내 SoC에 올리기

처음이면 [포팅 안내서](doc/porting/GUIDE.md)를 따라 한다. 하드웨어 없이 파생 보드 하나를 끝까지 돌려 보는 것부터 시작해 새 칩, 드라이버, 아키텍처까지 순서대로 설명한다. 무엇을 만들어야 하는지는 `kw port check <보드>`가 알려 준다. 내보내고, 업데이트하고, 죽은 까닭을 알아내는 일은 [운영 안내서](doc/ops/OPERATING.md)와 [증상으로 찾는 표](doc/ops/RUNBOOK.md)에 있다.

칩은 `soc/<칩>/`, 보드는 `boards/<보드>/`에 넣는다. 있는 칩과 거의 같으면 차이만 적은 파생 칩을 만들고, 이 소스 트리 밖에 두어도 된다 ([doc/BUILD.md](doc/BUILD.md)의 "파생 칩과 보드").

메모리, 코어 수, 인터럽트, 장치는 디바이스트리에 적는다: 칩은 `soc.dtsi`, 보드는 `board.dts`. 처음부터 만드는 예제와 모든 속성, 오류 메시지의 설명이 [doc/devicetree.md](doc/devicetree.md)에 있다.

디바이스트리로 적을 수 없는 것은 칩의 `kw_soc.h`에 매크로로 정의한다. `soc/kwref_arm/`이 틀이고, 훅의 약속은 `include/kw/kw_arch.h`의 머리 주석에 있다. 시작 코드, 벡터 표, 스택, 인터럽트 컨트롤러는 `arch/arm/`이 맡으므로 만들 것이 없다. 링커 스크립트는 `arch/common/image.ld.in` 하나다.

| 정의할 것 | 내용 | 필요한 때 |
|-----------|------|-----------|
| `kw_soc_core_id()` 또는 `KW_SOC_CORE_ID_FROM_MSP` | 호출한 코어의 번호 (0부터) | 코어가 둘 이상 |
| `kw_soc_core_id_asm` (`kw_soc_asm.inc`) | 같은 번호를 스택 없이 읽는 어셈블러 매크로 | CPU가 둘 이상 |
| `kw_soc_ipi_send(core)`, `kw_soc_ipi_ack()` | 대상 코어의 IPI 선을 올리기, 받은 코어의 선을 내리기 | 코어가 둘 이상 |
| `void kw_soc_core_release(uint32_t core)` | 하드웨어가 리셋으로 붙잡아 둔 코어를 풀기 | 그런 칩 |
| `void kw_soc_early_init(void)` | `main()` 전에 0번 코어가 할 일 | 선택 |
| `kw_soc_reset()` | 칩 전체를 리셋하기 | RISC-V. Cortex-M은 표준 레지스터로 한다 |
| `KW_SOC_HAS_MPU`, `KW_SOC_HAS_GLOBAL_MONITOR`, `KW_SOC_HAS_SHARED_COUNTER`, `KW_SOC_HAS_SYSTICK` | 스택 가드, `KW_ATOMIC_NATIVE`, 틱리스가 묻는 하드웨어 사실 | 그 기능을 쓸 때 |

보드의 설정은 `board.cmake`에 적는다: `KW_CFG_NUM_CORES`, `KW_CFG_CPU_HZ`, `KW_CFG_TICK_HZ`.

보드가 PLL이나 클럭 트리를 맞춰야 하면 `KW_CFG_BOARD_CLOCK_INIT=1`로 하고 `kw_board_clock_init()`을 만든다 (`kw/board_clock.h`). 펌웨어는 앞 단계가 클럭을 어떻게 해 두었든 시작할 때마다 이 함수를 부른다. 함수가 없는 보드는 받은 클럭 그대로 돈다. 정보 블록에 적힌 CPU 클럭이 `KW_CFG_CPU_HZ`와 다르면 `kw_fatal_hook(6, NULL)`로 멈춘다.

시작 순서는 어느 보드나 같다. `main()`은 0번 코어에서만 돌고, 마지막 줄 전에는 어느 코어에서도 스레드가 돌지 않는다.

```c
#include <kw/kw.h>
#include <kw/kw_arch.h>

int main(void) {
    kw_kernel_init();
    /* 스레드, 액터 생성 */
    kw_arch_start_secondaries(); /* 대답하지 않는 코어는 빼고 간다. 받은 값: 시작한 코어의 비트 */
    kw_kernel_start();           /* 돌아오지 않음 */
    return 0;
}
```

## 커널 API 요약

대기 시간은 틱 단위이며 `KW_NO_WAIT`, `KW_FOREVER`, `KW_MS(ms)`를 쓸 수 있다.

| 분류 | 함수 | ISR에서 호출 |
|------|------|--------------|
| 스레드 | `kw_thread_create` `yield` `sleep` `sleep_until` `exit` `set_priority` `stack_unused` | 불가 (`create`, `set_priority` 제외) |
| 일회성 긴급 선점 | `kw_thread_preempt_once(t)`로 준비된 스레드를 우선순위와 관계없이 최대 2ms 먼저 실행한다. 양보하면 즉시 해제한다. | 가능 |
| 스레드 제어 | `kw_thread_suspend` `resume` `join` | `suspend`(다른 스레드), `resume` 가능 |
| 코어 이동 | `kw_thread_set_affinity` `get_affinity` `migrate` | 가능 (다른 스레드 대상) |
| 상태 조회 | `kw_thread_state` `get_info` `list`, `kw_cores_online` `kw_core_get_info` | 가능 |
| 코어 간 호출 | `kw_smp_call` | 불가 |
| 직접 알림 | `kw_thread_notify` `kw_thread_notify_wait` (스레드마다 알림 비트 32개, 객체 불필요. 비트 31은 드라이버의 것) | `notify` 가능 |
| 읽기-쓰기 락 | `kw_rwlock_init` `read_lock` `write_lock` `unlock` (쓰는 쪽 우선) | 불가 |
| 스레드 추가 제어 | `kw_thread_abort` `wakeup` `set_data` `get_data`, `kw_sched_lock` `unlock` | `abort` `wakeup` 가능 |
| 세마포어 | `kw_sem_init` `take` `give` | `give` 가능 |
| 뮤텍스 | `kw_mutex_init` `lock` `unlock` (재귀, 우선순위 상속) | 불가 |
| 이벤트 플래그 | `kw_evt_init` `set` `clear` `wait` (ANY/ALL, CLEAR) | `set` `clear` 가능 |
| 메시지 큐 | `kw_msgq_init` `send` `recv` | `KW_NO_WAIT`일 때 가능 |
| 메모리 풀 | `kw_pool_init` `alloc` `free` | 가능 |
| 타이머 | `kw_timer_init` `start` `stop` (콜백은 틱 ISR 문맥) | 가능 |
| 조건 변수 | `kw_cond_init` `wait` `signal` `broadcast` | `signal` `broadcast` 가능 |
| 여러 객체 대기 | `kw_poll`, `kw_poll_signal_raise` `reset` | `raise` 가능 |
| 스핀락, 인터럽트 | `kw_spin_lock` `unlock`, `kw_irq_lock` `unlock`, `kw_is_in_isr` | 가능 |
| 원자 연산 | `kw_atomic_*` (`kw/kw_atomic.h`) | 가능 |
| 시간 | `kw_uptime_ms` `kw_busy_wait`, `kw_timer_status_get` `status_sync`, `kw_tick_next_timeout` `kw_tick_advance` | `status_sync` 제외 가능 |
| 힙 ([doc/heap.md](doc/heap.md)) | `kw_heap_init` `add` `alloc` `free` `realloc` `alloc_aligned` `info` | `init` `add` `info` 제외, `KW_NO_WAIT`일 때 가능 |
| 남는 RAM 전체의 힙 (`KW_CFG_SYS_HEAP`) | `kw_malloc` `kw_free` `kw_calloc` `kw_realloc` `kw_malloc_aligned` | 가능 |
| 워크큐 | `kw_work_submit` `cancel`, `kw_dwork_schedule`, `kw_workq_flush`, `kw_sys_workq` (`kw/kw_work.h`) | `submit` `schedule` 가능 |
| 트리거 ([doc/trigger.md](doc/trigger.md), `KW_CFG_TRIG`) | `kw_trig_init` `fire` `set_swap` `post` `post_in` `attach` `cancel` `frame` `done` `wait` `job_wait`, `kw_trig_txn_*` (`kw/kw_trig.h`): vsync 같은 신호의 프레임 번호에 맞춰 함수, 깨우기, 워크를 실행 | `init` `destroy` `find` `wait` `job_wait` 제외 가능 |
| 모듈 로더용 정리 | `kw_timer_purge_range` `kw_work_purge_range` `kw_thread_scan_range` (주소 범위 안의 타이머, 작업, 스레드를 없애고 남은 것을 센다. `KW_CFG_MODULES`) | 불가 |

스레드 생성 시 `affinity`는 후보 코어를 지정한다. `KW_AFFINITY_ANY`이면 전체 코어에서 선택한다. 아래 예제는 2번과 3번 중 한 코어에 고정된다. 선택한 코어는 `kw_thread_get_affinity(&t)`로 확인한다.

```c
static kw_thread_t t;
static uint32_t stack[256];
kw_thread_create(&t, "ctrl", ctrl_main, NULL, stack, sizeof(stack),
                 5 /* 우선순위 */, KW_CORE(2) | KW_CORE(3));
```

## 데이터 패싱

| 객체 | 전달 방식 | 특징 | ISR에서 넣기 |
|------|-----------|------|--------------|
| 메시지 큐 `kw_msgq` | 고정 크기 복사 | 꽉 차면 송신자 대기. `peek`, `purge` | `KW_NO_WAIT`일 때 가능 |
| 큐 / FIFO / LIFO `kw_queue` `kw_fifo` `kw_lifo` | 포인터 (복사 없음) | 크기 제한 없음. 항목의 첫 워드를 커널이 연결용으로 씀 | 가능 |
| 스택 `kw_stack` | 워드 값 | 고정 크기, 후입선출 | 가능 |
| 파이프 `kw_pipe` | 바이트 스트림 | 부분 읽기/쓰기, 쓰는 쪽은 다 쓸 때까지 대기 | `KW_NO_WAIT`일 때 가능 |
| 메일박스 `kw_mbox` | 가변 크기, 동기 | 수신자가 받아야 송신이 끝남. 상대 스레드 지정 가능 | 불가 |
| 링 버퍼 `kw_ring` | 바이트 | 락 없음. 생산자 하나, 소비자 하나 전용. 대기 없음. `kw_ring_span`과 `kw_ring_skip`으로 복사 없이 꺼낼 수 있음 (FIFO, DMA) | 가능 |
| 액터 이벤트 | 풀 이벤트 포인터 | 발행/구독, 참조 계수 자동 반환 | 가능 |

ISR 안에서, 또는 인터럽트를 막거나 (`kw_irq_lock`) 스핀락을 잡은 (`kw_spin_lock`) 동안에는 대기할 수 없다. 그때 대기해야 하는 호출은 아무것도 바꾸지 않고 바로 `KW_EISR`을 돌려준다 (포인터를 돌려주는 호출은 `NULL`, `kw_pipe_read`와 `kw_pipe_write`는 그때까지 옮긴 바이트 수나 `KW_ETIMEOUT`).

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
/* main(): kw_work_init(&rx_work, rx_handler); */

/* 드라이버의 처리기: 원인을 지우고 1을 돌려준다. 할 일이 없었으면 0 */
static int my_uart_isr(const struct kw_device *dev)
{
    ...
    kw_work_submit(&kw_sys_workq, &rx_work);
    return 1;
}
```

정해진 이름의 함수(CMSIS의 `..._IRQHandler`)를 만들어도 인터럽트에 연결되지 않는다. 벡터 표는 빌드가 디바이스트리로 만들고, 선마다 그 장치의 드라이버가 등록한 처리기를 부른다. 드라이버가 없는 하드웨어의 선은 칩 코드의 `kw_soc_irq(line)`가 받는다 ([디바이스트리 안내서, 인터럽트](doc/devicetree.md#인터럽트), [드라이버 안내서](doc/drivers.md)).

## 이벤트에 의한 선점

세마포어, 뮤텍스, 이벤트 플래그, 메시지 큐, 액터 이벤트, 타이머로 더 급한 스레드가 깨어나면 타임 슬라이스를 기다리지 않고 선점한다. 스레드와 ISR 어느 쪽에서 신호해도 같다.

- 같은 코어: PendSV를 걸어 커널 호출 직후(ISR이면 ISR 종료 후) 전환한다.
- 다른 코어: IPI를 보내 그 코어가 전환한다.
- 같은 우선순위는 기본 1ms씩 번갈아 실행한다. 준비 스레드 하나에 `kw_thread_preempt_once()`를 요청하면 우선순위에 관계없이 한 번 먼저 실행한다. 최대 2ms이며 양보하거나 대기하면 끝난다.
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
- `kw_thread_list`로 전체 스레드의 상태, 우선순위, 실행 코어, 허용 코어, 스택 여유, 전환 횟수, 코어 이동 횟수, 실행 틱을 한 번에 얻는다. 이름은 15자까지 복사해 오고, 목록을 만드는 동안 스레드가 끝나도 된다. 현황판이나 디버그 셸에 그대로 쓸 수 있다.

## 코어 이동

```c
kw_thread_migrate(&t, 3);                       /* 3번 코어에 고정 */
kw_thread_set_affinity(&t, KW_CORE(2) | KW_CORE(3));
kw_thread_migrate(NULL, 5);                     /* 자기 자신: 반환 시 이미 5번 코어 */
```

- 기본 정책은 생성할 때 허용한 코어 가운데 부하가 가장 낮은 코어 한 개를 선택한다. 대기, 깨우기, 양보 후에도 그 코어에서 실행한다.
- 위의 두 번째 호출은 코어 2와 3 중 하나를 다시 선택하고 고정한다. 실행 중이던 다른 코어에서 내려와야 하면 IPI를 보낸다. `kw_thread_get_affinity()`로 배정된 비트를, 스레드 정보의 `migrations`로 실제 이동 횟수를 확인한다.
- `KW_CFG_SMP_AUTO_MIGRATE=1`을 설정하면 허용 범위 안에서 실행 중에도 부하를 나눈다. [동작과 예제](doc/scheduling-vsync.md)에 두 정책을 정리했다.

## IPI

코어당 수신용 인터럽트 선 하나를 쓴다. 기존 포트는 IPI를 받으면 스케줄러를 다시 돌리고 대기 중인 호출이 있으면 함께 실행한다. [16코어 QEMU 보드](doc/qemu-smp.md)는 목적지별 IRQ 224~239와 [패킷 메일박스](doc/qemu-ipi-design.md)를 사용한다. 원격 호출이나 IRQ 작업만 있으면 별도 스케줄링을 요청하지 않는다.

| 받은 코어가 하는 일 | 쓰이는 곳 |
|------|-----------|
| 스케줄러를 다시 돌림 | 다른 코어의 스레드 깨우기, 선점, 정지, 코어 이동 |
| 지정 함수를 실행 | `kw_smp_call` |
| 장치 IRQ 작업 | 원격 마스킹과 pending |
| 등록한 수면을 비동기로 해제 | 패킷 모드의 `kw_ipi_sleep`, `kw_ipi_token_get`, `kw_ipi_wake` |

```c
static void flush_cache(void *arg) { /* 코어별 레지스터 설정 등 */ }
kw_smp_call(KW_AFFINITY_ANY, flush_cache, NULL);   /* 모든 코어에서 실행 후 반환 */
```

기존 칩 포트는 `kw_soc_ipi_send(core)`, `kw_soc_ipi_ack()`를 정의한다. 패킷 모드의 레지스터 접근은 [보드 헤더](boards/qemu_m3_c16/kw_ipi_mailbox.h)에 있다. 어느 선인지는 디바이스트리의 `ipi` 노드에 적고, 핸들러는 `arch/arm/kw_arm_irq.c`에 있다.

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
  - 깨우는 쪽이 객체를 마지막으로 건드리는 일은 객체 락을 푸는 것이다. 그래서 세마포어, 이벤트 플래그, 큐, 스택, 메시지 큐는 기다리던 것을 받아 돌아온 즉시 없애거나 그 메모리를 다시 써도 된다 (완료를 기다리는 객체를 스택에 두어도 된다). 그 뒤로는 아무도 그 객체를 쓰지 않아야 한다.
  - 락 순서는 항상 커널 락 → 객체 락 → 원자 연산 안의 락이다. 객체 락만 잡은 상태에서 커널 락을 잡지 않는다.
  - 코어가 2개 이상이면 커널 락은 번호표 방식이다. 먼저 온 코어가 먼저 들어간다 (`KW_CFG_KLOCK_FAIR`).
  - 우선순위 상속은 스레드가 실제로 뮤텍스를 기다릴 때만 동작하므로, 경합 없는 잠금은 상속 처리를 거치지 않는다.
  - 뮤텍스는 기다리는 스레드가 있으면 풀릴 때 그 스레드에게 바로 넘어간다. 그래서 주인이 없는 뮤텍스에는 기다리는 스레드도 없고, 잠금은 주인만 보면 된다. 이 규칙은 `tests/emu/kwmutexmc.py`가 모델의 모든 상태에서 확인한다.
  - 한 코어 빌드에서는 스핀락, 인터럽트 막기, `kw_thread_self`, 원자 연산이 함수 호출 없이 그 자리에 들어간다. 모듈은 같은 이름의 진짜 함수를 부르므로 모듈 파일은 코어 수와 상관없다.
  - 자주 쓰는 호출의 사이클, 크기, 락과 함수 포인터 호출의 수는 [doc/generated/paths.md](doc/generated/paths.md)에 있고, 한도를 넘으면 테스트가 실패한다.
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

펌웨어 이미지는 그대로 두고, 따로 빌드한 모듈을 실행 중에 RAM에 올려 실행한다. 모듈 파일(`.kwm`, 형식 2)은 ELF가 아니라 다음만 담은 작은 바이너리다.

| 구성 | 크기 | 내용 |
|------|------|------|
| 헤더와 이름 | 24 + 16바이트 | 형식, CPU 종류, 이미지/BSS/스택 크기, 진입 함수, 우선순위, 정렬 |
| 이미지 | 가변, 128KB까지 | 코드, 상수, 초기값 있는 데이터 |
| 고침 표 | 항목당 2바이트 | 로드 주소를 더할 워드와, 펌웨어 심볼의 주소를 받을 워드 |
| CRC-32 | 4바이트 | 파일 전체 |

**동작 원리**

- 모듈은 주소 0 기준으로 링크하고 **어느 주소에 올려도 실행된다.**
- 펌웨어 심볼은 이름 대신 32비트 키로 적는다. 키는 이름, 선언, 선언이 쓰는 구조체의 해시다. 로더는 키를 펌웨어의 내보내기 표에서 찾아 주소를 채운다. 그래서 **펌웨어를 다시 빌드해도 모듈 파일은 그대로 쓴다.** 모듈이 쓰는 함수의 선언이 바뀌면 `KW_ENOSYM`으로 거절된다 ([빌드 설명서](doc/BUILD.md#모듈에-함수를-내보내기)).
- 로더는 헤더의 모든 값과 고침 항목을 쓰기 전에 검사하고, CRC가 맞기 전에는 아무것도 실행하지 않는다.

**두 종류**

| 종류 | 선언 | 수명 |
|------|------|------|
| 상주 모듈 (드라이버) | `KW_MODULE(name, version, init, exit)` | 로드 시 `init()`, 언로드 시 `exit()`. 그 사이 계속 상주 |
| 프로그램 | `int main(int argc, char **argv)` 또는 `KW_APP(name, version, main, stack, prio)` | 자기 스레드에서 실행된다. `main()`의 반환값이나 `kw_app_exit(n)`이 종료 코드다. 같은 소스를 펌웨어에 넣을 수도 있다 ([애플리케이션 안내서](doc/applications.md)) |

```c
/* 모듈 소스 */
static int my_init(void) { return demo_dev_register(&ops); }
static void my_exit(void) { demo_dev_unregister(&ops); }
KW_MODULE("mydrv", 1, my_init, my_exit);
```

```c
/* 펌웨어 쪽 */
kw_mod_init(arena, sizeof(arena));                      /* 쓰기와 실행이 되는 RAM. (NULL, 0): 시스템 힙 (doc/heap.md) */
kw_mod_load(file, size, argc, argv);                    /* insmod, 또는 프로그램 실행 */
kw_mod_wait("prog", &code, KW_FOREVER);                 /* 프로그램이 끝나기를 기다리고 종료 코드를 받는다 */
kw_mod_list(status, 8);                                 /* lsmod */
kw_mod_unload("mydrv");                                 /* rmmod */
kw_mod_shell_init(&fs);                                 /* 쉘 명령 lsmod insmod rmmod load run */
kw_fs_load_modules(&fs, "/mod", report, NULL);          /* /mod의 .kwm 파일을 모두 싣는다. 거절된 파일마다 report() */
```

UART처럼 조각으로 들어오는 경우 `kw_mod_load_begin` / `write` / `end`를 쓴다. 파일을 따로 저장하지 않고 받은 바이트를 바로 최종 위치에 쓴다.

**언로드**: 그 모듈의 장치 드라이버를 떼고(쓰는 곳이 있으면 `KW_EBUSY`, 아무것도 바뀌지 않는다) `exit()`를 부른 뒤, 모듈 메모리를 가리키는 콜백, 쉘 명령, 타이머, 작업, 스레드, 장치 참조, 열린 파일을 주소 범위로 찾아 없애고 메모리를 반납한다. `KW_CFG_MOD_KILL_WAIT_MS` 안에 끝나지 않는 것이 있으면(예: 펌웨어의 뮤텍스를 쥔 스레드) 메모리를 남겨 두고 `KW_ETIMEOUT`을 돌려준다. `lsmod`에 `stuck`으로 보이고, 다음 `kw_mod_reap()`이나 `kw_mod_unload()`가 다시 시도한다.

**빌드**: `kw_add_image(... EXPORTS ALL)`과 `kw_add_module()`을 쓴다 ([빌드 설명서](doc/BUILD.md#모듈에-함수를-내보내기)). 예제는 `samples/modhost`와 `samples/modules`에 있고, 만드는 법과 오류의 뜻은 [모듈 작성 안내서](doc/modules.md)에 있다. 모듈 도구를 돌릴 파이썬은 `KW_PYTHON`으로 정한다.

**검증 범위**

- 호스트 시뮬레이션, 1, 2, 4코어와 틱 없는 모드: 고침 표, 손상된 파일(모든 비트, 모든 길이), 헤더의 모든 항목, 프로그램의 인자와 종료 코드, 고정(`kw_mod_ref`), 잊고 남긴 타이머, 작업, 작업 큐, 쉘 명령, 열린 파일, 남이 쓰는 장치, 뮤텍스를 쥔 스레드, 네 스레드의 동시 로드와 언로드.
- 무작위 파일을 로더와 따로 쓴 파이썬 모델에 함께 넣어 결과와 메모리를 바이트 단위로 비교한다 (`module.fuzz`).
- Cortex-M0과 Cortex-M3의 기계어(시뮬레이터 `scripts/kwemu`): 한 번 만든 모듈 파일을 서로 다른 펌웨어와 주소에 싣기, 거절할 파일, 심어 둔 결함 (`module.emu_m0`, `module.emu_m3`). `samples/modhost`를 리셋부터 돌려 쉘로 예제 모듈을 모두 싣는다 (`test-modules` 타깃).
- 드라이버가 모듈인 장치 하나를 실제 커널 위에서, 한 코어와 두 코어로: 싣기, 두 스레드의 동시 사용, 절전과 복귀, 쓰는 스레드가 남아 있을 때의 언로드 거절, 참조를 쥔 프로그램의 강제 종료 (`emu.drvmod_1`, `emu.drvmod_2`, [모듈 작성 안내서](doc/modules.md#쓰는-중에-재우고-내리기)).
- 확인하지 못한 것: 실제 칩, 캐시가 있는 칩에서의 적재(Cortex-M7의 캐시 동작은 모델로만 확인했다), RISC-V.

**제한**

- 모듈은 RAM에서 실행된다. 모듈 영역(`kw_mod_init`에 준 메모리)이 실행 가능해야 한다.
- 모듈끼리 심볼을 직접 주고받을 수 없다. 펌웨어가 제공하는 등록 함수를 거친다 (`samples/modhost`).
- 모듈을 로드하거나 언로드하는 스레드, `kw_mod_wait()`로 기다리는 스레드를 강제로 끝내면 그 모듈은 재부팅할 때까지 남는다.
- 서명 검증은 없다. CRC는 손상만 잡는다. 신뢰할 수 없는 경로로 받는 모듈은 실행 전에 서명을 따로 확인해야 한다.
- C++ 전역 생성자(`.init_array`)는 지원하지 않는다.

## 마이크로 쉘

UART 같은 문자 스트림 위에서 도는 작은 명령줄이다 (`kw/kw_shell.h`, 코드 약 4.4KB).

```
kw> ps
ID       NAME         STATE     PRI CPU AFFINITY STACK-FREE SWITCHES CPU-MS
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
| `ps` | 스레드 목록: 상태, 우선순위, 코어, 허용 코어, 스택 여유, 전환 횟수, 실행 시간 (밀리초) |
| `cores` | 코어별 상태, 실행 중인 스레드, 전환 횟수, 유휴 비율 |
| `kill` `suspend` `resume` `<스레드>` | 스레드 종료, 정지, 재개 |
| `prio <스레드> <n>` | 우선순위 변경 |
| `taskset <스레드> <마스크>` | 허용 코어 변경 (코어 이동) |
| `uptime` | 가동 시간 |
| `echo` | 인자 출력 |

모듈 명령은 `kw_mod_shell_init()`이 더한다:

| 명령 | 내용 |
|------|------|
| `lsmod` | 로드된 모듈(최대 8개)과 남은 모듈 메모리. 상태는 `live`, `exit=코드`, `stuck`, `busy` |
| `insmod <크기> [인자]...` | 모듈 로드 또는 프로그램 실행. 명령 뒤에 `.kwm` 파일을 그대로 보낸다 |
| `rmmod <모듈>` | 모듈 언로드, 실행 중인 프로그램 중단 |
| `load <file.kwm> [인자]...` | 파일에서 로드. 프로그램은 뒤에서 돈다 |
| `run <file.kwm> [인자]...` | 파일의 프로그램을 실행하고 끝날 때까지 기다려 종료 코드를 보여 준다 |

`<스레드>`는 이름이나 `ps`가 보여 주는 ID다. 커널이 현재 목록에 가진 스레드만 대상이 되므로 잘못된 ID는 거부된다. 뮤텍스를 쥔 스레드는 `kill`이 거부한다. 그 뮤텍스를 풀 사람이 없어지기 때문이다.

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

**명령 추가**: 펌웨어와 모듈 모두 가능하다. 이미 있는 이름이면 `KW_EEXIST`다. 모듈은 `exit()`에서 해제한다 (`samples/modules/shellcmd_drv.c`). 모듈의 명령이 도는 동안에는 그 모듈을 언로드할 수 없다.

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

## 앱에서 플래시 읽기

[`flash_read.c`](doc/examples/flash_read.c)의 `read_fixed(buf)`는 `ref_m3` 보드의 NOR0에서 오프셋 `0x1000`부터 16바이트를 읽는다. 장치를 이름으로 고를 때는 `read_named(name, buf)`를 쓴다. 이름이 반드시 NOR0를 가리켜야 한다면 `read_only_nor0(name, buf)`를 쓴다. 세 함수는 이 예제에서 정의한다.

[`<kw/typed.h>` 사용법](doc/spi-flash.md#프로그램에서-쓰기)에서는 잘못된 장치 종류를 컴파일할 때와 실행할 때 각각 어떻게 거부하는지 설명한다. [클래스별 핸들](doc/drivers.md#클래스를-쓰는-법)은 하나에 1바이트이며 현재 펌웨어에서만 유효하다.

## 파일 시스템 (littlefs)

SPI 플래시 등에 파일을 저장한다. 파일 시스템 본체는 [littlefs](https://github.com/littlefs-project/littlefs) v2.11.3을 `third_party/littlefs`에 그대로 넣었고 (BSD-3-Clause, 수정 없음), kw-rtos 쪽은 연결 계층이다 (`kw/kw_fs.h`).

- **전원 차단 안전**: 파일을 쓰다 전원이 끊겨도 재부팅하면 이전 내용이나 새 내용 중 하나가 온전히 남는다.
- **마모 평준화**, 디렉터리, 임의 위치 읽기/쓰기.
- **동적 할당 없음**: 버퍼는 `kw_fs_t`, `kw_file_t` 안에 있다.
- **스레드 안전**: 파일 시스템마다 뮤텍스 하나로 보호하고, 호출마다 한 번만 잡는다. 여러 스레드가 파일 하나를 함께 써도 된다 (위치를 공유한다). 읽는 중에 다른 스레드가 닫으면, 닫기가 읽기를 기다리고 그다음 읽기는 `KW_EINVAL`을 받는다.

```c
#include <kw/kw_fs.h>
#include <kw/kw_module.h>                   /* kw_fs_load_modules() */
#include <kw/spinor.h>

static kw_spinor_t nor = { .select = spi_cs, .xfer = spi_xfer, .ctx = &spi1 };
static kw_fs_t fs;

kw_spinor_init(&nor, 0);                    /* JEDEC ID로 용량 인식 */
kw_fs_mount(&fs, &nor.dev);                 /* 지우지 않는다. 새 칩은 먼저 kw_fs_format(&fs, &nor.dev) */
kw_fs_write_file(&fs, "/cfg", &cfg, sizeof(cfg));
kw_fs_load_modules(&fs, "/mod", NULL, NULL);  /* /mod의 .kwm 파일을 모두 싣는다 */
kw_fs_shell_init(&fs);                      /* 쉘에 ls, cat 등 추가 */
```

| 구성 | 내용 |
|------|------|
| 파일 API | `kw_fs_open` `read` `write` `seek` `size` `sync` `close`, `kw_fs_read_file` `write_file` |
| 이름 API | `kw_fs_remove` `rename` `mkdir` `stat` `opendir` `readdir` `closedir` `usage` |
| SPI NOR 칩 | `kw_spinor_init` (`kw/spinor.h`): 표준 JEDEC 명령(읽기 03h, 페이지 쓰기 02h, 4KB 섹터 지우기 20h), 3바이트 주소, 16MB까지. SPI 전송 함수와 칩 선택 함수만 주면 된다. 디바이스트리에 적은 플래시는 드라이버 `spi_nor`가 맡는다: 물리 주소로 읽고 쓰기, 쓰기 보호, 네 줄, 보안 레지스터 ([doc/spi-flash.md](doc/spi-flash.md)) |
| 파티션 | `kw_blockdev_from_partition` (`kw/storage.h`): 디바이스트리에 적은 파티션 위에 올린다. NOR, eMMC, RAM 디스크가 같다 ([doc/storage.md](doc/storage.md)) |
| RAM 디스크 | `kw_ramdisk_init` (`kw/blockdev.h`): 테스트용. 메모리의 실제 크기를 함께 준다. 디스크가 그보다 크면 `KW_EINVAL` |
| 다른 저장 장치 | `kw_blockdev_t`에 읽기, 쓰기, 지우기 함수를 채우면 된다 (내장 플래시 등) |
| 모듈 연동 (`kw/kw_module.h`) | `kw_fs_load_module(fs, path, flags, argc, argv, &key)`, `kw_fs_load_modules(fs, dir, report, ctx)` |
| 루트 파일 시스템 | `kw_fs_set_root(&fs)`로 정하고 `kw_fs_root()`로 얻는다. 모듈은 이 함수로 파일 시스템을 찾는다 |
| 모듈 정리 | `kw_fs_purge(lo, hi)`: 그 메모리 범위에 있는 열린 파일과 디렉터리를 모두 닫는다. 모듈 메모리를 반납하기 전에 부른다 |

쉘 명령 (`kw_fs_shell_init` 호출 시 추가):

| 명령 | 내용 |
|------|------|
| `ls [dir]` `cat <file>` `rm <path>` `mv <a> <b>` `mkdir <dir>` `df` | 일반 파일 조작 |
| `put <file> <size>` | 파일 받기. 명령 뒤에 내용을 그대로 보낸다 |

```
kw> put /mod/hello.kwm 428
send 428 bytes
ok
```

**빌드**: `lfs.c`와 `kw/kw_fs.h`를 포함하는 모든 파일에 같은 littlefs 옵션을 줘야 한다. 다르면 구조체 크기가 어긋난다. 옵션은 `include/kw/kw_config.h`에만 있다. CMake 빌드는 그 헤더를 모든 파일(`lfs.c` 포함)에 강제로 포함시키고, 옵션이 빠지면 `kw/kw_fs.h`가 컴파일을 멈춘다.

**크기** (Cortex-M3, `-Os`): littlefs 약 16.1KB, 연결 계층과 드라이버 약 2.9KB, 쉘 명령 약 1.6KB. RAM은 파일 시스템당 약 0.4KB, 열린 파일당 약 0.2KB.

**검증**

- 호스트: RAM 디스크와 **SPI NOR 칩 모델** 위에서 파일/디렉터리 조작, 20KB 파일, 재마운트, 디스크 가득 참과 복구, 4개 스레드 동시 사용. 칩 모델은 "쓰기 허용 없이 쓰기", "지우지 않은 곳에 쓰기", "페이지 경계 넘기"를 위반으로 세는데 0건이었다.
- 전원 차단: 파일을 교체하는 도중 플래시 동작 17개 지점마다 전원을 끊고 재부팅했다. 매번 포맷 없이 마운트되고, 파일은 이전 내용 그대로였으며, 다른 파일도 온전했다.
- 닫기와 정리: 읽는 도중의 `close`와 `purge`, 두 스레드가 쓰고 읽는 파일 하나, 모듈 메모리 안의 파일과 디렉터리를 정리한 뒤 그 메모리를 덮어쓰기, 정리가 끝날 때까지의 모든 플래시 동작에서 전원 차단.
- 에뮬레이터: 쉘로 파일 올리기, `ls`/`cat`/`mv`/`rm`, 디스크 가득 참.
- **확인하지 못한 것**: 실제 SPI 플래시 칩. 칩 모델은 바쁨 상태(지우기 약 50ms)를 흉내 내지 않고, 칩마다 다른 보호 비트나 4바이트 주소 모드도 다루지 않는다.

**제한**

- 파일을 닫거나 `kw_fs_sync`를 해야 내용이 플래시에 확정된다.
- 열리지 않은 파일이나 이미 닫은 파일을 쓰면 `KW_EINVAL`, 열려 있는 `kw_file_t`를 같은 파일 시스템에서 다시 열면 `KW_EBUSY`다. 초기화하지 않은 `kw_file_t`와, 한 파일 시스템에서 연 채로 다른 파일 시스템에서 다시 여는 실수는 잡지 못한다.
- 여는 방식(`KW_FS_O_RDONLY`, `KW_FS_O_WRONLY`, `KW_FS_O_RDWR`)은 꼭 하나를 줘야 한다. POSIX의 `O_RDONLY`(0)를 주면 `KW_EINVAL`이다.
- 파일을 연 채로 `kw_fs_unmount`하면 확정하지 않은 내용은 사라지고, 그 파일은 닫힌 것이 된다.
- 파일 이름은 63자까지.
- littlefs는 스택을 많이 쓴다. 파일 시스템을 부르는 스레드(쉘 포함)는 스택을 2KB 이상 잡는다. 정확한 필요량은 실기에서 `ps`의 STACK-FREE로 확인한다.
- 쓰기와 지우기를 기다리는 동안 드라이버는 잔다(`wait`가 `NULL`일 때). 우선순위가 낮은 스레드도 그동안 돈다. `wait`에 자기 함수를 넣으면 그 함수가 기다리는 방법을 정한다.

## 틱리스, 시간, CPU 사용 시간

**틱리스** (`KW_CFG_TICKLESS=1`)

- 시간은 모든 코어가 공유하는 시계에서 읽는다. 할 일이 없는 코어는 주기 틱을 끄고 잔다.
- 가장 가까운 타임아웃 시각에 일회성 알람을 걸어 둔다. 모든 코어가 자고 있어도 알람이 깨운다.
- 스레드를 돌리는 코어만 주기 틱을 받는다 (타임 슬라이스용).
- **칩이 두 가지를 제공해야 한다** (`kw_soc.h`): 모든 코어가 같은 값을 읽는, 틱 단위의 시계 `kw_soc_clock_ticks()`와 일회성 알람 `kw_soc_alarm_set()`. 둘이 있으면 `KW_SOC_HAS_SHARED_COUNTER`를 정의한다. 없으면 빌드가 거부한다. 코어마다 따로 있는 SysTick만으로는 코어 간 시간을 맞출 수 없어서 틱리스를 쓸 수 없다. 기본값은 꺼짐이다.
- **타이머 드라이버가 있으면 둘 다 있는 것이다** (`kw/systimer.h`). 보드의 `/chosen/kw,system-timer`가 클래스 `timer`의 장치 하나를 가리키고, `kw_soc.h`가 `kw_soc_clock_start()`, `kw_soc_clock_ticks()`, `kw_soc_alarm_set()`을 `kw_systimer_*()`로 잇는다. `main()`은 `kw_kernel_start()` 앞에서 `kw_dev_init(0)`을 부른다. 그 장치가 준비되지 않았거나 주파수가 틱 주파수의 배수가 아니면 `kw_fatal_hook(5)`로 멈춘다.

**SysTick이 없는 CPU** (Cortex-M0, M0+에서는 선택 사항이다): `kw_soc.h`에 `KW_SOC_HAS_SYSTICK 0`을 적고, 같은 방법으로 시스템 타이머를 잇고, 옵션 `KW_CFG_TICK_FROM_SYSTIMER=1`을 켠다. 그 장치가 틱을 만든다. 코어 하나이고 틱리스가 아닐 때만 된다.

`kw_time_us()`는 부팅 후 마이크로초를 돌려준다. 기본 해상도는 틱 단위(1ms)다. 패킷 모드의 16코어 QEMU는 공용 가상 시계를 1µs 단위로 읽는다.

**CPU 사용 시간**: 문맥 전환 때마다 코어의 사이클 카운터(Cortex-M3의 DWT)로 스레드별 실행 시간을 잰다. `kw_thread_get_info`의 `run_us`와 쉘 `ps`의 CPU-MS 열에 나온다. 실행 중인 스레드는 마지막 전환이나 슬라이스 종료 시점까지만 반영된다. SoC에 DWT가 없거나 Cortex-M0, M0+이면 0으로 나온다.

## 폴트 처리와 스택 가드

**폴트 처리기** (`kw/kw_fault.h`): HardFault, MemManage, BusFault, UsageFault를 포트가 받아 원인, 스레드와 그 이름, 코어, 레지스터를 `kw_fault_info_t`에 담는다. Cortex-M0, M0+에는 HardFault뿐이고 하드웨어가 원인을 알려 주지 않는다. 그래서 "hard fault" 아니면 "stack overflow"로 나온다.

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
- 마지막 폴트는 `kw_last_fault`에 남는다. RAM의 변수이므로 그 실행 동안만이다. 리셋 뒤에도 보려면 `KW_CFG_CRASH_RECORD=1`이다.

**MPU 스택 가드** (`KW_CFG_MPU_STACK_GUARD=1`): 문맥 전환 때마다 실행할 스레드의 스택 바닥 근처 32바이트를 쓰기 금지로 건다. FPU를 쓰는 이미지(`KW_CFG_FPU=1`)에서는 128바이트다: CPU가 FP 레지스터 자리를 비워 둔 채 건너뛰므로 32바이트로는 넘침을 놓친다. 이런 이미지의 스택은 `KW_ARCH_STACK_BASE_ALIGN`(128바이트)에 맞춰 두어야 한다. 맞추지 않으면 정렬하느라 스택을 최대 124바이트 더 쓴다. 가드가 차지하는 만큼 스레드의 최소 스택(`KW_ARCH_STACK_MIN_WORDS`)도 커진다: 192바이트, FPU를 쓰는 이미지에서는 544바이트. 스택이 넘치는 순간 폴트가 나고 "stack overflow"로 보고된다. MPU가 있는 칩에서만 켤 수 있다: 칩의 `kw_soc.h`가 `KW_SOC_HAS_MPU`를 정의해야 하고 Cortex-M0에는 없다. 정의했는데 실제로 없으면 시작할 때 `kw_fatal_hook(5)`로 멈춘다. 한 번에 가드보다 크게 건너뛰는 넘침은 못 잡으므로, 문맥 전환 때의 표식 검사도 그대로 둔다.

## 운영: 로그, 크래시 기록, 이미지의 이름표

모두 기본이 꺼짐이고, 끄면 코드가 없다. 켜는 법과 순서는 [운영 안내서](doc/ops/OPERATING.md)에, 증상으로 찾는 표는 [RUNBOOK](doc/ops/RUNBOOK.md)에 있다.

| 하는 일 | 옵션 | PC에서 |
|---|---|---|
| 로그. 이미지에는 번호만 들고 글은 PC의 도구가 ELF에서 찾는다 (`kw/log.h`) | `KW_CFG_LOG_LEVEL` | `kw log` |
| 크래시 기록. 원인, 레지스터, 스택의 일부가 리셋 뒤에도 남는다. 전원이 꺼져도 남기려면 `KW_CFG_CRASH_SAVE` (`kw/crash.h`) | `KW_CFG_CRASH_RECORD` | `kw crash` |
| 이미지의 이름표와 상태. 어느 빌드가 도는지, 스레드와 스택과 힙 | `KW_CFG_DIAG_SHELL` | `kw status` |
| 감독. 스레드가 제때 알리는 동안에만 워치독을 먹인다 (`kw/supervise.h`) | `KW_CFG_SUPERVISE` | |
| 회복. 폴트 뒤에 할 일을 표로 정한다 (`kw/recovery.h`) | `KW_CFG_RECOVERY` | |

## 구현하지 않은 것

| 항목 | 이유 |
|------|------|
| 사용자 모드, 시스템 콜, 메모리 도메인 | MPU 설정이 SoC마다 달라 보드 없이 검증할 수 없다 |
| CPU의 절전 모드 | 하드웨어 의존. 장치의 절전과 복귀는 있다 (`kw_pm_suspend()`, `kw_pm_resume()`, `kw/device.h`) |
| 협력형 우선순위, EDF | 선점형 우선순위와 `kw_sched_lock`으로 대체 |
| futex, 스레드 로컬 저장소, errno, 트레이싱 | 필요할 때 추가 |

## 알려진 한계
- 64비트 나눗셈을 쓰므로 링크 시 `libgcc`가 필요하다 (`-lgcc`).
- 기본 힙은 힙 자신의 락을 잡고 빈 블록 목록을 훑는다. 단편화가 심하면 그 코어의 인터럽트 지연이 늘어난다. `KW_CFG_HEAP_TLSF=1`은 훑지 않고 일정한 걸음 안에 찾는다 ([힙 안내서](doc/heap.md)). 실시간 경로에는 메모리 풀(`kw_pool`)도 쓸 수 있다.
- `kw_thread_abort`는 대상이 쥔 뮤텍스를 풀어 주지 않는다. `kw_smp_call` 안에 있는 스레드는 그 호출이 끝난 뒤에 종료된다.
- `kw_busy_wait`는 보정된 루프라 정확하지 않다.

- 실기 미검증 (위 표 참조).
- 타임아웃 삽입은 대기 중인 스레드 수에 비례하는 시간이 든다. 스레드가 수백 개면 개선이 필요하다.
- 객체 상태는 객체별 락으로 나눴지만, **스레드를 재우고 깨우는 일과 문맥 전환은 커널 락 하나**를 거친다. 코어별 스케줄러 락으로 나누는 것이 남은 단계다.
- 뮤텍스를 쥔 스레드를 정지시키면 그 뮤텍스를 기다리는 스레드도 함께 멈춘다. 커널이 막아 주지 않는다.
- `kw_smp_call`은 한 번에 하나씩 직렬로 처리된다. 대상 코어가 인터럽트를 오래 막고 있으면 그만큼 기다린다.
- 코어를 실행 중에 끄거나 켜는 기능(hotplug)은 없다.
- 틱 없는 모드(`KW_CFG_TICKLESS=1`)는 기본이 아니고, 코어들이 공유하는 시계와 알람을 칩이 주어야 한다. 끄면 유휴 코어는 `WFI`로 대기하지만 틱마다 깬다.
- MPU는 스택 가드(`KW_CFG_MPU_STACK_GUARD`)에만 쓴다. 메모리 영역 보호와 사용자/특권 모드 분리는 없다.
- PC 시뮬레이션에서는 문맥 전환이 커널 호출 지점에서만 일어난다. 임의 명령어 지점에서의 선점은 Cortex-M3와 M0 기계어를 돌리는 `scripts/kwemu`에서 확인한다.
