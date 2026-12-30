# 빌드 설명서

[README](../README.md)의 "빌드" 장을 읽은 뒤에 보는 문서다. 명령은 모두 소스 트리의 최상위 디렉터리에서 실행한다. 여기서는 Unix Makefiles용 이름(`host-make`, `build/ref_m3-make`)을 쓴다. Ninja가 있으면 `-make`를 뺀 이름을 쓴다.

- [필요한 도구](#필요한-도구)
- [컴파일러 버전](#컴파일러-버전)
- [빌드 트리와 보드](#빌드-트리와-보드)
- [kw 명령](#kw-명령)
- [타깃](#타깃)
- [테스트 골라 돌리기](#테스트-골라-돌리기)
- [설정](#설정)
- [결과 파일과 검사](#결과-파일과-검사)
- [부팅용 이미지 파일](#부팅용-이미지-파일)
- [배포 묶음 만들기](#배포-묶음-만들기)
- [이미지가 무엇인지 알아내기](#이미지가-무엇인지-알아내기)
- [돌아가는 장치의 상태 보기](#돌아가는-장치의-상태-보기)
- [로그 읽기](#로그-읽기)
- [장치로 파일 보내기](#장치로-파일-보내기)
- [크기 보고서와 한도](#크기-보고서와-한도)
- [이미지, 컴포넌트, 테스트 추가하기](#이미지-컴포넌트-테스트-추가하기)
- [트리 밖의 애플리케이션](#트리-밖의-애플리케이션)
- [파생 칩과 보드](#파생-칩과-보드)
- [자주 보는 오류](#자주-보는-오류)
- [확인한 환경](#확인한-환경)

## 필요한 도구

| 도구 | 쓰는 곳 |
|------|---------|
| CMake 3.21 이상, Ninja 또는 make | 모든 빌드 |
| Python 3.11 이상 (표준 라이브러리만) | 설정, 검사, 테스트 도구. `KW_PYTHON`으로 고른다 |
| 호스트 C 컴파일러 (C11, POSIX 스레드) | 보드 `sim`: 호스트 테스트 |
| `arm-none-eabi-gcc` 10.3 이상과 같은 이름의 `gcc-nm`, `objcopy` | Cortex-M 보드 ([컴파일러 버전](#컴파일러-버전)) |
| `qemu-system-arm` | `kw run`과 `kw build … -t check-qemu`에서 필요하면 [자동 빌드](qemu-smp.md)한다 ([단일 코어](qemu.md)) |
| RISC-V GCC (`riscv32-unknown-elf-`, `riscv64-unknown-elf-`, `riscv-none-elf-` 중 하나) | `ref_rv32`. 없으면 `kwbuild.py`가 호스트 clang으로 문법만 검사한다 |

## 컴파일러 버전

Cortex-M 보드는 `arm-none-eabi-gcc` 10.3(2021년)부터 15.3까지로 빌드한다. 10.3보다 오래된 컴파일러면 구성이 멈추고 `... is GCC 10.2.1, which is too old: kw-rtos needs arm-none-eabi-gcc 10.3 or later`라고 알린다. 트리 밖에서 모듈만 빌드할 때(`kw_add_module()`)도 같고, `kw doctor`도 알려 준다. 15.3보다 새 버전은 막지 않지만 돌려 본 적이 없다.

컴파일러는 `PATH`에서 찾는다. 다른 것을 쓰려면 **새 빌드 디렉터리**에 `-DKW_CROSS_COMPILE=/path/to/bin/arm-none-eabi-`를 준다. 만든 트리의 컴파일러는 바꿀 수 없다. 스스로 컴파일하는 시험(`ctest`의 라벨 `emu`, `qemu`, `tool`)은 언제나 `PATH`의 컴파일러를 쓴다.

여러 버전을 한 번에 돌려 보는 명령은 `kw matrix`다. 버전마다 컴파일러가 있는 디렉터리를 준다.

```sh
python3 scripts/kw matrix ~/tools/gcc-10.3.1 ~/tools/gcc-15.3 -j 4                      # Arm 보드 전부를 빌드
python3 scripts/kw matrix ~/tools/gcc-10.3.1 ~/tools/gcc-15.3 --board qemu_m3 --board emu_m3 --test
python3 scripts/kw matrix ~/tools/gcc-15.3 --board ref_m3 --host -o /tmp/matrix        # 스스로 컴파일하는 시험도
```

- 트리와 기록은 `build/matrix/<버전>/<보드>/`에 생긴다(`matrix.log`). `-o`로 다른 곳을 준다. 보드 하나에 40~300 MB가 든다.
- `--test`는 빌드 뒤에 그 보드의 `check-emu`, `test-modules`, `check-qemu`를 돌린다.
- 컴파일러, 어셈블러, 링커, CMake 가운데 어느 것이든 경고를 하나라도 내면 실패다. 예외는 둘이다. 예제 모듈 `twofile_drv`가 일부러 보이는 `demo_new_feature`와, 하드웨어가 임시 값인 보드라는 CMake의 알림이다.
- 하나라도 실패하면 종료 상태가 1이다. `--json`은 프로그램이 읽을 결과를 낸다.

**한도는 두 가지다.** 보드의 메모리와 `budgets.conf`의 이미지 한도는 어느 버전에서나 그대로 지킨다. GCC 13.3에서 재고 조금만 더한 함수별 바이트, 사이클, 스택 한도는 13.3에서만 그 값으로 검사한다. 다른 버전은 코드가 조금 다르게 나오므로, 시험에 따라 값만 출력하거나 건너뛰거나 15% 넓힌 한도로 검사한다(`tests/emu/ratchet.py`). 크기와 사이클을 바꾸는 작업은 13.3으로 확인한다.

**새 버전에 맞출 때 걸리는 것.** 지금까지 만난 것과 고친 방법이다.

| 버전 | 증상 | 이 트리에서 한 일 |
|------|------|-------------------|
| 10~12 | `-ffreestanding`이면 `main()`에 `return`이 없다고 경고한다 | `kw_kernel_start()` 뒤에 `return 0;`을 둔다 |
| 10 (ld 2.36) | `--no-warn-rwx-segments`를 모른다. ld 2.39부터는 쓰기와 실행이 함께 되는 세그먼트를 경고한다 | 옵션을 쓰지 않고 `kwmod.ld`가 세그먼트를 둘로 나눈다 |
| 10 | Cortex-M0용 `libgcc.a`의 부호 있는 64비트 나눗셈이 C++ 되감기 코드를 끌어온다 | 링커 스크립트가 `__aeabi_unwind_cpp_pr0`, `__aeabi_unwind_cpp_pr1`을 0으로 정한다. 표 자체는 버린다 |
| 10 | 모듈 키를 만들 때 읽는 형 설명에 typedef의 이름 대신 구조체 멤버가 나온다. 같은 소스인데 모듈 키가 달라진다 | `kwmod.py`가 이름을 되돌린다. 키는 10.3부터 15.3까지 같다 |
| 10, 11 | FPU가 있는 CPU에서 정수 계산의 값을 FPU 레지스터에 넣어 둔다. 스레드 문맥이 커지고, `KW_CFG_FPU=0`인 이미지는 검사에 걸린다 | 이 트리의 C 소스는 `-mgeneral-regs-only`로 컴파일한다. 애플리케이션의 소스에는 붙이지 않는다 |
| 10~12 | 어셈블리 파일의 디버그 정보에 빌드한 컴퓨터의 디렉터리가 남는다 | 어셈블러에도 `--debug-prefix-map`을 준다 |
| 15 | 끝의 NUL이 들어가지 않는 문자열 초기값을 경고한다 | 배열 크기를 적지 않고 길이에서 1을 뺀다 |
| 15 (ld 2.45) | 종류를 모르는 전역 레이블로 가는 Thumb 분기를 거부한다 | 어셈블리 함수에는 `.thumb_func`를 붙인다 |

## 빌드 트리와 보드

빌드 트리 하나는 보드 하나, CPU 종류 하나, 툴체인 하나다. 트리를 만드는 방법은 셋이고 결과는 같다.

```sh
cmake --preset ref_m4f-make
cmake -S . -B build/ref_m4-cortex -DKW_BOARD=ref_m4f -DKW_CPU=cortex-m4
python3 scripts/kwbuild.py --boards ref_m3,ref_m3_r2
```

첫째는 프리셋, 둘째는 직접 지정(파생 보드나 다른 CPU 종류), 셋째는 여러 보드를 차례로 구성하고 빌드하는 스크립트다. `kwbuild.py`는 보드 `<b>`의 트리를 `build/<b>`에, Unix Makefiles를 쓰면 `build/<b>-make`에 둔다. 프리셋도 같은 곳을 쓴다.

`kwbuild.py`(와 이를 쓰는 타깃 `boards`, `size-report`, `check-all`, `doc-sizes`)는 그 트리의 캐시에 앞서 준 옵션(`KW_CFG_*`, `KW_CPU`, `CMAKE_C_FLAGS`)이 남아 있으면 `FAIL`로 끝낸다. 보드의 설정이 아닌 것을 보드의 결과로 알리지 않기 위해서다. 옵션을 바꿔 보는 트리는 다른 디렉터리에 만들거나(`cmake -S . -B build/try -DKW_BOARD=ref_m3 -DKW_CFG_...`), 메시지에 나온 `cmake -U<이름> <트리>`로 지운다.

`kwbuild.py`는 실행하는 명령을 하나씩 `kwbuild: $ <명령>`으로 보여 준다. 그 줄을 그대로 붙여 넣어도 같은 일을 한다. 트리마다 편집기가 쓰는 `compile_commands.json`도 생긴다.

동시에 돌릴 작업 수는 환경 변수 `CMAKE_BUILD_PARALLEL_LEVEL`로 정한다. `cmake --build`와 `kwbuild.py`가 모두 따른다. 없으면 make는 하나씩, `kwbuild.py`는 CPU 수만큼 돌린다.

| 보드 | 칩 | CPU 종류 | 코어 | 상태 |
|------|----|----------|------|------|
| `sim` | `sim` | `host` | 테스트마다 다름 | 호스트 테스트 |
| `emu_m3` | `emu_m3` | `cortex-m3` | 2 | `scripts/kwemu`에서 실행: 예제와 커널 시험. 칩은 코어만 다른 `emu_m0` |
| `emu_m3_s` | `emu_m3_s` | `cortex-m3` | 1 | 코어와 RAM이 적은 `emu_m3`. 한 코어의 시험과 ARMv7-M에만 있는 것의 시험 |
| `emu_m3_c16` | `emu_m3_c16` | `cortex-m3` | 16 | 파생 예: 코어가 16개인 `emu_m3` ([16코어로 돌려 보기](#16코어로-돌려-보기)) |
| `emu_m0` | `emu_m0` | `cortex-m0` | 2 | `scripts/kwemu`에서 실행: 예제와 커널 시험 |
| `emu_m0_s` | `emu_m0_s` | `cortex-m0` | 1 | 파생 예: 코어와 RAM이 적은 `emu_m0` |
| `emu_m0p` | `emu_m0p` | `cortex-m0plus` | 2 | 파생 예: `VTOR`와 MPU가 있는 `emu_m0`. 스택 가드 시험 |
| `qemu_m3` | `mps2_an385` | `cortex-m3` | 1 | QEMU에서 실행: 예제와 커널 시험 ([qemu.md](qemu.md)). 임시 값이 없는 보드 |
| `qemu_m4f` | `mps2_an386` | `cortex-m4f` (또는 `cortex-m4`) | 1 | 같음. FPU |
| `qemu_m7f` | `mps2_an500` | `cortex-m7f` (또는 `cortex-m7fd`, `cortex-m7`) | 1 | 같음. FPU, 캐시 |
| `netduino2` | `stm32f205` | `cortex-m3` | 1 | QEMU에서 실행. 실제 칩 STM32F205의 값. 실제 보드에서는 돌려 보지 않았다 ([qemu.md](qemu.md#실제-칩의-보드-stm32f205)) |
| `qemu_m3_c16` | `emu_m3_c16` | `cortex-m3` | 16 | 패치한 QEMU에서 실행: 코어 16개의 SMP ([qemu-smp.md](qemu-smp.md)) |
| `ref_m0` | `kwref_arm_m0` | `cortex-m0` | 2 | 예제. 칩은 번호만 ROM과 BL1의 Cortex-M0 칩과 같다. 클록과 주소가 달라서 부팅 사슬로 시작하지는 못한다 |
| `ref_m3` | `kwref_arm_m3` | `cortex-m3` | 2 | 모든 예제. ROM과 BL1이 같은 칩에 있어서 부팅 사슬 전체를 시험하는 보드 ([boot.md](boot.md#사슬-전체의-시험)) |
| `ref_m3_n` | `kwref_arm_m3` | `cortex-m3` | 2 | 파생 예: eMMC가 없고 부팅 슬롯이 SPI 플래시에 있다. 이것도 사슬로 시험한다 |
| `ref_m3_r2` | `kwref_arm_r1` | `cortex-m3` | 4 | 파생 예: 칩 개정판을 쓰는 보드 개정판 |
| `ref_m3_b` | `kwref_arm_b` | `cortex-m3` | 4 | 파생 예: PL080 자리에 DMA-330이 있는 칩 |
| `ref_m3_pio` | `kwref_arm_m3` | `cortex-m3` | 2 | 파생 예: SPI 플래시에 DMA를 쓰지 않는다 |
| `ref_m3_q` | `kwref_arm_m3` | `cortex-m3` | 2 | 파생 예: SPI 컨트롤러 두 종류에 플래시가 하나씩 |
| `ref_m4f` | `kwref_arm` | `cortex-m4f` (또는 `cortex-m4`) | 2 | 예제 |
| `ref_m7f` | `kwref_arm` | `cortex-m7f` (또는 `cortex-m7fd`, `cortex-m7`) | 2 | 예제 |
| `ref_rv32` | `kwref_rv32` | `rv32imc` | 2 | 실험용 보드로 실제 칩 검증 전이다. 이름을 적을 때만 빌드한다 |

`ref_*` 보드의 주소, 메모리 크기, 인터럽트 번호는 모두 **임시 값**이다. 그 이미지는 어떤 칩에서도 돌지 않는다. 그래서 구성할 때 경고가 나온다. 실제 제품을 빌드할 때는 `-DKW_ALLOW_PLACEHOLDER=OFF`를 주어 임시 보드를 거부하게 한다.

바꿀 수 있는 캐시 변수:

| 변수 | 기본값 | 뜻 |
|------|--------|-----|
| `KW_BOARD`, `KW_CPU` | `sim`, 보드의 기본값 | 트리를 만든 뒤에는 못 바꾼다 |
| `KW_CROSS_COMPILE` | 툴체인마다 다름 | 도구 이름의 접두어. `PATH`에 없으면 디렉터리까지. 못 바꾼다 |
| `KW_EXTRA_ROOTS` | 없음 | 이 트리 밖의 칩과 보드가 있는 절대 경로 |
| `KW_PYTHON` | `python3` | 도구를 돌릴 Python |
| `KW_ALLOW_PLACEHOLDER` | `ON` | `OFF`면 임시 보드를 거부 |
| `KW_CFG_<X>`, `<이미지>_KW_CFG_<X>` | 없음 | 설정 옵션 |
| `CMAKE_C_FLAGS` | 없음 | C와 어셈블리에 더할 플래그. 옵션(`KW_CFG_`)은 안 된다 |
| `KW_CROSS_BOARD` | `ref_m3` | 호스트 트리: `arm`, `modules`, `test-modules-unicorn`, `export-report`의 보드 |
| `KW_TEST_LOCK` | 없음 | 호스트 시험에 공통으로 쓰는 잠금 파일. CMake에서 지정하지 않으면 실행 시 같은 이름의 환경 변수로 절대 경로를 줄 수 있다. 모든 터미널에서 같은 파일을 지정한다. |

## kw 명령

`scripts/kw`는 이 문서의 명령들을 대신 쳐 주는 얇은 앞단이다. `cmake`, `ctest`, `kwbuild.py` 같은 명령줄을 만들어 `kw: $ <명령>`으로 보여 주고 실행한다. 나온 줄을 그대로 붙여 넣어도 같은 일을 한다. `-n`은 보여 주기만 한다.

```sh
python3 scripts/kw doctor                   # 이 컴퓨터에 있는 도구, 빌드할 수 있는 보드
python3 scripts/kw list boards --tree       # 보드와 파생 보드
python3 scripts/kw build ref_m3 -t smp_demo
python3 scripts/kw show board ref_m3_s      # 모든 설정과 사실, 그리고 그 값을 적은 파일
python3 scripts/kw diff board ref_m3_s ref_m3
python3 scripts/kw affected soc/kwref_arm/kw_soc.h
python3 scripts/kw test -R '^crc[.]'        # 고른 테스트만 빌드하고 실행
```

모든 명령과 인자는 [COMMANDS.md](COMMANDS.md)에 있다. 하는 일로 찾으려면 [포팅 안내서](porting/GUIDE.md)와 [운영 안내서](ops/OPERATING.md)를 본다. 이 문서는 명령 표에서 만든다(`kw doc`). 명령 표에는 있지만 아직 이 트리에 없는 기능은 그렇다고 알리고 종료 상태 2로 끝난다.

`run`, `flash`, `debug`, `console`은 보드의 `board.cmake`가 정한 명령을 실행한다. 정하지 않은 보드에서는 종료 상태 2로 끝난다. 이 트리에는 실제 프로브의 값이 없다. 파생 보드는 값마다 물려받고, 빈 값 `""`으로 지운다.

```cmake
set(KW_RUNNER_FLASH   "<프로그램과 인자> {img}")
set(KW_RUNNER_DEBUG   "<프로그램과 인자> {elf}")
set(KW_RUNNER_CONSOLE "<프로그램과 인자> {port} {baud}")
set(KW_RUNNER_RUN     kwemu)        # 하나뿐인 내장 값: 시뮬레이터 scripts/kwemu
```

`kwemu`는 `python3 scripts/kwemu ELF --dt JSON`을 실행한다. 칩의 콘솔이 표준 입력과 표준 출력이고, 종료 상태는 펌웨어가 쓴 코드다. 124는 `--steps`의 한계, 125는 프로그램의 오류다. 콘솔에 셸이나 로그가 필요한 이미지는 `DT_OVERLAYS`에 `soc/emu_m0/console.overlay.dts`를 준다. 이 오버레이가 없으면 `emu_*` 보드에는 `KW_DT_CONSOLE`이 없다.

쓸 수 있는 자리 표시: `{elf} {bin} {img} {map} {dt} {image} {board} {build} {root} {port} {baud} {python}`. 다른 이름은 오류다. 셸처럼 낱말로 나누지만 셸을 거치지 않는다. 따옴표 안에 문자열 하나로 적고 `${...}`는 쓰지 않는다.

## 타깃

호스트 트리 (`KW_BOARD=sim`):

| 타깃 | 하는 일 |
|------|---------|
| `all` | 호스트 테스트 실행 파일 |
| `check` | 호스트 테스트를 빌드하고 하나씩 실행 |
| `check-backends` | 같은 호스트 테스트를 다른 락 방식으로 실행: 한 코어(UP), 소프트웨어 락, 락 IP |
| `check-tools` | Python 도구, 소스 규칙, 테스트 목록, 빌드 시스템의 테스트 |
| `check-emu` | 시뮬레이터의 자체 테스트, 드라이버 코어 시험(`emu.drv_core`), 모듈 호출 시험(`emu.module_calls`), 모듈 로더 시험(`module.emu_m0`, `module.emu_m3`), 문자열 서식 시험(`emu.fmt`, `emu.print`), 숫자 변환과 프로그램 힙 시험(`emu.libc`), 그다음 `emu_m3`, `emu_m0`과 파생 보드의 `check-emu` |
| `check-qemu` | `qemu_m3`, `qemu_m4f`, `qemu_m7f`, `netduino2`, `qemu_m3_c16`의 `check-qemu`. 16코어 보드는 [전용 QEMU](qemu-smp.md)를 자동 빌드한다 |
| `arm`, `modules` | `KW_CROSS_BOARD`의 이미지 전체와 크기 표, 예제 모듈 |
| `test-modules` | `emu_m3`, `emu_m0`과 파생 보드에서 `modhost`와 예제 모듈을 시뮬레이터로 실행 |
| `test-modules-unicorn` | 예제 모듈을 다른 Cortex-M3 에뮬레이터에서 실행. Python 패키지 `unicorn` 필요 |
| `export-report` | `KW_CROSS_BOARD`의 `EXPORTS`가 있는 이미지마다 내보내는 이름과 바이트 |
| `boards` | `sim`과, `board.cmake`에 `KW_BOARD_NOT_IN_ALL`이 있는 보드를 뺀 모든 보드. 하나가 실패해도 끝까지 간다 |
| `size-report` | 모든 보드를 빌드하고 크기 표 출력 |
| `check-all` | 모든 CTest 테스트, `check-emu`, `test-modules`, QEMU가 있으면 `check-qemu`, 모든 보드, 크기 표. `doc/SIZES.md`나 `doc/generated/exports.md`가 잰 값과 5 % 넘게 다르거나 이미지나 이름이 다르면 실패한다. 한 시간이 넘게 걸린다. 처음 실패에서 멈춘다 |
| `path-report` | 자주 쓰는 호출의 비용 표: 사이클, 인터럽트를 막는 시간, 바이트, 함수 포인터 호출, 락, 장치 상태 읽기. `tests/emu/paths/budgets.tsv`에 줄이 있는 보드마다 하나 |
| `doc-options`, `doc-sizes`, `doc-paths` | `doc/OPTIONS.md`를, `doc/SIZES.md`와 `doc/generated/exports.md`(모듈이 부를 수 있는 이름과 바이트, `modhost`), `doc/generated/drivers.md`(드라이버 소스마다의 바이트)를, `doc/generated/paths.md`를 다시 만든다. `doc/COMMANDS.md`는 `kw doc`이 만든다 |

보드 트리:

| 타깃 | 하는 일 |
|------|---------|
| `all` | 이미지(검사 포함), 모듈, 컴파일만 하는 설정 묶음(`chk_*`) |
| `<이미지>` | 이미지 하나와 그 검사 |
| `size-report` | 이 보드의 이미지와 모듈의 크기 표와, `EXPORTS`가 있는 이미지의 내보내기 표 |
| `export-report` | `EXPORTS`가 있는 이미지마다 내보내는 이름과 바이트. 모듈만을 위해 남은 코드의 크기는 빈 표로 한 번 더 링크해서 잰다 |
| `<이미지>.sdk` | 모듈을 만드는 데 필요한 모든 것 (`EXPORTS`가 있는 이미지) |
| `modules` | 모듈을 모두 빌드 |
| `test-modules` | `emu_m3`, `emu_m0`과 파생 보드에만 있다. `modhost`와 예제 모듈을 시뮬레이터에서 실행 |
| `test-modules-unicorn` | Cortex-M3 보드에만 있다 |
| `check-emu` | `emu_m3`, `emu_m0`과 파생 보드에만 있다. 시험 펌웨어를 시뮬레이터에서 실행 |
| `check-qemu`, `check-qemu-quick` | `qemu_*` 보드에만 있다. 시험 펌웨어를 QEMU에서 실행. 뒤의 것은 종류마다 하나씩 |

`boards`의 결과는 보드마다 한 줄이다.

| 상태 | 뜻 |
|------|-----|
| `PASS` | 빌드와 모든 검사 통과 |
| `FAIL` | 실패. 첫 오류가 옆에 나오고 전체 로그는 그 트리의 `kwbuild.log`에 있다 |
| `NOT BUILT` | 툴체인이 없다 |
| `FRONT END ONLY` | RISC-V GCC가 없어 clang으로 C 파일의 문법만 검사했다. 어셈블리 파일은 보지 않는다 (해석기로 돌려 보는 테스트는 `emu.riscv`) |
| `SKIPPED` | 앞 보드가 실패했고 `--keep-going`이 없다 |

## 테스트 골라 돌리기

```sh
cmake --preset host-make
cmake --build build/host-make
ctest --test-dir build/host-make -L '^area-ipc$'
ctest --test-dir build/host-make -R '^sched\.c04$'
ctest --test-dir build/host-make -L '^cores-01$' -LE '^tickless$'
```

테스트 이름은 `<영역>.<변형>`이다. 영역은 `kernel ipc sched fs fw module shell heap trig diag update_nor` 같은 이름이고, 드라이버의 것은 `drivers_<이름>`이나 `drv_<이름>`, 결함을 심은 것은 `..._control`이다. 변형은 코어 수 `c01 c02 c03 c04 c16`이고, 틱리스이면 `t`가(`c04t`), 락 방식을 바꾼 것이면 `-up`, `-swlock`, `-synclock`이 붙는다. 레이블은 `area-<영역>`, `cores-<두 자리>`, `tickless`, `backend-<락 방식>`이다. 영역의 전체 목록은 `ctest --test-dir build/host-make --print-labels`가 보여 준다. 도구와 디바이스트리(`dt.*`) 테스트는 레이블 `tool`, 시뮬레이터 자체 테스트는 `emu-self`, 시뮬레이터에서 도는 시험 펌웨어는 `emu`, QEMU에서 도는 것은 `qemu`다. `ctest`는 빌드하지 않으므로 먼저 빌드한다.

호스트 테스트는 시간에 민감해서 `ctest -j`를 주어도 사용자마다 한 번에 하나만 돈다. 다른 빌드 트리에서 도는 테스트와도 서로 기다린다. 시간 한도는 150초이고 CPU를 쓴 시간만 센다. 멈춰 있던 시간을 뺀 전체 시간의 한도는 그 네 배다(`scripts/kwtest.py`).

컴파일러의 검사 기능을 켠 트리도 만들 수 있다.

```sh
cmake -S . -B build/host-ubsan "-DCMAKE_C_FLAGS=-fsanitize=undefined -fno-sanitize-recover=undefined"
cmake --build build/host-ubsan --target t_ipc_c02
ctest --test-dir build/host-ubsan -R '^ipc\.c02$'
```

보드 트리의 시험 펌웨어는 다음과 같이 돌린다.

```sh
cmake --preset emu_m3-make
cmake --build build/emu_m3-make --target check-emu
```

`emu.layout`과 `emu.layout_lto`는 같은 프로그램을 LTO 없이, 그리고 LTO로 링크해서, 링커 스크립트와 시작 규약이 약속한 것(`.data` 복사, `.bss` 지움, 스택 위치, 빈 메모리의 처음과 끝, 건드리면 안 되는 메모리)을 프로그램 안에서 확인한다. 밖에서는 다른 코어가 스택도 `VTOR`도 건드리지 않고 기다리는지 본다.

`emu.kern_*`는 커널 전체를 기계어로 돌린다 (`tests/target/kernel/`, 실행 스크립트는 `tests/emu/kernel/`). 펌웨어 앞에서 도는 코드는 작은 대역 `stub.S`가 맡는다. 부트 규약대로 다른 코어를 붙잡아 두고, 정보 블록을 쓰고, 예외를 넘겨 준다. 로더가 아니며 아무것도 읽어 오지 않는다. 0번지에 프로그램이 없는 실행에서는 `scripts/kwemu/bootstub.py`가 정보 블록을 써 준다 (`start=direct`). 블록이 없으면 펌웨어는 한 코어로만 돈다. `emu.smp_demo`는 예제를 리셋부터 돌린다. 하나만 돌리려면 다음과 같이 한다.

```sh
ctest --test-dir build/emu_m3-make -R '^emu\.kern_app_2_SWLOCK_lockstep$' -V
```

드라이버도 진짜 커널 위의 기계어로 돈다. `emu.drv_*`(`tests/target/drv/`)는 클록, UART, SPI, NOR 플래시, 타이머, 워치독, PL080을 두 스레드로 쓰는 펌웨어이고, `emu.two_users_*`는 예제 `samples/two_users`다. 장치는 `tests/models/`의 C 모델이다. 실행 스크립트 `run_drv.py`가 UART의 상대가 되고, 끝난 뒤 칩에 남은 데이터, 클록 게이트, 워치독, 처리기와 스레드의 스택을 확인한다. eMMC와 I2C 타깃은 `emu.emmc_*`, `emu.i2ct_*`에 따로 있다. `emu.classes`(`tests/target/classes/`)는 모든 클래스의 장치가 있는 펌웨어를 만들어, 내보내는 줄이 모두 표에 들어갔는지, 드라이버 모델을 끈 펌웨어에 드라이버가 남지 않는지 본다.

보드마다 도는 시험이 다르다.

| 보드 | 시험 |
|------|------|
| `emu_m3`, `emu_m0` | 1~4코어의 커널 전체를 락 방식마다, 코어 시작, 락 포화, 인터럽트 동기화, 모듈 메모리 정리. `emu_m3`에서는 `LDREX`/`STREX`(`NATIVE`), `BASEPRI`로 막는 커널, MPU 스택 가드도 |
| `emu_m3_s`, `emu_m0_s` | 한 코어의 커널. `emu_m3_s`에서는 `tests/target/qemu/`의 ARMv7-M 시험(폴트 종류마다의 기록, 막는 범위, 우선순위, 한 코어의 `LDREX`/`STREX`)도 (`tests/target/kernel/v7m.cmake`) |
| `emu_m3_c16` | 예제 `smp_demo`: 16개 코어가 모두 스레드를 돌리는지(`emu.smp_demo_16_*`). 16개 코어의 로그(`emu.log`). 한 코어용 펌웨어는 나머지 15개 코어가 스텁에서 기다리는 칩에서 돈다 |
| `emu_m0p` | `VTOR`, MPU 스택 가드 |

버스에 전역 배타 모니터가 있을 때만 `NATIVE`를 쓸 수 있으므로, 실행 스크립트는 그 이미지에만 모니터를 붙인다. 다른 이미지는 모니터 없이 통과해야 한다.

### 16코어로 돌려 보기

보드 `emu_m3_c16`은 `emu_m3`에서 코어 수만 16으로 바꾼 파생 보드다. RAM은 64 KB 그대로다.

```sh
python3 scripts/kw build emu_m3_c16 -t smp_demo -t kern_stub
ctest --test-dir build/emu_m3_c16 -R '^emu\.smp_demo_16' -V
```

시험 `emu.smp_demo_16_lockstep`과 `emu.smp_demo_16_cycles`는 예제를 800만 스텝 돌린 뒤 변수를 읽는다. `work_done[0]`부터 `work_done[15]`까지, 곧 코어마다 스레드가 일을 마친 횟수가 모두 0이 아니어야 하고, 센서의 샘플이 로거에 도달하고 폴트가 없어야 한다. 하나에 약 30초 걸린다. `smp_demo`는 콘솔이 없는 보드에서는 아무것도 출력하지 않으므로 결과는 변수로 본다.

콘솔이 있는 16코어 펌웨어로는 적합성 이미지가 있다. `smp.online`, `smp.run`, `smp.ipi`가 몇 분 안에 차례로 나온다. 모든 코어가 락 하나로 1만 번씩 더하는 `smp.mutex`는 시뮬레이터에서 한 시간쯤 걸려서, 이 보드의 `check-emu`에는 `emu.port`가 없다. 끝까지 돌린 결과는 [STATUS.md](porting/STATUS.md)에 있다(모든 항목 통과, 수준 4). 끝내기는 Ctrl-C다.

```sh
python3 scripts/kw build emu_m3_c16 -t port_conf
python3 scripts/kw run emu_m3_c16 port_conf -- --schedule cycles
```

## 설정

옵션은 모두 `include/kw/kw_config.h`에 선언한다. 이름, 범위, 기본값, 설명은 [OPTIONS.md](OPTIONS.md)에 있다. 이미지마다 설정이 따로 있고, 소스는 이미지마다 그 설정으로 다시 컴파일한다. 값은 아래로 갈수록 우선한다.

1. `kw_config.h`의 기본값
2. 칩: `soc/<칩>/soc.cmake`의 `KW_SOC_CONFIG` (바탕 칩이 먼저)
3. 보드: `boards/<보드>/board.cmake`의 `KW_BOARD_CONFIG` (바탕 보드가 먼저)
4. 이미지: `kw_add_image(... CONFIG ...)`
5. 명령줄: `-DKW_CFG_X=v`
6. 명령줄, 이미지 하나: `-D<이미지>_KW_CFG_X=v`

고정값(pin)은 이 위에 있다. 이미지의 구조가 정하는 값이다. 예를 들어 `modhost`는 항상 한 코어다. 5번이 고정값과 다르면 알림을 한 줄 내고 그 이미지에는 적용하지 않는다. 4번과 6번이 고정값과 다르면 오류다.

```sh
cmake -S . -B build/try -DKW_BOARD=ref_m3 -DKW_CFG_LOCK_STATS=1 -Dsmp_demo_KW_CFG_NUM_CORES=2
cmake --build build/try --target smp_demo
grep KW_CFG_ build/try/images/smp_demo/kw_autoconf.h
cmake build/try -UKW_CFG_LOCK_STATS -Dsmp_demo_KW_CFG_NUM_CORES=
```

셋째 명령은 기본값과 다른 옵션을, 정한 파일과 함께 보여 준다. 마지막 명령은 옵션을 되돌린다. `-U`로 지우거나 빈 값을 준다. `cmake -LH build/try`는 모든 옵션을 설명과 함께 보여 준다.

데이터 RAM이 64 KB인 칩은 기본값이 아니라 `KW_PROFILE_SMALL`(`cmake/profile/small.cmake`)에서 시작한다. 모든 기준 보드가 그렇게 한다. 기본값은 16코어용이라 커널만으로 RAM의 절반을 쓴다.

제품에 넣어 내보낸 뒤 살펴보고 고치는 데 쓰는 옵션(이미지 신원, 로그, 충돌 기록, 복구, 진단 명령, 검사하며 받는 전송)은 `KW_PROFILE_FIELD`(`cmake/profile/field.cmake`)에 모여 있다. 모두 기본으로 꺼져 있고, 이 묶음을 쓰는 보드는 아직 없다. 보드가 `KW_BOARD_CONFIG`에 `${KW_PROFILE_FIELD}`를 더하면 켜진다. 그 보드의 이미지에는 `KW_CFG_SHELL=1`도 있어야 한다.

코드에서 옵션을 볼 때는 항상 `#if KW_CFG_X`로 쓴다. `#ifdef KW_CFG_X`와 다른 헤더에서의 선언은 `check-tools`가 찾아낸다.

## 결과 파일과 검사

`build/<트리>/images/<이미지>/`:

| 파일 | 내용 |
|------|------|
| `<이미지>.elf`, `.map` | 링크 결과 |
| `<이미지>.bin` | 코드 RAM에 올라갈 바이트 그대로. **세 검사를 모두 통과해야 생긴다** |
| `<이미지>.img` | 저장 장치에 쓸 파일: `.bin`의 내용 앞에 헤더가 있다. 아래 [부팅용 이미지 파일](#부팅용-이미지-파일) |
| `size.json` | 크기 검사 결과 (`kwsize.py`) |
| `lint.txt` | 명령어 검사 결과 (`kwlint.py`) |
| `map.ok` | 링커가 버린 섹션과, 드라이버가 저장 장치 앞의 마지막 검사를 묻는지의 검사 결과 (`kwcheck.py`, [소스 검사](drivers.md#소스-검사)) |
| `heap.json`, `kw_heap_pieces.c` | `KW_CFG_SYS_HEAP=1`일 때: 모든 RAM의 바이트마다 쓰는 곳(`kwheap.py`, 링크할 때마다 출력도 한다), 힙이 되는 조각의 표. [heap.md](heap.md) |
| `kw_autoconf.h` | 이미지의 설정. 값마다 정한 파일이 적혀 있다 |
| `exports.json`, `kw_exports.c`, `sdk/` | `EXPORTS`가 있을 때: 내보낼 수 있는 모든 이름, 링크되는 표, 모듈 SDK |
| `cflags.txt` | 컴파일 플래그 전체 |
| `image.ld` | 이 이미지의 링커 스크립트 (`arch/common/image.ld.in`에서 만든다) |

이 파일들에는 빌드한 컴퓨터의 경로가 남지 않는다(`cflags.txt`, `sources.txt`, `.map`처럼 빌드 자체가 쓰는 파일은 다르다). 디버그 정보, `kw_autoconf.h`, `size.json`에서 이 트리의 파일은 트리에서 시작하는 경로로, 트리 밖 애플리케이션의 파일은 `app/...`으로, `KW_EXTRA_ROOTS`의 n번째 디렉터리의 파일은 `extra<n>/...`으로 나온다. 그래서 다른 디렉터리에서 빌드해도 같은 파일이 나온다.

`KW_CFG_IMAGE_INFO=1`이면 링커가 완성된 이미지로 계산한 빌드 ID가 이미지에 들어간다. 그 앞에는 버전, 커밋, 칩, 보드를 적은 28바이트 블록이 있다(`kw/ident.h`, 컴포넌트 `diag`가 있어야 한다). `python3 scripts/kw version <파일>`이 둘을 보여 준다. 빌드할 때마다 소스의 커밋을 찾아 `build/<트리>/gen/source/kw_build_info.h`에 적는다. 커밋이 그대로면 다시 컴파일하지 않는다. 저장소가 없는 사본에서는 환경 변수 `KW_SOURCE_ID`(16진수 8자리 이상)와 `KW_SOURCE_FLAGS`로 준다.

`KW_CFG_CRASH_RECORD=1`이면 데이터 RAM의 끝이 달라진다. 충돌 기록(`KW_CFG_CRASH_SIZE`)과, 시작할 때마다 앞 단계가 덮어쓰는 마지막 4096바이트가 남는 메모리에서 빠진다. 뒤의 4096바이트는 두 번째 남는 메모리(`__kw_data_top_start`, `kw/linker.h`)이고, 애플리케이션이 직접 써야 쓰인다. 기록은 컴포넌트 `diag`가 쓰고 읽는다(`kw/crash.h`, `subsys/diag/kw_crash.c`).

| 검사 | 막는 것 |
|------|---------|
| 크기 | 한도나 메모리 영역을 넘는 이미지 |
| 명령어 | CPU에 없는 명령어, 특수 레지스터, 시스템 레지스터 주소. 벡터 표에서 자기 핸들러를 가리키지 않는 자리(인터럽트 선과 IPI 선까지). 정의가 없는 weak 심볼. `KW_CFG_FPU=0`인 이미지의 FPU 명령어 |
| 버린 섹션 | 철자가 틀린 `.kw_*` 섹션, 링커가 버린 `KW_USED` 객체 |

모듈(`kw_add_module()`)도 크기 한도(`module:` 줄)와 명령어를 검사한다. 결과는 타깃을 선언한 디렉터리의 `<이름>.kwm`이고, 크기는 `images/<펌웨어>/modules/<이름>.size.json`에 남아 크기 표에 함께 나온다.

## 부팅용 이미지 파일

`<이미지>.img`는 ROM이나 BL1이 읽어서 시작하고, 업데이트가 저장 장치에 쓰는 파일이다. 헤더에 버전, CPU 종류, 올라갈 주소, 돌아도 되는 칩과 보드, CRC가 들어 있다. `scripts/kwimg.py`가 만들고 검사한다. 이 스크립트는 펌웨어 이미지만 다룬다. CRC는 깨진 파일만 찾아낸다. 누가 만들었는지는 확인하지 않는다.

```sh
python3 scripts/kwimg.py info build/ref_m3-make/images/smp_demo/smp_demo.img
python3 scripts/kwimg.py verify build/ref_m3-make/images/smp_demo/smp_demo.img --chip 0x4B03 --board 0x0011 --rom 4
```

`info`는 헤더를 보여 준다. `verify`는 그 칩과 보드의 로더가 이 파일을 시작할지 알려 준다. 시작하지 않으면 거부 코드와 이유가 나오고 종료 상태가 1이다. 옵션을 주지 않아 확인하지 못한 항목은 `not checked`로 나온다.

| 헤더에 들어가는 값 | 적는 곳 |
|--------------------|---------|
| 버전 | `KW_CFG_BOOT_VERSION`. 0이면 `.img`를 만들지 않는다. 이 트리의 보드는 모두 1이다. 배포할 때 `-DKW_CFG_BOOT_VERSION=<번호>`로 주고, 새 배포일수록 크게 한다 |
| 칩 번호 | `soc.cmake`의 `KW_BOARD_BOOT_CHIP_ID` |
| 보드 번호 | `board.cmake`의 `KW_BOARD_BOOT_BOARD_ID`. 0이면 그 칩의 모든 보드 |
| 함께 돌 수 있는 다른 보드 | `board.cmake`의 `KW_BOARD_BOOT_ALSO`. `<칩>:<보드>`의 목록, 모두 합쳐 여덟 개까지. 칩 번호는 모두 이 칩의 것이어야 한다. 이미지는 칩 하나의 메모리 맵과 코어 수에 맞춰 링크되므로, 다른 칩에는 그 칩의 이미지를 따로 만든다 |
| 필요한 BL1과 ROM의 버전, 되돌리기 방지 단계 | `KW_CFG_BOOT_MIN_BL1`, `KW_CFG_BOOT_MIN_ROM`, `KW_CFG_BOOT_ROLLBACK_LEVEL` |

같은 번호를 C 코드도 쓴다. 칩과 보드의 번호가 모두 있으면 `kw_autoconf.h`에 `KW_BOOT_CHIP_ID`, `KW_BOOT_BOARD_ID`와 `KW_BOOT_CPU_ACCEPT`가 나온다. 마지막 것은 이 칩이 실행하는 CPU 종류의 비트 묶음이다 (비트 k가 `kw/cpu_kind.h`의 종류 k). 빌드한 종류 말고도 실행할 수 있으면 `soc.cmake`에 이름으로 적는다: `set(KW_BOARD_BOOT_CPU_ACCEPT cortex-m4 cortex-m4f)`.

지금 있는 칩과 보드의 번호는 모두 임시 값이다. 서명 방식은 아직 정하지 않았고 자리만 있다. 같은 인자로 두 번 부른다. 첫 번째는 서명할 바이트를 파일로 쓰고, 두 번째는 서명 블록을 넣는다. 블록은 방식 번호 2바이트(0은 안 된다), 데이터 길이 2바이트, 데이터 순서다.

```sh
FW=build/ref_m3-make/images/smp_demo/smp_demo.elf
ARGS="--version 2 --cpu cortex-m3 --id 0x4B03:0x0011 --code-ram 0x10000000:0x20000 --loader-size 0x4000"
python3 scripts/kwimg.py pack $FW -o build/signed.img $ARGS --sig-size 68 --to-sign build/to-sign.bin
python3 -c "import sys; sys.stdout.buffer.write(b'\x01\x80\x40\x00' + bytes(64))" > build/sig.bin
python3 scripts/kwimg.py pack $FW -o build/signed.img $ARGS --sig build/sig.bin
```

셋째 줄은 서명 도구 자리에 있는 예다. 0만 64바이트 쓴다. zsh에서는 `$ARGS` 대신 `${=ARGS}`로 적는다.

돌고 있는 펌웨어에 콘솔로 설치하는 `kwimg.py send`와 업데이트 전체는 [boot.md](boot.md)에 있다.

`kwimg.py medium`은 공장에서 쓸 파일을 만든다. 펌웨어 슬롯 3과 4만 담고, 파일마다 쓸 주소를 출력한다.

```sh
python3 scripts/kwimg.py medium --layout 3 -o build/nor.bin --slot 3=build/ref_m3-make/images/smp_demo/smp_demo.img
```

## 배포 묶음 만들기

`kw release`는 커밋 하나의 소스로 이미지를 만들고, 제품에 넣을 파일과 설명을 한 디렉터리에 모은다. 작업 디렉터리의 파일이 아니라
커밋에 있는 파일을 임시 디렉터리 두 곳에 꺼내 각각 빌드하고, 결과가 바이트까지 같은지 비교한다. 다르면 다른 파일과 위치를 알리고 끝난다.

```sh
python3 scripts/kw release emu_m0 --image smp_demo --image-version 1 --allow-placeholder --skip-tests
```

결과는 `build/release/<보드>-v<이미지 버전>-kw<kw-rtos 버전>/`에 생기고, `-o`로 다른 곳을 줄 수 있다. 이미 있는 디렉터리에는 쓰지 않는다.

| 파일 | 내용 |
|---|---|
| `manifest.json` | 소스의 커밋, 도구 버전, 이미지마다 버전, 빌드 id, 실행할 수 있는 칩과 보드, 크기, 모든 파일의 SHA-256 |
| `SHA256SUMS` | 같은 해시. `sha256sum -c SHA256SUMS`(macOS는 `shasum -a 256 -c SHA256SUMS`)로 확인한다 |
| `SIZES.md`, `NOTES.md` | 크기 표와 바뀐 점. `NOTES.md`는 `--notes`로 준 파일이나 마지막 태그 `kw-rtos-*` 뒤의 커밋 제목이다 |
| `<보드>/<이미지>.img` `.bin` `.elf` `.map` | 이미지. `.elf`는 현장에서 온 기록을 해석할 때 필요하니 꼭 보관한다 |
| `<보드>/<이미지>.autoconf.h` `.devicetree.json` | 그 이미지에 적용된 설정과 장치 |
| `<보드>/<이미지>-sdk.tar.gz`, `<보드>/modules/*.kwm` | 모듈을 받는 이미지의 모듈 SDK, 그리고 `--image`로 이름을 준 모듈 |

- 커밋하지 않은 변경이 있으면 거절한다. `--allow-dirty`를 주면 git이 추적하는 파일을 지금 상태로 넣고, 이미지와 디렉터리 이름에 표시한다.
- 배포할 이미지에는 버전과 커밋을 담은 식별 블록(64바이트)이 들어간다. `COMPONENTS`를 직접 적은 이미지는 목록에 `diag`가 있어야 한다.
- 숫자가 임시인 보드(`kw,placeholder`)는 `--allow-placeholder`를 주어야 한다.
- `--skip-tests`가 없으면 호스트 테스트(`check`)도 돌린다. 하나라도 실패하면 묶음을 만들지 않는다.
- `--family ref_m3`은 그 보드와 거기서 파생한 모든 보드를 한 묶음에 넣는다. 내용이 같은 파일은 한 번만 저장한다.
- `--app`으로 트리 밖의 애플리케이션을 줄 때는 `--image`를 빼도 된다. 그러면 애플리케이션의 이미지와 모듈을 모두 넣는다. 애플리케이션도 git 저장소에 커밋되어 있어야 한다.
- 서명은 하지 않는다. `--sign-cmd '프로그램 {signed} {sig}' --sig-size N`을 주면 이미지마다 그 프로그램을 부른다. `{signed}`는 서명할 바이트(헤더의
  앞 124바이트와 페이로드)가 든 파일이고, 프로그램은 서명 블록 N바이트를 `{sig}`에 쓴다. 블록은 방식 번호(2바이트, 0이 아님), 데이터 길이(2바이트), 데이터 순서다.

저장소 루트의 `.github/workflows/kw-rtos.yml`은 RTOS 관련 PR과 `main` 변경에 대해 Ubuntu에서 16코어 펌웨어와 전용 QEMU를 빌드한다. 보드 설정, 패킷 깨우기, 스케줄링, 셸, VSYNC와 크기 한도를 검사한다. QEMU 시험에는 의도적으로 예전 결함을 다시 넣어 검출 여부를 확인하는 대조군도 포함된다.

`kw-rtos`에서 같은 검사를 실행하려면 다음 두 명령을 쓴다. 크기 비교표와 시험 기록은 각각 `build/headroom.md`와 `build/qemu16.log`에 남는다.

```sh
python3 scripts/kw build qemu_m3_c16
./ci/github/qemu16.sh verify
```

## 이미지가 무엇인지 알아내기

`KW_CFG_IMAGE_INFO=1`이고 컴포넌트 `diag`가 있는 이미지는 스스로를 설명하는 64바이트를 갖는다. kw-rtos 버전, 이미지 버전, 커밋, 칩과 보드 번호, 틱 주파수, 그리고 링커가 완성된 이미지로 계산한 빌드 ID 20바이트다(`include/kw/ident.h`). ELF, `.bin`, `.img`에 같은 값이 들어 있으므로, 어떤 파일이 어느 빌드에서 나왔는지 나중에도 알 수 있다.

```sh
python3 scripts/kw version                                  # 이 트리의 kw-rtos 버전
python3 scripts/kw version build/emu_m0-make/images/diag_shell/diag_shell.elf build/emu_m0-make/images/diag_shell/diag_shell.bin
```

커밋은 빌드할 때마다 `git`에서 읽는다. 커밋하지 않은 변경이 있으면 `with changes`가 붙는다. 저장소가 없는 소스는 환경 변수 `KW_SOURCE_ID`(16진수 8자리 이상)와 `KW_SOURCE_FLAGS`(1: 변경 있음)로 알려 준다. 신원이 없는 파일이면 종료 상태가 1이다.

## 돌아가는 장치의 상태 보기

`KW_CFG_DIAG_SHELL=1`이면 셸에 명령 `status`가 생긴다. 코어, 스레드, 장치, 감시 대상, 메모리, 카운터의 값을 날것으로 내보내고, 표와 이름과 부하는 PC에서 만든다. 빌드 ID가 맞는 ELF가 있으면 장치와 카운터가 이름으로 나온다. `--emu`는 돌리는 이미지의 ELF를 알아서 쓴다.

```sh
python3 scripts/kw status --emu emu_m0:diag_shell           # 시뮬레이터
python3 scripts/kw status --emu emu_m0:diag_shell --json    # 프로그램용
```

실제 보드는 `--port 장치`로 연결하고 `--elf 파일`로 이름을 준다. `--watch 2`는 2초마다 다시 묻고, 두 표본의 차이로 코어와 스레드의 부하를 계산한다.

드라이버나 응용이 사건을 셀 때는 `KW_CFG_COUNTERS=1`과 `KW_COUNTER(이름)`, `KW_COUNT(이름)`을 쓴다(`include/kw/counters.h`). 하나에 RAM 4바이트이고 등록할 필요가 없다. `KW_CFG_MEM_STATS=1`이면 시스템 힙과 모듈 메모리가 가장 적게 남았던 크기도 나온다. 다른 힙과 큐는 `kw_diag_watch_heap()`, `kw_diag_watch_queue()`로 알려 준다(`include/kw/diag.h`).

## 로그 읽기

`KW_LOG_ERR()`, `KW_LOG_WRN()`, `KW_LOG_INF()`, `KW_LOG_DBG()`는 메시지를 RAM의 링에 넣기만 하고, 출력은 나중에 시스템 작업 큐가 한다(`include/kw/log.h`). 그래서 인터럽트 핸들러에서도 부를 수 있다. 펌웨어는 `KW_CFG_IMAGE_INFO=1`과 `KW_CFG_LOG_LEVEL=1`~`4`를 켜고, `kw_kernel_init()` 뒤에 `kw_diag_init()`을, 커널을 시작하기 전에 `kw_sys_workq_start()`를 부른다.

칩에는 문자열이 들어가지 않는다. 칩은 번호와 인자만 보내고, 문자열은 같은 빌드 ID를 가진 ELF 파일에서 찾는다. `tests/target/diag`의 이미지 `diag_log`로 해 볼 수 있다. 출력은 `Ctrl-C`를 누를 때까지 이어진다.

```sh
python3 scripts/kw build emu_m3 -t diag_log
python3 scripts/kw log --emu emu_m3:diag_log                # 시뮬레이터
python3 scripts/kw log --emu emu_m3:diag_log --history      # 링에 남은 기록부터
```

실제 보드는 `--port 장치 --elf 파일`로, 저장해 둔 콘솔은 `--file 파일 --elf 파일`로 읽는다. `--release 디렉터리`를 주면 그 아래의 ELF 파일을 모두 찾아본다. `--- 3 records lost ---`은 링이 차서 출력하기 전에 덮어쓴 기록의 수이다. 링을 키우거나(`KW_CFG_LOG_RING`) 장치의 셸에서 `log 2`처럼 단계를 낮춘다.

| 옵션 | 뜻 |
|------|-----|
| `KW_CFG_LOG_TEXT=1` | 문자열을 이미지에 넣는다. ELF 파일 없이 터미널에서 바로 읽을 수 있고, 호출마다 약 25바이트를 더 쓴다 |
| `KW_CFG_LOG_KEEP=1` | 전원이 유지된 리셋 뒤에도 앞 실행의 기록을 셸 명령 `log`로 볼 수 있다. 같은 이미지일 때만 그렇다 |
| `KW_CFG_LOG_SYNC=1` | 스레드의 로그를 그 자리에서 바로 출력한다. 포팅 초기에 쓴다 |

## 장치로 파일 보내기

`insmod`나 `put`처럼 파일을 받는 쉘 명령에 파일을 보낸다. `--` 뒤가 장치에서 돌 명령이다. 펌웨어에 `KW_CFG_XFER=1`이 있어야 한다.

```sh
python3 scripts/kw build emu_m3 -t diag_shell
python3 scripts/kw send --emu emu_m3:diag_shell include/kw/kw_err.h -- take $(wc -c < include/kw/kw_err.h)
```

장치가 블록을 하나씩 달라고 하고, 길이와 위치와 CRC가 맞을 때만 명령에 넘긴다. 바이트가 없어지거나 바뀌거나 두 번 오면 그 블록만 다시 받는다. 플래시를 지우느라 오래 말이 없어도 된다. 명령이 파일을 다 받고 성공했으면 종료 상태가 0이다. 거절했거나 크기가 다르거나 답이 끊겼으면 까닭을 보여 주고 1이다. 블록의 첫 크기는 `KW_CFG_XFER_BLOCK`이고, 쉘의 스택을 그만큼 더 쓴다. 잡음이 많으면 16바이트까지 줄인다. 규약은 `include/kw/xfer.h`와 `subsys/diag/kw_xfer.c`에 있다.

펌웨어를 설치할 때는 `kw update`를 쓴다: [부팅과 업데이트](boot.md#kw-update).

## 크기 보고서와 한도

| 열 | 뜻 |
|----|-----|
| `code`, `rodata` | 명령어와 벡터 표, 상수 |
| `data`, `bss` | 초기값 있는 변수(이미지와 RAM에 모두), 0으로 시작하는 변수 |
| `stacks`, `noinit`, `shared` | 핸들러 스택, 지우지 않는 메모리, 코어가 함께 쓰는 캐시 안 되는 메모리 |
| `load` | `.bin`의 크기 / 영역 크기 |
| `ram` | 데이터 RAM 합계 / 부트 공유 블록 뒤에 남는 크기 |
| `tightest limit` | 한도에 가장 가까운 항목 |

`size.json`에는 오브젝트별 표도 있다(LTO 이미지에는 없다). 모든 보드의 값은 [SIZES.md](SIZES.md)에 있다.

한도는 `boards/<보드>/budgets.conf`에 바이트로 적는다. 이미지 이름으로 시작하는 줄이 모든 이미지에 적용되는 `image:*` 줄보다 우선한다. 없는 이미지를 적으면 구성할 때 오류가 난다. 지금 크기에 3 %를 더한 줄은 다음 명령이 만들어 준다.

```sh
cmake --build build/ref_m3-make
python3 scripts/kwsize.py suggest build/ref_m3-make/images/smp_demo/size.json
```

옵션을 더하거나 이미지 크기가 달라지면 생성 문서를 다시 만들어 함께 커밋한다.

```sh
cmake --build build/host-make --target doc-options
cmake --build build/host-make --target doc-sizes
```

## 호출 비용과 한도

가장 자주 쓰는 호출(세마포어, 뮤텍스, 메시지 큐, 스레드 전환, 장치 호출, 인터럽트가 드라이버에 닿기까지, 그리고 클래스마다의 읽기와 쓰기)의 비용은 테스트 `emu.paths`가 지킨다. 시험 펌웨어 `tests/target/paths/`를 시뮬레이터에서 돌리며 명령어를 하나씩 따라가고, 결과를 `tests/emu/paths/budgets.tsv`와 비교한다.

| 열 | 뜻 | 비교 |
|----|----|------|
| `cycles` | 인자를 준비하는 첫 명령부터 돌아온 다음 명령까지의 사이클 | 넘으면 실패 |
| `masked` | 그 사이 인터럽트를 가장 길게 막은 사이클 | 넘으면 실패 |
| `bytes` | 지나간 함수들의 크기 | 넘으면 실패 |
| `jumps` | 함수 포인터로 건너뛴 횟수 | 다르면 실패 |
| `locks` | 락을 잡은 구간의 수. 한 코어에서는 인터럽트를 막은 구간 | 다르면 실패 |
| `reads` | 장치 상태 객체를 읽은 횟수 | 다르면 실패 |

- 클래스의 줄에는 예제 드라이버의 일이 들어 있고, 하드웨어가 걸리는 시간은 들어 있지 않다. UART의 FIFO에는 자리가 있고, SPI의 한 바이트는 CPU가 상태를 읽는 것보다 빨리 끝난다.
- 앞의 세 열은 파일 첫 줄에 적힌 컴파일러에서만 비교한다. 다른 컴파일러에서는 알리고 건너뛴다. 뒤의 세 열은 언제나 비교한다.
- 한도보다 15% 넘게 작아지면 `tighten`이라고 알린다.
- 숫자를 바꿀 때는 같은 줄의 마지막 칸에 이유를 적는다. 빈칸이면 테스트가 멈춘다. `test_paths.py ... --measured`가 새 줄을 만들어 준다 (측정값 + 2%, 적어도 4).
- 경로를 더하려면 `paths.c`에 함수와 표의 줄을, `budgets.tsv`에 보드마다 한 줄을 더한다. 모듈에서 부르는 경로는 `module.c`에 넣는다.
- 결과 표는 [generated/paths.md](generated/paths.md)이고 타깃 `doc-paths`가 다시 만든다. 줄, 열, 뒤의 세 열이 `budgets.tsv`와 다르면 `check-tools`가 실패한다.
- 테스트 `emu.thin_*`는 다른 함수를 부르기만 하는 12바이트 이하의 함수를 찾는다. 그런 함수는 헤더의 인라인 함수나 별명(`KW_EXPORT_AS`)으로 만든다. 꼭 있어야 하면 `tests/thin-allow.txt`에 이유와 함께 적는다.

## 이미지, 컴포넌트, 테스트 추가하기

새 디렉터리에 `CMakeLists.txt`를 두면 된다. `samples/`, `subsys/`, `lib/`, `tests/`, `tests/subsys/`, `tests/target/`은 바로 아래 디렉터리를 스스로 찾는다. 새 타깃 이름은 트리를 다시 구성하거나 한 번 빌드한 뒤부터 쓸 수 있다.

```cmake
# samples/hello/CMakeLists.txt
kw_add_image(hello
  COMPONENTS kernel arch arch_kernel arch_common soc board boot libc crc
  SOURCES    main.c
  CONFIG     KW_CFG_TICK_HZ=100)
```

이미지는 모두 펌웨어다. 코드 RAM의 처음부터 놓이고, 코드 RAM의 끝에 있는 로더 영역(`KW_DT_LOADER_RAM_SIZE`)까지 닿으면 링크가 실패한다. 펌웨어를 올리는 동안 로더가 거기서 돌 수 있기 때문이다. 펌웨어가 시작한 뒤에는 그 영역도 남는 메모리다. LTO는 `LTO ON`으로 켠다.

한 코어용 펌웨어는 `PIN ${KW_PINS_ONE_CORE}`를 쓴다. 어떤 보드가 그 이미지를 아직 빌드할 수 없으면 그 보드의 `KW_BOARD_SKIP_IMAGES`에 이름을 적는다.

아직 믿을 수 없는 보드는 `set(KW_BOARD_NOT_IN_ALL "<까닭>")`으로 표시한다. 그러면 `kwbuild.py --boards all`과 이를 쓰는 타깃이 까닭을 한 줄 알리고 건너뛴다. 이름을 적으면(`--boards ref_rv32`) 빌드한다. 파생 보드도 이 표시를 물려받으며, 빈 값 `""`으로 지운다.

컴포넌트는 소스 묶음의 이름이다. 정적 라이브러리는 쓰지 않는다. 링커가 아무도 부르지 않는 오브젝트를 말없이 빼기 때문이다.

```cmake
# lib/ring/CMakeLists.txt
kw_component(ring SOURCES ring.c INCLUDES include)
```

지금 있는 컴포넌트는 `kernel work fw fs littlefs module shell arch arch_kernel arch_common soc board boot libc libgcc crc fmt err print guard`다. `guard`는 저장 장치의 마지막 검사(`kw/guard.h`)이고 적지 않아도 된다: `fs`나 `storage`가 목록에 있거나 플래시, 블록, eMMC 장치가 있는 이미지에 저절로 들어간다. `shell`에는 `fmt`와 `err`가, `print`(`kw_printf()`)에는 `fmt`와 직렬 장치가 있어야 한다. `arch_common`은 원자 연산과 코어 간 락이고, 커널이 든 목록에는 늘 함께 적는다. `boot`는 시작 코드가 부르는 정보 블록 읽기이고 `crc`를 쓴다. 이미지에는 둘 다 적는다 (`KW_CFG_BOOT=0`이면 `boot`는 빠진다). `libc`, `crc`, `fmt`는 커널 없이도 링크된다. `shell`에는 `fmt`가 필요하다. `libgcc`는 모듈이 함께 쓸 컴파일러 도움 함수의 내보내기 줄이다. 인자 전체는 `cmake/component.cmake`와 `cmake/kw_image.cmake`의 머리 주석에 있다.

덧붙는 기능은 기본으로 꺼져 있다: `KW_CFG_FW`, `KW_CFG_SHELL`, `KW_CFG_FS`, `KW_CFG_MODULES`, `KW_CFG_DRIVER_MODULES`. 꺼진 기능의 컴포넌트는 목록에 적어도 컴파일하지 않는다. 쓰는 이미지가 `CONFIG`에 켠다. `shell`은 아직 `KW_CFG_MODULES=1`도 있어야 하고, 모듈로 오는 드라이버를 받으려면 `KW_CFG_DRIVER_MODULES=1`도 준다.

```cmake
kw_add_image(console COMPONENTS ... fw fs littlefs module shell fmt err SOURCES main.c
  CONFIG KW_CFG_FW=1 KW_CFG_FS=1 KW_CFG_MODULES=1 KW_CFG_SHELL=1)
```

```cmake
# tests/subsys/ring/CMakeLists.txt
kw_add_host_test(ring SOURCES test_ring.c VARIANTS c01 c04
  COMPONENTS kernel arch arch_kernel arch_common soc ring)
```

`tests/models/`와 `tests/drivers/<클래스>/`는 여러 사람이 함께 채우는 디렉터리다. 그 `CMakeLists.txt`는 고치지 않는다. 옆에 `<이름>.cmake`를 두고 거기에 `kw_add_host_test()`를 쓰면 이름 순서대로 읽힌다. 파일마다 변수가 따로라서 서로 영향을 주지 않는다. 여러 파일이 함께 쓰는 목록은 `<이름>.inc`에 두고 `include()`로 읽는다 (`cmake/subdirs.cmake`).

`VARIANTS`를 빼면 일곱 변형 모두로 돈다. `COMPONENTS`를 빼면 커널과 모든 서브시스템을 담은 공용 묶음과 링크하고, 락 방식을 바꾼 여덟 변형(`check-backends`)으로도 돈다. 새 컴포넌트는 거기에 없으므로 위처럼 적는다. 테스트 코드는 `tests/harness/kw_test.h`를 쓴다.

일부러 결함을 심은 테스트에는 `EXPECT FAIL`이나 `EXPECT TIMEOUT`을 준다. `FAIL`은 테스트가 실패한 검사를 알리고 스스로 끝나야 통과이고, `TIMEOUT`은 시간 한도에 걸려야 통과다. 충돌로 죽거나 그냥 통과하면 실패다. 결함은 `DEFINES <매크로>`로 심는다. 이 매크로는 그 실행 파일의 모든 소스에 들어간다. `NO_HARNESS`는 테스트가 `main()`을 직접 가질 때 쓴다. 두 인자 모두 `COMPONENTS`가 있어야 한다.

## 트리 밖의 애플리케이션

제품의 코드는 이 소스 트리를 고치지 않고 자기 디렉터리에 둘 수 있다. 다음은 완전한 예다. `CMakeLists.txt`는 이것이 전부다.

```sh
mkdir -p ../hello
cat > ../hello/CMakeLists.txt <<'EOF'
cmake_minimum_required(VERSION 3.21)
find_package(KwRtos REQUIRED HINTS $ENV{KW_ROOT})
project(hello LANGUAGES C ASM)
kw_add_image(hello COMPONENTS ${KW_FIRMWARE_COMPONENTS} SOURCES main.c)
EOF
cat > ../hello/main.c <<'EOF'
#include <kw/kw.h>
#include <kw/kw_arch.h>

static kw_thread_t thread;
static uint32_t stack[128];

static void run(void *arg)
{
    (void)arg;
    for (;;)
        kw_thread_sleep(KW_MS(1000));
}

int main(void);
int main(void)
{
    kw_kernel_init();
    if (kw_thread_create(&thread, "hello", run, 0, stack, sizeof(stack), 1, KW_AFFINITY_ANY) != KW_OK)
        kw_fatal_hook(2, &thread);
    (void)kw_arch_start_secondaries();
    kw_kernel_start();
    return 0;
}
EOF
KW_ROOT=$PWD cmake -S ../hello -B ../hello/build/try -DKW_BOARD=ref_m3
cmake --build ../hello/build/try
python3 scripts/kw --app ../hello build ref_m3
```

끝의 두 방법(`cmake` 두 줄, `kw` 한 줄) 중 하나만 쓰면 된다. `kw --app <디렉터리>`는 `build`, `size`, `show`, `config`, `run` 같은 명령을 그 애플리케이션에 쓴다. 결과는 모두 `../hello/build/` 아래에 생기고 이 트리에는 아무것도 쓰지 않는다. `kwbuild.py --source <디렉터리>`도 같다.

- `find_package()`는 `project()`보다 앞에 온다. 보드가 컴파일러를 정하기 때문이다. `-DKW_BOARD`는 꼭 준다. 기본 보드 `sim`은 호스트 테스트만 빌드한다.
- `kw_add_image()`, `kw_add_module()`, `kw_component()`는 트리 안에서와 같다. `KW_FIRMWARE_COMPONENTS`는 이 트리의 모든 컴포넌트다. 꺼진 기능의 컴포넌트는 아무것도 더하지 않고, 부르지 않는 함수는 링커가 뺀다.
- 애플리케이션 디렉터리에 `boards/`, `soc/`, `dts/bindings/`, `drivers/`가 있으면 그 디렉터리는 스스로 `KW_EXTRA_ROOTS`의 하나가 된다. 다른 디렉터리에 둔 것은 `-DKW_EXTRA_ROOTS=<절대 경로>`나 `kw --root <디렉터리>`로 더한다.
- `CMakeLists.txt` 옆의 `budgets.conf`는 보드의 한도보다 우선한다.
- 이 트리의 예제와 테스트는 들어가지 않는다.

모듈만 만드는 프로젝트에는 이 트리도 필요 없다. 펌웨어의 `sdk/`만 있으면 된다 (`cmake/module.cmake`의 머리 주석).

## 모듈에 함수를 내보내기

동적 모듈은 펌웨어의 함수를 이름으로 부른다. 부를 수 있는 이름은 함수 옆의 한 줄이 정한다. 줄은 코드도 데이터도 만들지 않는다. 아래의 디렉터리는 설명을 위한 이름이고 트리에는 없다. 빌드되는 예제는 `tests/doc/exports`에 있다.

```c
/* samples/host/sensor.c. 선언은 옆의 sensor.h에 있다 */
#include "sensor.h"
#include <kw/kw_export.h>

KW_EXPORT_HEADER(app, "sensor.h");      /* 선언이 있는 헤더: 묶음마다 한 번 */

int sensor_read(int channel)
{
    ...
}
KW_EXPORT(app, sensor_read);
```

첫 인자는 묶음이다. 목록과 줄의 종류는 `include/kw/kw_export.h`에 있고, 응용의 함수는 `app`이다. 줄은 함수 바로 뒤나 파일 끝의 묶음에, 함수와 같은 `#if` 안에 둔다. 헤더와 드라이버 소스에는 둘 수 없다.

이미지는 묶음을 고른다.

```cmake
# samples/host/CMakeLists.txt
kw_component(sensor SOURCES sensor.c INCLUDES .)          # INCLUDES: 내보낸 함수의 헤더를 찾는 곳
set(modules KW_CFG_MODULES=1 KW_CFG_DRIVER_MODULES=1)
kw_add_image(host COMPONENTS ... sensor SOURCES main.c CONFIG ${modules} EXPORTS ALL)    # 아직 모르는 모듈도 받는다
kw_add_image(product COMPONENTS ... sensor SOURCES main.c CONFIG ${modules} EXPORTS ALL EXPORTS_FOR sensor_drv logger)

kw_add_module(sensor_drv FIRMWARE product SOURCES sensor_drv.c)
kw_add_module(logger     FIRMWARE product SOURCES logger.c KIND app STACK 1024)
```

- **내보내는 함수는 컴포넌트에 둔다.** 헤더는 컴포넌트의 `INCLUDES`에서 찾아 SDK에 함께 넣는다. `kw_add_image()`에는 헤더 디렉터리를 적는 인자가 없어서, 이미지의 `SOURCES`에 있는 파일에 `KW_EXPORT_HEADER(app, "sensor.h")`를 적으면 `sensor.h: No such file or directory`로 멈춘다.
- `ALL`은 이미지에 코드가 있는 모든 묶음이다. 64비트 나눗셈(`libgcc64`, `libgcc64s`)만은 커서 이름을 함께 적어야 한다. 묶음 이름을 나열하면 그 묶음만 싣는다.
- `EXPORTS_FOR`는 적은 모듈이 실제로 쓰는 이름만 표에 넣는다. 다른 모듈은 `KW_ENOSYM`으로 거절되고, 아무도 쓰지 않는 함수는 이미지에서 빠진다.
- 모듈은 SDK의 헤더와 컴파일러 자체 헤더(`<stdint.h>` 등)만 본다 (`-nostdinc`). 도구에 딸린 C 라이브러리의 `<stdio.h>`는 찾지 못한다. 프로그램은 `kw_printf()`를 쓴다 ([애플리케이션 안내서](applications.md)).
- `build/<트리>/images/<이미지>/sdk/`를 복사하면 이 트리 없이도 모듈을 빌드한다(`include(sdk/module.cmake)`, `kw_add_module(... SDK sdk ...)`).

모듈 파일은 이름 대신 키를 갖는다. 키는 이름, 함수의 선언, 선언이 쓰는 구조체, 그리고 묶음의 `KW_EXPORT_RULE(묶음, "const 이름...")` 줄에 적은 상수의 값으로 만든 해시다. 모듈이 쓰는 플래그와 오류 코드(`KW_EXPORT_CODES`)는 그 줄에 적어야 값이 바뀔 때 옛 모듈이 거절된다. 그래서 펌웨어를 다시 빌드해도 모듈 파일은 그대로 쓰고, 선언이나 구조체가 바뀐 함수를 쓰는 모듈만 거절된다. 출시한 펌웨어의 키를 `boards/<보드>/abi/<이미지>.keys`에 넣어 두면, 나가 있는 모듈을 깨뜨리는 변경에서 빌드가 멈춘다.

도구가 알려 주는 것:

| 메시지 | 할 일 |
|--------|-------|
| `abi-link: T` | 내보낸 함수가 받는 구조체 안에 `T`를 가리키는 포인터가 있고, 그 함수의 키에 `T`의 배치가 없다. 모듈이 `T`를 읽거나 채우면 그 줄에 `uses=T`를, 아니면 `KW_EXPORT_RULE(묶음, "nofollow T")`를 적는다 |
| `abi-blind: T` | `T`에 공용체나 비트 필드가 있어 키가 배치를 보지 못한다. 바꿀 때 `v=`를 올린다 |
| `write all const rules of a group into one file` | 한 묶음의 `const` 줄은 한 파일에 모은다. 키가 소스 순서에 달리지 않게 하기 위해서다 |

모듈을 만드는 쪽의 안내서는 [modules.md](modules.md)다: 프로그램과 드라이버, SDK, 거절된 이유 찾기, 오류 메시지. 예제는 `samples/modhost`와 `samples/modules`에 있다.

## 파생 칩과 보드

처음 만들어 보는 사람은 [포팅 안내서](porting/GUIDE.md#따라-하기-파생-보드-하나를-끝까지)를 먼저 따라 한다. 여기는 규칙을 모은 곳이다.

파생은 **차이만** 적는다. `soc.cmake`는 `KW_SOC_BASE`로, `board.cmake`는 `KW_BOARD_BASE`로 바탕을 하나 가리킨다. 없는 파일과 변수는 바탕에서 온다. 사슬은 이름 넷까지다.

| 파일 | 규칙 |
|------|------|
| `soc.cmake`, `board.cmake` | 변수마다 파생 쪽이 이긴다. `KW_SOC_CONFIG`와 `KW_BOARD_CONFIG`에는 다른 옵션만 적는다. 새 칩과 새 보드는 자기 번호(`KW_BOARD_BOOT_CHIP_ID`, `KW_BOARD_BOOT_BOARD_ID`)를 적는다. 적지 않으면 바탕의 번호가 `.img`에 들어간다. 어느 파일의 번호인지는 구성할 때 한 줄로 나온다 |
| `kw_soc.h`, 칩과 보드 디렉터리의 다른 헤더 | 파생 쪽 파일을 쓴다. 하위 디렉터리의 헤더도 같다(`<clk/clk.h>`). `#include <바탕/kw_soc.h>` 뒤에 `#undef`, `#define`으로 고친다 |
| `soc.c`, `board.c`, 그 밖의 `*.c`, `*.S` | 파일 이름마다 파생 쪽이 이긴다 |
| `budgets.conf` | 모두 읽고, 항목마다 파생 쪽이 이긴다 |
| `soc.dtsi`, `board.dts` | 파생 쪽 파일을 쓴다. 파생 파일은 `<바탕/soc.dtsi>`, `<바탕/board.dts>`를 읽고 그 뒤에 차이를 적는다. 바인딩과 드라이버도 밖에 둘 수 있다. [디바이스트리 안내서](devicetree.md#파생-칩과-보드) |

다음 실수는 바탕의 값으로 말없이 빌드되게 하므로, 구성할 때 오류로 막는다 (`scripts/kwcheck.py chain`).

- `soc.cmake`, `board.cmake`가 모르는 `KW_` 변수를 정한다. 알려진 변수는 `cmake/kw_chain.cmake`의 `KW_SOC_VARIABLES`, `KW_BOARD_VARIABLES`에 있다.
- 칩이나 보드의 소스, `.dts`, `.dtsi`가 그 디렉터리의 파일을 따옴표로 읽는다. 따옴표는 파생 쪽보다 옆에 있는 파일을 먼저 찾으므로 `<kw_soc.h>`처럼 쓴다.
- 칩과 보드에 이름이 같은 헤더가 있다.
- 파생 쪽 헤더가 바탕에 없는 `KW_SOC_*`를 `#undef` 하거나, 가장 오래된 칩이 정의하지 않은 `KW_SOC_ERRATUM_*`를 쓴다.

칩과 보드는 이 소스 트리 밖에 두어도 된다. 다음은 완전한 예다. `kwref_arm`에서 코어 수, 코드 RAM, 코어 사이 인터럽트 레지스터의 주소가 다른 칩과 그 칩을 쓰는 보드를 만든다.

```sh
mkdir -p ../my-chips/soc/mychip ../my-chips/boards/myboard
cat > ../my-chips/soc/mychip/soc.cmake <<'EOF'
set(KW_SOC_BASE kwref_arm)
set(KW_BOARD_BOOT_CHIP_ID 0x4B7E)
EOF
cat > ../my-chips/soc/mychip/soc.dtsi <<'EOF'
#include <kwref_arm/soc.dtsi>

&code_ram {
	reg = <0x10000000 0x18000>;
};

/delete-node/ &cpu3;
/delete-node/ &cpu2;
EOF
cat > ../my-chips/soc/mychip/kw_soc.h <<'EOF'
#ifndef KW_SOC_MYCHIP_H
#define KW_SOC_MYCHIP_H
#include <kwref_arm/kw_soc.h>
#undef  KW_SOC_IPI_SET_ADDR
#define KW_SOC_IPI_SET_ADDR 0x40000104
#endif
EOF
cat > ../my-chips/boards/myboard/board.cmake <<'EOF'
set(KW_BOARD_BASE   ref_m3)
set(KW_SOC          mychip)
set(KW_BOARD_CONFIG KW_CFG_NUM_CORES=2)
set(KW_BOARD_BOOT_BOARD_ID 0x0020)
EOF
echo 'image:* load=81920' > ../my-chips/boards/myboard/budgets.conf
python3 scripts/kwbuild.py --root ../my-chips --boards myboard
```

CMake로 직접 할 때는 절대 경로를 준다.

```sh
cmake -S . -B build/myboard -DKW_BOARD=myboard "-DKW_EXTRA_ROOTS=$(cd ../my-chips && pwd)"
cmake --build build/myboard --target smp_demo
```

`kwbuild.py --root <디렉터리>`는 `--boards`가 없으면 그 디렉터리의 보드까지 모두 빌드한다. 바탕이 바뀌면 파생도 다음 빌드에서 다시 만들어진다. 나중에 파생 쪽에 파일을 더하거나 지워도 마찬가지다.

칩의 알려진 결함은 `KW_SOC_ERRATUM_<이름>`으로 적는다. 가장 오래된 칩의 `kw_soc.h`에서 0으로 정의하고, 결함이 있는 개정판이 1로 바꾼다 (`soc/kwref_arm_r1`). C 코드는 `if (KW_SOC_ERRATUM_X)`로 쓴다. `kernel/`, `drivers/`, `subsys/`, `lib/`는 칩이나 보드의 이름을 쓰지 않는다. `check-tools`가 확인한다.

## 자주 보는 오류

돌아가는 장치의 문제는 [RUNBOOK.md](ops/RUNBOOK.md)에 있다.

| 메시지 | 원인과 해결 |
|--------|-------------|
| `was configured with KW_BOARD=..., which cannot change any more` | 이미 다른 보드의 트리다. 다른 빌드 디렉터리를 쓴다. `KW_CPU=...`이면 보드의 기본 CPU가 바뀐 것일 수 있다. 그 트리를 지우고 다시 만든다 (`kwbuild.py`가 만든 트리는 스스로 그렇게 한다) |
| `this tree holds ... of an earlier configure run` | `kwbuild.py`의 트리에 앞서 준 옵션이 남아 있다. 메시지의 `cmake -U...`로 지우거나 `-D`로 준다 |
| `board.cmake sets no variable KW_...` | 변수 이름이 틀렸다. 옆에 비슷한 이름이 나온다 |
| `write #include <...>: a quoted include finds ...` | 칩과 보드의 헤더는 `< >`로 읽는다 |
| `no option KW_CFG_... (did you mean ...)` | 옵션 이름이 틀렸다. 캐시에 남았으면 `cmake -U<이름>`으로 지운다 |
| `this build tree has no image or set '...'` | `-D<이미지>_KW_CFG_X`의 이미지 이름이 틀렸거나 이 보드가 그 이미지를 빌드하지 않는다 |
| `CMAKE_C_FLAGS sets a KW_CFG_ option` | 옵션은 `-DKW_CFG_X=v`로 준다 |
| `devicetree of <이미지>: 파일:줄: error: ...` | 보드의 디바이스트리가 틀렸다. [디바이스트리 안내서의 메시지 표](devicetree.md#메시지)에 하나하나 설명이 있다 |
| `/cpus describes "...", the board builds for "..."` | `board.cmake`의 CPU 종류와 `soc.dtsi`의 `/cpus`가 다르다 |
| `no board.dts in ...` | 보드나 바탕 보드에 `board.dts`가 없다 |
| `larger than the number of cpu nodes` | `KW_CFG_NUM_CORES`가 디바이스트리의 코어 수보다 크다 |
| `KW_NOT_BUILT: no arm-none-eabi-gcc` | 툴체인을 설치하거나 `KW_CROSS_COMPILE`을 준다 |
| `KW_CFG_BOOT_VERSION asks for an image file, but no file of ... sets KW_BOARD_BOOT_...` | 칩이나 보드에 번호가 없다. `soc.cmake`나 `board.cmake`에 적거나 `KW_CFG_BOOT_VERSION=0`으로 `.img`를 만들지 않는다 |
| `load is ... bytes, budget ...` | 한도를 넘었다. 옆에 한도를 적은 파일과 줄이 나온다. 줄이거나 한도를 올린다 |
| `unplaced orphan section` | `image.ld.in`에 없는 섹션 이름을 썼다 |
| `attempt to store non-zero value in section '.kw_noinit'` | `KW_NOINIT`, `KW_ARCH_SHARED_DATA` 변수에 초기값을 주었다. 아무도 그 값을 넣지 않으므로 코드에서 넣는다 |
| `vector ... is ...: not ...` | 벡터 표의 순서가 틀렸다. `interrupt line`이 있으면 IPI 선이 디바이스트리의 `ipi` 노드와 다르다 |
| `undefined weak symbol ...` | weak 함수를 부르는데 정의가 없다. 기본 정의를 만들거나 호출을 뺀다 |
| `... is marked KW_USED, but the linker threw it away` | 아무도 가리키지 않는 객체다. 가리키게 하거나 표시를 뺀다 |
| `component arch with KW_CFG_BOOT=1 needs the components boot and crc` | 이미지의 `COMPONENTS`에 둘을 적는다. 정보 블록을 남기는 ROM이 없는 칩이면 `KW_CFG_BOOT=0`으로 한다 |
| `KW_BOARD_BOOT_ALSO: ... names another chip id` | 목록에는 같은 칩의 다른 보드만 적는다. 다른 칩에는 이미지를 따로 만든다 |
| `KW_BOARD_BOOT_CPU_ACCEPT: no CPU kind ...`, `... does not name ...` | 이름이 `kw/cpu_kind.h`에 없거나, 지금 빌드하는 CPU 종류가 목록에 없다 |
| ``undefined reference to `kw_fw_init'``, `kw_shell_init`, `kw_mod_...` | 기능이 꺼져 있다. 이미지의 `CONFIG`에 `KW_CFG_FW=1`, `KW_CFG_SHELL=1`, `KW_CFG_MODULES=1`을 적는다 |
| `KwRtos: set KW_BOARD to a target board` | 트리 밖의 애플리케이션을 `-DKW_BOARD=<보드>` 없이 구성했다 |
| `data RAM is full: ...` | 데이터 RAM이 모자란다. `KW_CFG_CRASH_RECORD=1`이면 충돌 기록과 마지막 4096바이트도 뺀 크기다 |
| `KW_RETAINED data reaches the last bytes of data RAM` | 리셋 뒤에도 남길 변수가 데이터 RAM의 마지막 4096바이트에 닿았다. 시작할 때마다 앞 단계가 그곳을 쓴다. 다른 데이터를 줄인다 |
| `undefined reference to ...` (문자열 함수) | 이미지는 툴체인의 C 라이브러리를 쓰지 않는다. `lib/libc/string.c`에 있는 함수만 쓸 수 있다 |

## 확인한 환경

macOS, CMake 3.30, Unix Makefiles와 Ninja 1.13, Apple clang, Python 3.12에서 돌려 보았다. `ref_rv32`는 xPack RISC-V GCC 15.2로 `native`, `port_conf`, `port_drv`, `smp_demo`, `smp_demo_lto`를 링크했다. 이 보드의 메모리 배치와 주변 장치는 예시이며 실물에서는 확인하지 않았다.

RISC-V GCC와 Python용 Unicorn 2.1.4가 있으면 다음 명령으로 실제로 생성한 바이너리를 확인할 수 있다. 첫 하트의 진입점, 초기 데이터 복사, BSS와 공유 영역 초기화, 핸들러 스택, 트랩 벡터를 검사하고 `main()` 진입에서 멈춘다. 보조 하트와 주변 장치는 이 시험 범위에 포함되지 않는다.

```sh
python3 -B scripts/kw build ref_rv32
python3 -B tests/emu/emu_rv_reset.py build/ref_rv32/images/*/*.elf
```

`arm-none-eabi-gcc`는 다음 여섯 버전이다 (2026-12-26). 10.3.1과 11.3.1은 xPack, 나머지는 Arm의 배포판이다.

| 버전 | Arm 보드 17개 빌드 | 에뮬레이터 시험 (`kw matrix --test`) | 스스로 컴파일하는 시험 (`--host`) |
|------|------|------|------|
| 10.3.1, 13.3.1, 15.3.1 | 했다 | `emu_*` 5개와 `qemu_*` 3개 보드 전부 | 했다 |
| 11.3.1, 12.3.1, 14.3.1 | 했다 | Cortex-M3만: `qemu_m3`, `emu_m3` | 하지 않았다 |

`ref_*` 보드는 빌드만 했다. 어느 버전도 실제 칩에서는 돌려 보지 않았다.
