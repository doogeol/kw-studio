# kw-studio

**kw는 Kairos Works의 약자다.** 카이로스(Kairos)는 그리스어로 "딱 맞는 순간"이라는 뜻이다. 이 저장소에는 작은 칩에서 리셋 직후 실행할 코드부터 응용을 돌리는 실시간 운영체제까지 들어 있다. 기준 CPU는 Cortex-M3이고 M0, M0+, M4, M7도 다룬다.

> **실제 칩에서 돌려 본 적은 없다.** 확인은 모두 PC, 명령어 시뮬레이터, QEMU에서 했고, 기준 칩의 주소와 번호는 임시 값이다. 무엇을 확인하지 못했는지는 [docs/unverified.md](docs/unverified.md)에 있다.

## 들어 있는 것

| 폴더 | 하는 일 |
|---|---|
| [kw-rom](kw-rom/) | ROM 코드. 리셋 뒤 처음 실행되어, 저장 장치에서 이미지를 찾아 검사하고 BL1이나 펌웨어를 시작한다. 마스크 ROM 16 KiB에 들어간다 |
| [kw-bl1](kw-bl1/) | 넣어도 되고 빼도 되는 두 번째 부트 단계. 클록을 맞추고, ROM의 결함을 보완하고, 새 펌웨어를 시험 부팅한다 |
| [kw-rtos](kw-rtos/) | 선점형 실시간 운영체제. 코어 하나부터 여럿까지 돌고, 드라이버, 파일 시스템, 쉘, 펌웨어 업데이트, 모듈 적재기를 골라 넣는다 |
| [chain-test](chain-test/) | 위의 세 프로젝트가 만든 파일을 시뮬레이터에서 이어서 돌리는 시험 |
| [release](release/) | 완성된 파일을 서로 맞춰 보고 제품 하나의 배포본으로 묶는 도구 |
| [docs](docs/) | 셋을 잇는 [부트 계약](docs/boot-contract.md), [기준 칩의 데이터시트](docs/chip-kwref_arm_m3.md), [설계 문서](docs/design/README.md), [조사 노트](docs/research/README.md) |

ROM 코드, BL1, 운영체제는 파일을 하나도 함께 쓰지 않는 별개의 프로젝트다. 셋을 잇는 것은 이미지 형식, 저장 위치, RAM에서 넘기는 정보를 정한 부트 계약뿐이다. 커널만 써 보려면 `kw-rtos` 하나로 충분하다.

[제품별 ROM 진입점과 잠금 처리](kw-rom/doc/board-main.ko.md)에서 리셋 후 실행할 `main.c`를 직접 지정할 수 있다. 기존 양산 이미지와 부팅 순서를 유지하려면 [KW-ROM 제품 포팅 가이드](kw-rom/doc/custom-boot.ko.md)에서 헤더와 파라미터, 부팅 순서를 보드별로 정의하는 방법을 확인한다.

[BL1 생략과 선택 부팅](docs/product-boot.ko.md)에서 제품별 실행 순서와 시험 명령을 확인한다. BL1을 채택한 제품은 [BL1 포팅 가이드](kw-bl1/doc/product-boot.ko.md)에 따라 진입점, 양산 헤더, 슬롯 순서와 복구 처리를 직접 정의한다.

RTOS가 처음이라면 [배우는 과정](docs/learn/README.md)부터 보면 된다. 입문부터 커널 내부까지 16강이다.

## 보드 없이 시작하기

macOS나 Linux에서 Python 3.11 이상, CMake 3.21 이상, C 컴파일러, Make가 있으면 된다. 모든 명령은 저장소의 맨 위에서 시작한다.

```sh
cd kw-rtos
cmake --preset host-make
cmake --build build/host-make -j2 --target doc_threads_c01 doc_sem_c02
ctest --test-dir build/host-make -R '^doc\.(threads\.c01|sem\.c02)$' --output-on-failure
```

`100% tests passed, 0 tests failed out of 2`가 나오면 된 것이다. 첫 시험은 스레드를, 둘째 시험은 두 코어 사이의 세마포어를 PC에서 돌린다.

`arm-none-eabi-gcc`(10.3 이상)와 `qemu-system-arm`이 있으면 Cortex-M3의 기계어도 돌린다.

```sh
cd kw-rtos
python3 scripts/kw doctor --require qemu_m3     # 빠진 도구를 알려 준다
python3 scripts/kw build qemu_m3 -t native
python3 scripts/kw run qemu_m3 native           # 끝내기: Ctrl-C
```

`hello: 0 argument(s), up 0 ms`가 보이면 [첫 응용](kw-rtos/samples/native/hello.c)까지 실행된 것이다. 이 명령은 펌웨어를 바로 시작하므로 ROM 코드와 BL1을 거치지 않는다.

### 16코어 전체 빌드와 셸 실행

[16코어 Cortex-M3 SMP](kw-rtos/doc/qemu-smp.md)는 첫 실행 때 공식 Git에서 정해진 버전의 QEMU를 받고 이 저장소의 머신 코드를 적용해 빌드한다. 다음부터 같은 실행 파일을 재사용한다. QEMU 빌드에는 Python 3.12 이상과 Ninja가 필요하다. [환경 준비와 가상환경 오류 해결](https://github.com/doogeol/kw-studio/wiki/Start-QEMU-SMP#venv)을 참고한다.

저장소 최상위에서 시작한다. 기존에 지정한 QEMU 경로가 있다면 아래 `unset` 명령으로 해제한다.

```sh
cd kw-rtos
unset KW_QEMU_SMP
export CMAKE_BUILD_PARALLEL_LEVEL=2 CTEST_PARALLEL_LEVEL=1
python3 scripts/kw build qemu_m3_c16 -j2
python3 scripts/kw run qemu_m3_c16 native_mod
```

`kw>`에서 `cores`, `irqs`, `ps`를 한 줄씩 입력해 온라인 코어 16개, 인터럽트 배정과 스레드 상태를 확인한다. `Ctrl+C`로 종료한다. 150MHz 보드의 전체 시험은 `kw-rtos/`에서 `python3 scripts/kw build qemu_m3_c16 -t check-qemu -j2`로 실행한다.

- [16코어 셸 예시와 자주 묻는 질문](https://github.com/doogeol/kw-studio/wiki/Start-QEMU-SMP)
- [스케줄러, 120·240Hz VSYNC와 장치 검사 결과](docs/reports/2026-12-29-qemu-m3/VERIFICATION.md)
- [1바이트 핸들을 쓰는 플래시 읽기 예제](kw-rtos/doc/examples/flash_read.c)

코어 간 잠금 부하만 시험하려면 `kw-rtos/`에서 다음 명령을 사용한다.

```sh
python3 scripts/kw build qemu_m3_c16 -t smp_stress_swlock -j2
python3 scripts/kw run qemu_m3_c16 smp_stress_swlock
```

## ROM 코드부터 펌웨어까지 이어서 돌리기

기준 칩 `kwref_arm_m3`(Cortex-M3 두 개)의 세 파일을 만들고, 리셋부터 펌웨어의 시험 부팅까지 시뮬레이터에서 돌린다. `arm-none-eabi-gcc`만 있으면 된다.

```sh
(cd kw-rom && cmake --preset ref_m3-make && cmake --build --preset ref_m3-make)
(cd kw-bl1 && cmake --preset ref_m3-make && cmake --build --preset ref_m3-make)
(cd kw-rtos && python3 scripts/kw build ref_m3 -t boot_shell)
python3 chain-test/run.py --board ref_m3 --rom kw-rom/build/ref_m3-make/rom.bin --bl1 kw-bl1/build/ref_m3-make/bl1.img \
  --fw kw-rtos/build/ref_m3-make/images/boot_shell/boot_shell.img --scenario good direct trial-by-firmware
```

시나리오마다 한 줄이 나오고 종료 상태가 0이면 통과다. 나머지 시나리오와 다른 칩은 [chain-test](chain-test/README.md)에 있다.

## 시험

| 프로젝트 | 명령 | 하는 일 |
|---|---|---|
| kw-rtos | `python3 scripts/kw check --quick` | PC에서 도는 시험 |
| kw-rtos | `python3 scripts/kw check` | 모든 시험과 모든 보드. 몇 시간 걸린다 |
| kw-rom, kw-bl1 | `cmake --preset host-make && cmake --build --preset host-make && ctest --preset host-make` | PC에서 도는 시험과 도구의 시험 |
| kw-rom, kw-bl1 | 위와 같고 프리셋만 `ref_m0-make`, `ref_m3-make` 등 | 완성된 기계어를 시뮬레이터에서, Cortex-M3 이상은 C 코드를 QEMU에서 |
| chain-test | `python3 selftest.py` | 시험 도구 자신의 시험. 빌드한 파일이 필요 없다 |

이름에서 `-make`를 뺀 프리셋은 Ninja를 쓴다. 이 저장소의 시험은 macOS에서 Make와 Ninja 1.13으로 돌렸다.

## 지금 상태

- 돌아가는 것: 커널, 드라이버, 저장 장치의 검사, eMMC와 SPI NOR, 파일 시스템, 업데이트와 되돌리기, 모듈. 지원하는 보드와 확인한 범위는 [kw-rtos의 검증 상태](kw-rtos/README.md#검증-상태-중요)에 있다.
- 임시 값: 기준 칩의 주소, 인터럽트 번호, 클록과 이름이 `x`로 시작하는 드라이버의 레지스터. 진짜 칩에 맞추는 순서는 [포팅 안내서](kw-rtos/doc/porting/GUIDE.md)에 있다.
- 아직 해 보지 못한 것: 실제 칩, RISC-V, Linux, 실제 직렬 포트, 워치독. [자세한 목록](docs/unverified.md)
- 부트 이미지의 검사는 CRC-32다. 깨진 이미지를 찾을 뿐 누가 만들었는지는 확인하지 않는다. 보안 부팅이 아니다.

## 다음에 읽을 것

| 하려는 일 | 문서 |
|---|---|
| 응용 작성 | [애플리케이션 안내서](kw-rtos/doc/applications.md), [커널 API 요약](kw-rtos/README.md), [모듈](kw-rtos/doc/modules.md) |
| 빌드와 설정 | [BUILD](kw-rtos/doc/BUILD.md), [명령](kw-rtos/doc/COMMANDS.md), [옵션](kw-rtos/doc/OPTIONS.md) |
| 저장 장치 | [파티션과 지키는 장치](kw-rtos/doc/storage.md), [SPI NOR](kw-rtos/doc/spi-flash.md), [eMMC](kw-rtos/doc/drivers/mmc.md) |
| 새 칩과 보드, 드라이버 | [포팅 안내서](kw-rtos/doc/porting/GUIDE.md), [디바이스트리](kw-rtos/doc/devicetree.md), [드라이버 안내서](kw-rtos/doc/drivers.md) |
| 부팅과 업데이트 | [부팅 안내서](kw-rtos/doc/boot.md), [ROM 코드](kw-rom/README.md), [BL1](kw-bl1/README.md) |
| 운영과 문제 해결 | [운영 안내서](kw-rtos/doc/ops/OPERATING.md), [증상으로 찾기](kw-rtos/doc/ops/RUNBOOK.md) |

## 라이선스

[Apache License 2.0](LICENSE). 함께 들어 있는 littlefs(`kw-rtos/third_party/littlefs`)와 TLSF(`kw-rtos/third_party/tlsf`)는 각자의 BSD 라이선스를 그대로 따른다. QEMU용 머신 소스와 패치(`kw-rtos/third_party/qemu-kw-emu-m3`)만 GPL-2.0-or-later이며 펌웨어에는 들어가지 않는다.

위키: <https://github.com/doogeol/kw-studio/wiki>
