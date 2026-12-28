# 0단계 · 보드 없이 첫 줄 출력하기

## 00. 같은 응용을 두 곳에서 돌리기

**목표 · 15분** — C 파일을 바꾸고 직접 빌드한다. 콘솔에 내가 넣은 글자가 보이는지 확인하고 프로그램의 종료 상태를 읽는다.

이 프로젝트의 기준 칩과 **실물 보드는 아직 없다.** 가상 보드에서 CPU가 실행할 명령어를 돌린다. 컴퓨터에서 C 소스를 Arm용 기계어로 바꾸는 도구가 **교차 컴파일러**다. 기계어와 데이터가 담긴 실행 파일을 여기서는 **펌웨어**라고 부른다.

### 내 컴퓨터에서 가능한 것부터 확인한다

터미널에서 `TASK.md`와 `kw-rtos`가 함께 보이는 폴더를 연다. 교재의 명령은 전부 여기서 시작한다. macOS나 Linux의 셸을 기준으로 썼다. 이 교재를 실행한 환경은 macOS다.

```sh
python3 kw-rtos/scripts/kw doctor --require qemu_m3,emu_m3
```

| 찾는 도구 | 하는 일 | 이 교재에서 쓴 버전 |
|---|---|---|
| Python 3.11 이상 | 프로젝트의 명령 도구 `scripts/kw`와 시뮬레이터 실행 | 3.12.4 |
| CMake 3.21 이상, Make | 보드 설정을 읽고 소스를 빌드 | 3.30.1, 3.81 |
| `arm-none-eabi-gcc` 10.3 이상과 부속 도구 | Cortex-M3용 컴파일과 링크 | 13.3.1 |
| `qemu-system-arm` | Arm 보드와 주변 장치 모사 | 11.2.0 |

출력에서 보드 이름을 찾자. 이 컴퓨터에서 읽은 두 줄이다.

```text
emu_m3                   OK
qemu_m3                  OK
```

`--make`를 쓰므로 Ninja가 없어도 된다. QEMU가 없고 Arm 도구가 있으면 아래의 `emu_m3` 부분부터 해도 된다. 컴파일러가 없다면 이 두 펌웨어를 만들 수 없다. PC의 C 컴파일러만 있을 때 연습할 수 있는 호스트 시험은 [프로젝트 첫 화면](../../README.md)에 있다. `sim`은 그 시험들을 위한 설정이다.

### 함께 빌드되는 파일을 연다

[응용 전체](examples/00-hello/hello.c) · [빌드 설정](examples/00-hello/CMakeLists.txt) · [프로젝트에서 가져오는 시작 코드](../../kw-rtos/samples/native/main.c)

```c
#include <kw/app.h>
#include <kw/drivers/serial.h>
#include "test_host.h"

static int hello(int argc, char **argv)
{
    const struct kw_device *port = kw_console_dev();
    if (port == NULL || kw_dev_get(port) != KW_OK)
        test_exit(1);

    int n = kw_printf("%s: 첫 실행, 인자 %d개\n", argv[0], argc - 1);
    kw_dev_put(port);
    test_exit(n < 0 ? 2u : 0u);  /* 이 실습에서만 시뮬레이터도 함께 종료한다. */
}

KW_APP("hello", 1, hello, 1024, 4);
```

1. `CMakeLists.txt`는 `find_package(KwRtos ...)`로 보드와 컴파일러부터 고른다. `kw_add_image`가 시작 코드와 `hello.c`를 `lesson`이라는 펌웨어 하나로 묶는다.
2. 시작 코드의 `main`이 커널과 초기 장치를 준비한다. 나머지 장치를 준비한 후 `kw_apps_start()`를 호출한다. 여기서 [KW_APP](../../kw-rtos/include/kw/app.h)으로 등록한 `hello`가 실행된다. 마지막 줄의 다섯 값은 이름, 버전, 시작 함수, 스택 크기(바이트), 우선순위다. 뒤의 두 값은 [11강](level1.md)에서 직접 고른다.
3. `kw_console_dev()`가 출력 장치를 찾는다. `kw_dev_get`에 성공하면 사용하고 `kw_dev_put`으로 돌려준다. `kw_printf`는 쓴 길이 또는 음수인 오류 코드를 준다. 콘솔을 얻지 못하면 1, 출력에 실패하면 2, 성공하면 0으로 실습을 끝낸다.

### QEMU로 첫 실행

```sh
app=docs/learn/examples/00-hello
python3 kw-rtos/scripts/kw --app "$app" build qemu_m3 --make -j2
python3 kw-rtos/scripts/kw -q --app "$app" run qemu_m3 lesson --timeout 10
echo $?
```

`--app`은 커널 밖에 둔 내 소스의 위치다. `-j2`는 컴파일 작업을 두 개까지 허용한다. 빌드 표의 `PASS`는 파일을 만들었다는 뜻이다. `run`이 그 파일을 실행한다. `-q`는 도구가 실제로 호출하는 명령을 숨긴다.

```text
hello: 첫 실행, 인자 0개
0
```

첫 줄은 응용이 보낸 글이다. `argv[0]`에 이름이 있고 `argc`가 1이라 추가 인자는 0개다. 둘째 줄은 셸이 바로 앞 명령의 종료 코드를 출력한 것이다. 비교용 [expected.txt](examples/00-hello/expected.txt)에는 첫 줄만 있다. QEMU가 표준 오류로 `qemu-system-arm: warning: nic lan9118.0 has no peer`라고 알려도 여기서는 네트워크를 쓰지 않는다.

### 프로젝트 시뮬레이터로 다시 실행

```sh
app=docs/learn/examples/00-hello
python3 kw-rtos/scripts/kw --app "$app" build emu_m3 --make -j2
python3 kw-rtos/scripts/kw -q --app "$app" run emu_m3 lesson --timeout 10
```

```text
hello: 첫 실행, 인자 0개
```

`qemu_m3`는 코어 하나, `emu_m3`는 둘이다. 보드를 바꾸면 다시 빌드한다. [가상 콘솔 설정](../../kw-rtos/soc/emu_m0/console.overlay.dts)을 더해 두 번째 보드도 같은 함수로 출력한다. `kwemu`가 시작에 필요한 정보를 대신 만든다. 두 경우 모두 펌웨어에서 출발한다. 그 앞의 부팅 단계인 ROM과 BL1은 [43강](level4.md#43-새-펌웨어가-멈추면-무엇이-부팅될까)에서 따로 돌린다.

[실습용 test_exit](../../kw-rtos/tests/target/test_host.h)는 QEMU에 종료를 요청하거나 가상 칩의 종료 레지스터에 쓴다. 보통의 펌웨어라면 `hello`에서 종료 코드를 반환한다. 그때는 응용만 끝나고 커널은 계속 돈다. 디버거 없는 실물 칩에서 이 실습용 종료 코드를 쓰면 예외가 날 수 있다.

### 막히면 확인할 곳

| 증상 | 다음 확인 |
|---|---|
| `scripts/kw`를 열 수 없다 | 셸의 현재 폴더에서 `ls TASK.md kw-rtos/scripts/kw`로 두 파일을 찾는다 |
| 이미지가 없다고 나온다 | 같은 `--app`과 보드로 빌드했는지, `build/qemu_m3-make/images/lesson/lesson.elf`가 **응용 폴더 안에** 있는지 확인한다 |
| 글이 없고 종료 코드가 124다 | 10초 제한을 넘겼다. `-q`를 빼서 실행 파일을 확인한다. 보드의 출력 장치와 종료 호출까지 가는 경로를 살핀다 |
| 출력 비교만 실패한다 | `expected.txt`와 내 변경점을 대조한다. 예제에서 바꾼 문자열도 차이로 검출된다 |

### 연습과 풀이

1. 파일 이름을 그대로 두고 출력에 나타나는 응용 이름만 바꿔 보자. **풀이** — `KW_APP`의 첫 인자 `"hello"`를 `"meter"`로 바꾸고 빌드와 실행을 반복한다. 함수 이름은 그대로 둔다. 확인 후 원래대로 되돌리고 `python3 docs/learn/examples/run_all.py 00`으로 두 보드를 검사한다.
2. 두 보드에서 어느 프로그램이 실행되는지 어디서 알 수 있을까? **풀이** — [QEMU 보드](../../kw-rtos/boards/qemu_m3/board.cmake)와 [가상 보드](../../kw-rtos/boards/emu_m3/board.cmake)의 `KW_RUNNER_RUN`을 찾는다. 앞은 `qemu-system-arm`에 ELF를 주고, 뒤는 [kwemu](../../kw-rtos/scripts/kwemu/__main__.py)에 ELF와 생성된 장치 정보를 준다. 두 실행 방법을 잇는 코드는 [runner.py](../../kw-rtos/scripts/kwcli/runner.py)에 있다.

**더 읽기** · [외부 프로젝트 빌드](../../kw-rtos/cmake/KwRtosConfig.cmake) · [응용 시작과 인자 구성](../../kw-rtos/kernel/kw_app.c) · [직렬 장치](../../kw-rtos/include/kw/drivers/serial.h) · [서식 출력](../../kw-rtos/include/kw/fmt.h)

[과정 지도](README.md) · [다음 단계로](level1.md)
