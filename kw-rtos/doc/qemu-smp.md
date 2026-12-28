# Cortex-M3 16코어를 QEMU로 돌리기

`qemu_m3_c16` 보드는 메모리 하나를 함께 쓰는 Cortex-M3 코어 16개에서 kw-rtos를 SMP로 돌린다. 첫 실행 때 QEMU 공식 Git에서 소스를 받고 이 저장소의 `kw-emu-m3` 머신을 넣어 자동으로 빌드한다. 이미 설치한 QEMU는 건드리지 않는다. 코어 하나짜리 기계는 [qemu.md](qemu.md)에 있다.

- [QEMU 빌드하기](#qemu-빌드하기)
- [돌려 보기](#돌려-보기)
- [기계](#기계)
- [두 가지 실행 방식](#두-가지-실행-방식)
- [테스트](#테스트)
- [무엇을 보여 주지 않나](#무엇을-보여-주지-않나)
- [라이선스](#라이선스)

## QEMU 빌드하기

처음 한 번은 네트워크와 빌드 도구가 필요하다. Python 3.11 이상, CMake 3.21 이상을 쓴다.

```sh
# Ubuntu
sudo apt install git build-essential ninja-build pkg-config python3-venv flex bison patch libglib2.0-dev libpixman-1-dev gcc-arm-none-eabi
# macOS. Xcode 명령줄 도구와 Arm 배포판의 arm-none-eabi-gcc도 필요하다 (BUILD.md)
brew install ninja pkgconf glib pixman
```

`kw-rtos` 디렉터리에서 다음 두 명령으로 확인한다. 첫 명령은 펌웨어만 빌드한다. 둘째 명령은 QEMU가 없으면 준비한 뒤 바로 펌웨어를 실행한다.

```sh
python3 scripts/kw build qemu_m3_c16 -t smp_stress_swlock
python3 scripts/kw run qemu_m3_c16 smp_stress_swlock
```

- `scripts/kwqemu_build.py`가 QEMU의 `v11.2.0` 태그만 얕게 복제하고 커밋을 확인한다. QEMU의 구성 단계에서 필요한 하위 프로젝트도 받는다.
- Git 작업 트리는 `build/kwqemu/src/qemu-11.2.0`, 실행 파일은 `build/kwqemu/build/qemu-system-arm`이다. 이 디렉터리들은 Git에 올리지 않는다. 다음 실행부터는 같은 소스를 쓰고 Ninja가 변경분만 빌드한다.
- 머신을 수정할 때는 [kw-emu-m3.c](../third_party/qemu-kw-emu-m3/files/hw/arm/kw-emu-m3.c)를 직접 편집하고 같은 실행 명령을 반복한다. [파일 추가와 패치 관리](../third_party/qemu-kw-emu-m3/README.md)에 자세한 절차가 있다.
- 미리 준비하려면 `python3 scripts/kwqemu_build.py --jobs 8`을 실행한다. 실행 파일의 경로가 표준 출력에 나온다. 이미 빌드한 전용 QEMU를 쓰려면 `KW_QEMU_SMP`에 그 경로를 지정한다. 이때 자동 빌드는 생략된다.
- 소스 압축 파일이 있으면 첫 빌드 때 `python3 scripts/kwqemu_build.py --tarball /경로/qemu-11.2.0.tar.xz`로 SHA-256을 확인하고 사용할 수 있다. `--dir DIR`을 주면 별도 트리에 빌드하고 `DIR/install/bin`에 설치한다.

## 돌려 보기

샘플을 계속 출력하는 예제는 다음과 같이 실행한다.

```sh
python3 scripts/kw build qemu_m3_c16 -t smp_demo
python3 scripts/kw run qemu_m3_c16 smp_demo             # 끝내기: Ctrl-C
```

앞에서 실행한 `smp_stress_swlock`은 몇 초 만에 끝나고 다음을 출력한다. 하나라도 틀리면 `BAD`가 나오고 종료 상태가 0이 아니다.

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

## 기계

`scripts/kwemu`의 칩 `emu_m3_c16`과 레지스터까지 같다. 그래서 `soc/`의 파일을 그대로 쓰고, 보드에는 실행기와 콘솔만 따로 있다.

| 주소 | 내용 |
|------|------|
| `0x00000000` | ROM 16 KB. 실행기가 `tests/target/kernel/stub.S`를 넣는다. ROM 코드 대신 부트 규약대로 펌웨어를 시작한다 |
| `0x10000000` | 코드 RAM 128 KB (`code-ram-size`) |
| `0x20000000` | 데이터 RAM 64 KB (`data-ram-size`) |
| `0x40000000` | 콘솔. `+0` 출력, `+4` 종료 코드, `+8` 입력, `+12` 상태 |
| `0x40001000` | 코어 번호, 코어 수, 코어 간 인터럽트(IRQ 31, `ipi-irq`) |
| `0x40002000` | 락 셀. `KW_ATOMIC_SYNCLOCK`용 |

코어마다 NVIC, SysTick, MPU가 따로 있다. 코어 수는 `-smp 1`부터 `-smp 16`까지이고 실행기가 이미지의 `KW_CFG_NUM_CORES`에 맞춘다. `ipi-ack=on`이면 코어 간 인터럽트 요청을 핸들러가 거둘 때까지 유지한다.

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

`mt`에서는 호스트 스레드 16개가 바쁘다. 틱은 호스트 시계를 따르므로 걸린 시간으로 판정하지 않는다. `smp_demo`의 `work_done`은 `mt`에서 코어마다 크게 다를 수 있고, 어떤 코어는 거의 0이다. 작업 스레드가 뮤텍스 하나를 두고 줄을 서서 쉬는 코어가 많고, 깨어난 스레드는 마지막에 돌던 코어로 돌아가기 때문이다. 모든 코어가 도는지는 스레드를 코어에 고정한 `smp_stress_*`로 본다.

## 테스트

```sh
python3 scripts/kw build qemu_m3_c16 -t check-qemu
```

첫 빌드 시간을 빼고 약 4분 걸린다. QEMU를 준비할 수 없으면 테스트 시작 전에 오류를 알린다.

| 테스트 | 보는 것 |
|--------|---------|
| `smp_boot_*` | 코어 16개가 응답하고, 정보 블록이 맞고, 스케줄러 시작 전에는 아무도 온라인이 아니다 |
| `smp_stress_*` | 위의 스트레스 이미지. `KW_ATOMIC_SWLOCK`, `SYNCLOCK`, `NATIVE`마다 `mt`와 `icount` |
| `smp_app_*` | 커널 시험 `app.c`의 스레드, 코어 간 호출, 작업 큐. 인터럽트 라인을 올리는 장치가 없어 그 뒤 단계는 하지 않는다 |
| `smp_planted*` | 스핀락을 빼거나 소프트웨어 락의 배리어와 검사를 하나씩 지운 이미지. 실패해야 통과다 |
| `smp_demo_*` | 예제가 콘솔에 샘플을 계속 출력한다 |

## 무엇을 보여 주지 않나

- **`KW_ATOMIC_NATIVE`가 통과해도 실제 칩에서 된다는 뜻이 아니다.** QEMU의 `LDREX`/`STREX`는 코어 사이에서도 동작한다. 버스에 전역 배타 모니터가 없는 칩에서는 그렇지 않다. 또 QEMU는 `STREX`를 값 비교로 처리해서, 다른 코어가 값을 바꿨다가 되돌린 것을 알아채지 못한다. 보드의 기본은 `emu_m3`과 같은 소프트웨어 락이다.
- 사이클 수, 버스 경합, 인터럽트 지연은 맞지 않는다. 그런 시험은 `scripts/kwemu`로 한다.
- `port_conf`는 `smp.*` 항목이 모두 통과하지만 `time.busy_wait`는 실패로 나온다. `qemu_m3`에서처럼 QEMU에 사이클 카운터가 없어서다.
- 빠진 배리어가 `mt`에서 드러나는지는 호스트 CPU에 달렸다. arm64 호스트에서 확인했다. x86-64는 메모리 순서가 더 엄격해서 덜 드러날 수 있다.
- 공유 타이머 `timer0`이 없다. 틱리스와 `KW_CFG_TICK_FROM_SYSTIMER`는 여기서 시험하지 못한다.
- 상태 저장(`savevm`)과 마이그레이션은 되지 않는다.
- Ubuntu의 빌드 절차는 문서로만 적었고 돌려 보지 않았다. macOS(arm64)에서 확인했다.

## 라이선스

QEMU 머신 소스와 패치는 [third_party/qemu-kw-emu-m3](../third_party/qemu-kw-emu-m3/README.md)에 따로 두며 **GPL-2.0-or-later**다. 나머지 코드는 Apache-2.0이다. 펌웨어에는 패치의 어떤 것도 들어가지 않는다. 빌드한 QEMU를 남에게 주려면 GPL에 따라 소스와 패치도 함께 제공해야 한다.
