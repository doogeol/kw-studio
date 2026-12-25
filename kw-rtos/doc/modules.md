# 모듈 작성 안내서

모듈은 펌웨어를 다시 만들지 않고 실행 중에 싣는 코드다. 이 안내서는 모듈을 만드는 사람을 위한 것이다. 애플리케이션이 쓰는 함수와 소스를 쓰는 법은 [애플리케이션 작성 안내서](applications.md)에 있고, 여기서는 그 소스를 모듈로 만들어 싣는 일을 다룬다. 펌웨어 쪽에서 무엇을 내보내는지는 [빌드 설명서](BUILD.md#모듈에-함수를-내보내기)에, 로더의 함수는 `include/kw/kw_module.h`에 있다.

- [두 종류](#두-종류)
- [예제를 빌드하고 보기](#예제를-빌드하고-보기)
- [소스 트리 밖에서 만들기](#소스-트리-밖에서-만들기)
- [프로그램](#프로그램)
- [드라이버](#드라이버)
- [모듈이 쓸 수 있는 함수](#모듈이-쓸-수-있는-함수)
- [모듈을 받는 펌웨어](#모듈을-받는-펌웨어)
- [언제까지 쓸 수 있나](#언제까지-쓸-수-있나)
- [파생 보드](#파생-보드)
- [오류와 할 일](#오류와-할-일)
- [크기](#크기)

`sh`와 `console` 블록의 명령은 소스 트리의 맨 위에서, 이 문서의 순서대로 실행한다. 테스트 `tool.build_modules`가 똑같이 실행해 본다. CMake, Python 3.12, `arm-none-eabi-gcc`가 필요하다.

## 두 종류

| 종류 | 소스에 쓰는 것 | 하는 일 |
|------|----------------|---------|
| 드라이버 | `KW_MODULE("이름", 버전, init, exit);` | `init()`이 장치나 명령을 등록한다. 내릴 때까지 남아 있고, 내릴 때 `exit()`가 등록을 거둔다. 자기 스레드는 없다 |
| 프로그램 | `KW_APP("이름", 버전, main, 스택, 우선순위);` | `main(argc, argv)`가 자기 스레드에서 돈다. 반환값이 종료 코드이고, 끝나면 메모리를 돌려준다 |

모듈 파일(`.kwm`)은 작은 바이너리다. 어느 주소에나 실린다. 펌웨어의 함수를 이름이 아니라 **키**로 가리킨다. 키는 이름과 C 선언, 그 선언이 쓰는 구조체에서 나온 32비트 값이다. 로더는 실을 때 키를 주소로 바꾸고, 그다음의 호출은 그 주소로 바로 간다.

## 예제를 빌드하고 보기

`samples/modhost`는 모듈을 받는 펌웨어, `samples/modules`는 그 모듈이다.

| 모듈 | 보여 주는 것 |
|------|--------------|
| `hello_drv` | 드라이버: 등록과 해제, 모듈이 가질 수 있는 모든 종류의 데이터 |
| `shellcmd_drv` | 실려 있는 동안 펌웨어의 쉘에 명령 하나를 더한다 |
| `twofile_drv` | 소스가 둘인 모듈, 펌웨어에 없을 수도 있는 함수 |
| `counter_app` | 인자를 받는 프로그램 |

```sh
cmake --preset ref_m3-make
cmake --build build/ref_m3-make --target modhost modules -j2
```

모듈은 `build/ref_m3-make/samples/modules/`에 생긴다. 파일 안을 들여다본다.

```sh
SDK=build/ref_m3-make/images/modhost/sdk
python3 $SDK/kwmod.py info --keys $SDK/exports.keys build/ref_m3-make/samples/modules/counter_app.kwm
```

이름, 버전, CPU, 크기, 그리고 가져다 쓰는 함수마다 키와 이름이 나온다. 보드 `emu_m3`, `emu_m0`과 그 파생 보드에서는 시뮬레이터가 펌웨어와 모듈을 실제로 돌린다.

```sh
cmake --preset emu_m3-make
cmake --build build/emu_m3-make --target test-modules -j2
```

펌웨어의 쉘에서는 이렇게 쓴다.

| 명령 | 하는 일 |
|------|---------|
| `insmod <크기> [인자]...` | 뒤이어 오는 `<크기>` 바이트를 모듈로 싣는다 |
| `lsmod` | 실린 모듈과 남은 메모리 |
| `rmmod <이름>` | 내린다. 프로그램이면 끝낸다 |
| `put <파일> <크기>`, `load <파일> [인자]...` | 파일로 저장한다, 파일에서 싣는다 |
| `run <파일> [인자]...` | 프로그램을 돌리고 끝날 때까지 기다려 종료 코드를 보여 준다 |

펌웨어에 `KW_CFG_XFER=1`이 있으면 PC에서 `kw send --port 장치 파일 -- insmod 크기`로 보낸다. 블록마다 검사하고 틀린 것은 다시 받는다([빌드 설명서](BUILD.md#장치로-파일-보내기)).

## 소스 트리 밖에서 만들기

펌웨어를 빌드하면 `images/<이미지>/sdk/`가 함께 생긴다. 모듈을 만드는 데 필요한 것이 모두 들어 있다: 헤더, 펌웨어의 설정, 키, 도구, CMake 함수. 이 디렉터리만 넘겨주면 된다. 펌웨어의 소스나 ELF는 필요 없다.

```sh
mkdir -p ../my-modules
rm -rf ../my-modules/sdk
cp -R build/ref_m3-make/images/modhost/sdk ../my-modules/sdk

cat > ../my-modules/arm.cmake <<'EOF'
set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_C_COMPILER arm-none-eabi-gcc)
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
EOF

cat > ../my-modules/CMakeLists.txt <<'EOF'
cmake_minimum_required(VERSION 3.21)
project(my_modules C ASM)
include(sdk/module.cmake)
kw_add_module(lamp_drv SDK sdk SOURCES lamp_drv.c)
kw_add_module(average  SDK sdk SOURCES average.c)
EOF
```

새 펌웨어의 SDK로 바꿀 때는 `rm`과 `cp` 두 줄을 다시 실행하고 다시 빌드한다. `rm`이 없으면 `cp`가 새 SDK를 `sdk/sdk`에 넣고, 모듈은 옛 SDK로 만들어진다.

`arm.cmake`가 툴체인 파일이다. 컴파일러의 이름만 적는다. CPU와 플래그는 SDK에 있다. 두 소스는 아래에서 만든다.

```cmake
kw_add_module(<이름> SDK <디렉터리> | FIRMWARE <이미지>
              SOURCES <파일>... [INCLUDES <디렉터리>...]
              [KIND app STACK <바이트> [PRIO <n>] [VERSION <n>]])
```

- `SDK`는 이렇게 트리 밖에서, `FIRMWARE`는 펌웨어와 같은 빌드에서 쓴다. 두 길의 결과는 바이트까지 같다.
- `INCLUDES`는 모듈 자신의 헤더가 다른 디렉터리에 있을 때 쓴다. 소스 옆의 헤더는 적지 않아도 된다.
- 펌웨어의 헤더는 `<kw/...>`로, 그 응용의 헤더는 `"modhost.h"`처럼 부른다. 칩과 보드의 헤더는 SDK에 없다. 칩마다 다른 값이 모듈에 굳어 들어가지 않게 하기 위해서다.

## 프로그램

```sh
cat > ../my-modules/average.c <<'EOF'
#include <kw/app.h>
#include "modhost.h"

static int number(const char *s)
{
    int v = 0;

    while (*s >= '0' && *s <= '9')
        v = v * 10 + (*s++ - '0');
    return v;
}

static int average_main(int argc, char **argv)
{
    int i, sum = 0;

    if (argc < 2)
        return 1;
    for (i = 1; i < argc; i++) {
        sum += number(argv[i]);
        kw_thread_sleep(KW_MS(10));
    }
    demo_report(sum / (argc - 1));
    return 0;
}
KW_APP("average", 1, average_main, 512, KW_PRIO_LOWEST / 2);
EOF
```

- `KW_APP("이름", 버전, main, 스택, 우선순위)`가 프로그램의 모든 것을 적는다. 같은 소스를 펌웨어에 넣을 수도 있다. 우선순위로 `KW_MOD_PRIO_DEFAULT`를 쓰면 펌웨어의 `KW_CFG_MOD_APP_PRIO`가 된다.
- 고칠 수 없는 소스에 보통의 `main()`이 있으면 `KW_APP()` 대신 CMake에 적는다: `kw_add_module(tool SDK sdk SOURCES tool.c KIND app STACK 1024)`. 이름은 타깃의 이름이다.
- `argv[0]`은 모듈의 이름이다. 인자는 프로그램의 스택으로 복사된다. 스택 크기는 16의 배수이고 256 이상이다.
- `main`의 반환값이 종료 코드다. 깊은 곳에서는 `kw_app_exit(코드)`로 끝낸다. 프로그램이 끝나면 그 프로그램이 만든 다른 스레드도 끝난다. 스레드와 스택이 `.bss`에 있든 `kw_malloc()`으로 받은 블록에 있든 같다. 다른 스레드가 `kw_app_exit()`를 부르면 그 스레드만 끝나고 그 코드는 쓰이지 않는다.
- 언제든 강제로 끝날 수 있는 프로그램은 펌웨어의 뮤텍스를 오래 쥐지 않는다. 뮤텍스를 쥔 스레드는 끊지 않으므로, 그동안 내리기는 `KW_ETIMEOUT`이다.

## 드라이버

```sh
cat > ../my-modules/lamp_drv.c <<'EOF'
#include <kw/kw_module.h>
#include "modhost.h"

static int level;

/* op 0: read, op 1: set */
static int lamp_call(int op, int arg)
{
    if (op == 1)
        level = arg;
    return level;
}

static const demo_ops_t ops = { "lamp", lamp_call };

static int  lamp_init(void) { return demo_dev_register(&ops); }
static void lamp_exit(void) { demo_dev_unregister(&ops); }

KW_MODULE("lamp", 1, lamp_init, lamp_exit);
EOF
```

- `init()`은 모듈을 싣는 스레드에서 돈다. 0이 아닌 값을 돌려주면 실리지 않고, 음수는 그대로 `insmod`의 오류가 된다. 그 전에 등록한 것은 로더가 거둔다.
- `exit()`는 등록한 것을 돌려주고, 타이머와 작업과 하드웨어를 멈춘다. `exit` 자리에 0을 쓰면 리셋할 때까지 내릴 수 없다.
- 잊고 남긴 것은 로더가 모듈의 주소 범위와 모듈이 `kw_malloc()`으로 받은 블록에서 찾아 없앤다: 장치 드라이버, 콜백, 타이머, 트리거에 건 작업과 목록(`kw/kw_trig.h`), 작업, 쉘 명령, 스레드, 장치 참조, 열린 파일. 펌웨어의 다른 힙이나 풀에서 받은 메모리는 뒤지지 않는다. 이것은 그물이지 `exit()`를 대신하지 않는다.
- 두 함수 모두 자기 모듈을 내리거나 기다리지 않는다.

이제 둘을 빌드하고, 펌웨어가 받을지 확인한다.

```sh
cmake -S ../my-modules -B ../my-modules/build -G "Unix Makefiles" --toolchain "$(cd ../my-modules && pwd)/arm.cmake"
cmake --build ../my-modules/build
```

```console
$ python3 scripts/kwmod.py check --keys build/ref_m3-make/images/modhost/sdk/exports.keys ../my-modules/build/lamp_drv.kwm
../my-modules/build/lamp_drv.kwm: ok
$ python3 scripts/kwmod.py check --keys build/ref_m3-make/images/modhost/sdk/exports.keys ../my-modules/build/average.kwm
../my-modules/build/average.kwm: ok
```

`check`는 키 파일의 펌웨어가 이 모듈을 실을지를 보드 없이 답한다. 메모리가 모자라는지, `init()`이 성공하는지는 실어 봐야 안다. 키가 보지 못하는 변경도 있다([언제까지 쓸 수 있나](#언제까지-쓸-수-있나)).

### 디바이스트리의 장치를 맡는 드라이버

클래스 `i2c`, `spmi`, `dma` 등의 드라이버도 모듈이 될 수 있다. 소스는 펌웨어에 넣을 때와 같고([드라이버 작성 안내서](drivers.md#모듈로-싣는-드라이버)), 등록하는 소스가 하나 더 있다. 펌웨어는 `DT_MODULES`로 그 드라이버를 빼고, 장치의 자리를 남겨 둔다. 다음 예제는 트리에 있는 SPMI 드라이버를 모듈로 돌린다. `samples/` 아래의 디렉터리는 빌드가 저절로 찾는다.

```sh
mkdir samples/spmi_host
cat > samples/spmi_host/CMakeLists.txt <<'EOF'
if(NOT KW_BOARD STREQUAL "ref_m3")          # the board of this example: it has the device spmi0
  return()
endif()
kw_add_image(spmi_host
  COMPONENTS kernel work arch arch_kernel arch_common soc board boot libc libgcc crc module
  SOURCES    main.c
  DT_MODULES xspmi
  CONFIG     KW_CFG_MODULES=1 KW_CFG_DRIVER_MODULES=1
  EXPORTS    ALL)
kw_add_module(xspmi_drv FIRMWARE spmi_host
  SOURCES  ${KW_ROOT}/drivers/spmi/xspmi.c xspmi_drv.c
  INCLUDES ${KW_ROOT}/drivers)
kw_add_module(pmic_read FIRMWARE spmi_host SOURCES pmic_read.c)
EOF

cat > samples/spmi_host/main.c <<'EOF'
#include <kw/device.h>
#include <kw/kw_module.h>

static uint8_t module_ram[8 * 1024] __attribute__((aligned(8)));

int main(void)
{
    kw_kernel_init();
    (void)kw_mod_init(module_ram, sizeof module_ram);
    (void)kw_dev_init(0);
    /* A product starts a thread here that calls kw_dev_init(1) and loads the module files. */
    kw_kernel_start();
    return 0;
}
EOF

cat > samples/spmi_host/xspmi_drv.c <<'EOF'
#include <kw/device.h>
#include <kw/drivers/spmi.h>
#include <kw/dtcfg/xspmi.h>
#include <kw/kw_module.h>

extern const struct kw_driver kw_drv_xspmi;

static int  start(void) { return kw_spmi_driver_register(&kw_drv_xspmi, KW_DT_COMPAT_XSPMI); }
static void stop(void)  { (void)kw_driver_unregister(&kw_drv_xspmi); }

KW_MODULE("xspmi", 1, start, stop);
EOF

cat > samples/spmi_host/pmic_read.c <<'EOF'
#include <kw/app.h>
#include <kw/drivers/spmi.h>

static int pmic_main(int argc, char **argv)
{
    const struct kw_device *bus = kw_dev_find("spmi0");     /* the alias in the devicetree of the board */
    uint8_t value = 0;
    int r;

    (void)argc;
    (void)argv;
    if (bus == NULL || kw_dev_get(bus) != KW_OK)            /* no such device, or its driver is not loaded */
        return -1;
    r = kw_spmi_reg_read(bus, 0, 0, &value);
    kw_dev_put(bus);
    return r == KW_OK ? value : r;
}
KW_APP("pmic_read", 1, pmic_main, 512, KW_PRIO_LOWEST / 2);
EOF
cmake --preset ref_m3-make
cmake --build build/ref_m3-make --target spmi_host xspmi_drv pmic_read -j2
```

- 등록 함수의 두 번째 인자 `KW_DT_COMPAT_...`는 바인딩에서 나온 번호다. 바인딩이 다른 펌웨어는 이 드라이버에 장치를 주지 않는다.
- 장치는 별명으로 찾는다. `kw_dev_get()`이 참조를 잡고, 그동안 드라이버 모듈은 내려가지 않는다(`KW_EBUSY`).
- 드라이버가 실리기 전에 클래스의 함수를 부르면 `KW_ENODEV`다.

### 쓰는 중에 재우고 내리기

드라이버 모듈의 일생은 장치를 쓰는 쪽의 참조에 달려 있다. 두 스레드가 `kw_dev_get()`으로 참조를 하나씩 잡은 장치에서는 이렇게 된다.

| 하는 일 | 드라이버 모듈 | 장치 | 쓰는 스레드의 호출 |
|---------|---------------|------|--------------------|
| 싣기 전 | 없다 | `KW_DEV_UNBOUND` | `kw_dev_get()`과 클래스의 함수가 `KW_ENODEV` |
| `kw_mod_load()` | 실림 | `KW_DEV_READY` | `KW_OK`. 동시에 불러도 클래스 코어가 차례를 세운다 |
| `kw_mod_unload()` | `KW_EBUSY`, 그대로 실려 있다 | 그대로 | 아무 변화도 없다 |
| `kw_pm_suspend()` | 그대로 | `KW_DEV_SUSPENDED` | `KW_ENODEV`. 도는 중이던 호출은 끝까지 간다. 참조는 남는다 |
| 자는 동안 `kw_mod_unload()` | `KW_EBUSY` | 그대로 | |
| `kw_pm_resume()` | 그대로 | `KW_DEV_READY` | 다시 `KW_OK` |
| 한 스레드만 `kw_dev_put()` | 여전히 `KW_EBUSY` | 그대로 | 남은 스레드는 계속 쓴다 |
| 둘 다 `kw_dev_put()` | `kw_mod_unload()`가 `KW_OK` | `KW_DEV_UNBOUND` | `KW_ENODEV` |

- 첫 호출 앞에서 `kw_dev_get()`을, 마지막 호출 뒤에서 `kw_dev_put()`을 부른다. 스레드마다 한 쌍이다. 호출마다 하지 않는다.
- `KW_ENODEV`는 끝이 아니다. 장치가 자는 동안에도 오므로, 계속 쓸 스레드는 잠시 뒤에 다시 부른다.
- 참조를 쥔 프로그램을 `rmmod`로 끝내면 로더가 그 참조를 돌려준다. 그다음에는 드라이버도 내려간다.
- 프로그램이 `.bss`의 스택으로 스레드를 더 만들었으면 `main()`은 `kw_thread_join()`으로 기다렸다가 끝낸다. `main()`이 끝나면 남은 스레드도 끝난다.

`tests/target/drvmod/`가 이 표의 모든 줄을 그대로 돌린다. `main.c`가 펌웨어, `xspmi_drv.c`가 드라이버 모듈, `pair.c`가 두 스레드의 프로그램이다. `plain.c`는 C 라이브러리만 쓰는 프로그램으로, 자기 스택에서 도는지 함께 시험한다.

```sh
cmake --build build/emu_m3-make --target kern_stub drvmod_1 drvmod_xspmi drvmod_pair plain -j2
ctest --test-dir build/emu_m3-make -R '^emu[.]drvmod_1$' --output-on-failure
```

## 모듈이 쓸 수 있는 함수

펌웨어가 내보낸 것만 쓴다. 이름은 SDK의 `exports.keys`에 있다. 없는 함수를 부르면 모듈의 링크가 실패하므로, 틀린 이름이 보드까지 가지 않는다.

```console
$ grep -c ' func kw_mutex_' build/ref_m3-make/images/modhost/sdk/exports.keys
3
```

| 묶음 | 내용 |
|------|------|
| `kernel`, `ipc` | 스레드, 동기화, 시간, 원자 연산, 큐, 파이프, 풀, 힙 |
| `libc`, `libgcc`, `libgcc64`, `libgcc64s` | 문자열 함수, 컴파일러 도움 함수, 부호 없는/있는 64비트 나눗셈. 펌웨어에 없는 도움 함수는 모듈에 복사된다 |
| `device`, `<클래스>` | 장치 찾기와 참조, 클래스를 쓰는 쪽의 함수 |
| `device_drv`, `<클래스>_drv` | 드라이버가 부르는 함수 |
| `text` | `kw_printf`와 그 형제, `kw_err_text` |
| `fs`, `shell`, `module` | 파일, 쉘 명령, 자기 모듈을 고정하기와 목록, `kw_app_exit` |
| `app` | 그 펌웨어의 응용이 내놓은 함수 |

- **로더의 함수는 내보내지 않는다.** 모듈의 스레드가 다른 모듈을 싣거나 내리거나 기다릴 수 없다. 프로그램이 다른 프로그램을 시작해야 하면, 펌웨어가 그 일을 자기 스레드에 넘기는 함수를 묶음 `app`에 둔다.
- **없어도 되는 함수**는 `__attribute__((weak))`로 선언하고, 부르기 전에 `KW_IMPORTED(함수)`로 있는지 본다(`samples/modules/twofile_b.c`).
- **펌웨어의 변수**는 `KW_IMPORT_DATA(형, 이름);`으로 선언하고 `KW_DATA(이름)`으로 쓴다.
- 모듈끼리는 서로의 함수를 부를 수 없다. 펌웨어의 등록 함수를 거친다.
- C++의 전역 생성자, GOT, 스레드 지역 변수는 쓸 수 없다. 정렬은 32바이트까지다.
- 모듈은 자기 펌웨어의 `kw_autoconf.h`로 컴파일된다. `KW_CFG_...`를 직접 정의하지 않는다.

## 모듈을 받는 펌웨어

```cmake
kw_add_image(host
  COMPONENTS ... module crc libgcc shell fmt fs littlefs
  CONFIG     KW_CFG_MODULES=1 KW_CFG_DRIVER_MODULES=1 KW_CFG_SHELL=1 KW_CFG_FS=1
  EXPORTS    ALL)
```

`KW_CFG_DRIVER_MODULES`는 장치 드라이버를 모듈로 받을 때만, 쉘과 파일은 쓸 때만 필요하다. `EXPORTS`의 다른 꼴(묶음 고르기, 아는 모듈만 받기)은 [빌드 설명서](BUILD.md#모듈에-함수를-내보내기)에 있다.

시작 코드는 `samples/modhost/main.c`의 순서를 따른다: `kw_kernel_init()`, `kw_mod_init(메모리, 크기)`, 커널 시작, 스레드에서 장치와 파일 시스템, `kw_mod_shell_init()`, `kw_fs_load_modules()`. 모듈의 메모리는 쓰기와 실행이 되는 RAM이어야 한다. 예제는 코드 RAM에서 이미지 뒤에 남은 부분(`__kw_code_free_start`에서 `__kw_code_free_end`까지)을 준다.

파일에는 CRC만 있고 서명이 없다. 모듈 파일을 쓸 수 있는 사람은 코드를 실행할 수 있다.

## 언제까지 쓸 수 있나

펌웨어를 고쳐 다시 빌드해도, **모듈이 쓰는 것의 선언이 그대로면** 옛 모듈 파일이 그대로 실린다.

| 펌웨어에서 바뀐 것 | 옛 모듈 |
|--------------------|---------|
| 함수의 몸, 새 함수, 모듈이 쓰지 않는 함수의 삭제, 코어 수, 잠금 방식 | 실린다 |
| 모듈이 부르는 함수의 인자나 반환형, 그 함수에 넘기는 공개 구조체 | 거절. 그 함수를 쓰는 모듈만 |
| 틱의 주기(`KW_CFG_TICK_HZ`) | 거절. 커널 함수나 틱으로 시간을 받는 함수(`kw_serial_read()`)를 쓰는 모든 모듈 |
| 우선순위 단계 수 | 거절. 커널 함수를 쓰는 모든 모듈과, 펌웨어에 없는 우선순위를 적은 프로그램 |
| 모듈이 쓰는 클래스의 플래그 값, 오류 코드의 값 | 거절. 그 묶음의 함수를 쓰는 모듈 |
| 클래스의 연산 표, `struct kw_driver`, 드라이버가 품는 클래스의 구조체 | 거절. **그 클래스의 드라이버 모듈만.** 클래스를 쓰는 프로그램은 실린다 |
| CPU 종류 | 거절 |
| **아무도 알아채지 못한다**: 모듈의 소스가 직접 쓴 `KW_CFG_...`의 값, 헤더의 인라인 함수의 몸, 묶음의 `const` 줄에 이름이 없는 매크로와 열거 값, 공용체와 비트 필드의 배치, 선언은 그대로인데 달라진 함수의 뜻 | **실리고, 옛 값과 옛 뜻으로 돈다** |

`check`의 `ok`는 이 표의 마지막 줄까지 보증하지 않는다. `KW_CFG_...`를 소스에 쓴 모듈은 펌웨어의 설정이 바뀌면 `check`의 답과 상관없이 새 SDK로 다시 빌드한다. 응용이 내보내는 함수의 플래그는 `KW_EXPORT_RULE(app, "const ...")`에 이름을 적어 키에 넣는다.

거절된 모듈은 아무것도 실행하지 않고 메모리도 남기지 않는다. 새 SDK로 다시 빌드하면 된다. 이유는 모듈을 만들 때 쓴 SDK의 키 파일(`--built`)을 함께 주면 나온다. 다음은 틱이 다른 펌웨어를 만들어 비교한다.

```sh
cmake -S . -B build/slow -G "Unix Makefiles" -DKW_BOARD=ref_m3 -DKW_CFG_TICK_HZ=100
cmake --build build/slow --target modhost.sdk -j2
python3 scripts/kwmod.py check --keys build/slow/images/modhost/sdk/exports.keys --built ../my-modules/sdk/exports.keys ../my-modules/build/average.kwm || echo "거절"
python3 scripts/kwmod.py abidiff ../my-modules/sdk/exports.keys build/slow/images/modhost/sdk/exports.keys || echo "차이가 있다"
```

첫 명령은 `kw_thread_sleep`이 다르게 선언되었다고 말하고, 달라진 자리(`KW_CFG_TICK_HZ=1000`과 `=100`)를 보여 준다. 둘째 명령은 펌웨어 둘의 차이를 모두 나열한다. 출시한 펌웨어의 키를 `boards/<보드>/abi/<이미지>.keys`에 넣어 두면, 이런 변경에서 펌웨어의 빌드가 멈춘다.

## 파생 보드

모듈 파일은 보드가 아니라 CPU 종류와 키에 달려 있다. 그래서 바탕 보드용으로 만든 파일이 파생 보드에도 그대로 실린다. 파생 보드에 어떤 장치가 없으면 그 클래스의 함수도 없고, 그것을 쓰는 모듈만 거절된다. 옮기기 전에 확인한다.

```sh
cmake -S . -B build/ref_m3_s-make -G "Unix Makefiles" -DKW_BOARD=ref_m3_s
cmake --build build/ref_m3_s-make --target modhost.sdk -j2
python3 scripts/kwmod.py check --keys build/ref_m3_s-make/images/modhost/sdk/exports.keys --built ../my-modules/sdk/exports.keys ../my-modules/build/lamp_drv.kwm
```

모듈의 크기 한도(`budgets.conf`의 `module:` 줄)와 바탕 보드의 `abi/<이미지>.keys`는 파생 보드가 물려받는다.

## 오류와 할 일

실을 때. 쉘은 글을, 함수는 값을 준다.

| 쉘의 글 | 값 | 뜻과 할 일 |
|---------|----|------------|
| `not a valid module` | `KW_ENOEXEC` | 모듈 파일이 아니거나 잘렸거나 깨졌다. 다시 보낸다 |
| `built for another CPU or module ABI` | `KW_EVERSION` | 다른 CPU 종류나 다른 파일 형식용이다. 이 펌웨어의 SDK로 다시 빌드한다 |
| `module needs a symbol this firmware does not have` | `KW_ENOSYM` | 뒤에 키가 나온다. `kwmod.py check --keys <펌웨어> --built <모듈의 SDK>`가 이름과 이유를 말한다 |
| `out of memory` | `KW_ENOMEM` | 모듈 메모리에 그만한 빈 덩어리가 없다. `lsmod`의 마지막 줄을 본다 |
| `already exists` | `KW_EEXIST` | 같은 이름의 모듈이 실려 있다 |
| `invalid argument` | `KW_EINVAL` | 실을 때: 인자가 스택에 들어가지 않거나 펌웨어에 없는 우선순위다. 내릴 때: 그런 모듈이 없다 |
| `busy` | `KW_EBUSY` | 내릴 때: 누가 쓰고 있거나 `exit()`가 없는 드라이버다. 싣는 중이면 `init()`이 돌려준 값이다 |
| `timeout` | `KW_ETIMEOUT` | 스레드나 작업이 끝나지 않았다. `lsmod`에 `stuck`으로 남고, 다음 `rmmod`가 이어서 한다 |

빌드할 때. `kwmod:`로 시작하는 줄이다.

| 메시지 | 할 일 |
|--------|-------|
| `is not exported by this firmware` | `KW_IMPORTED()`로 묻는 함수에 `weak`가 없거나 이름이 틀렸다 |
| `which … does not have: always absent` | 알림이다. `weak` 함수가 이 펌웨어에 없다. 이름이 맞는지만 본다 |
| `is exported as data but called as a function` | 선언이 틀렸다. 펌웨어의 헤더를 쓴다 |
| `no KW_MODULE() or KW_APP()` | 소스에 넣거나, `main()`이면 `KIND app STACK <바이트>`를 준다 |
| `the module describes itself with KW_MODULE() or KW_APP()` | `KIND app`과 `STACK`을 지운다 |
| `more than one KW_MODULE() or KW_APP()` | 모듈 하나에 하나다 |
| `init(), exit() and main() must be functions of the module` | 펌웨어의 함수를 그대로 쓰지 말고 모듈의 함수로 감싼다 |
| `the module name needs 1 to 15 printable characters` | 이름을 줄인다. `KIND app`이면 타깃의 이름이다 |
| `a multiple of 16 from 256 to 262128 is needed` | 스택 크기를 고친다 |
| `the firmware has 0 to` | 우선순위(`PRIO`)가 펌웨어의 `KW_CFG_PRIO_LEVELS`보다 작아야 한다. 숫자가 클수록 덜 급하다 |
| `alignment … is not supported` | 정렬은 32바이트까지다. DMA 버퍼는 펌웨어의 풀에서 얻는다 |
| `address of an import formed by code` | `KW_IMPORT_ADDR()`나 `KW_IMPORT_DATA()`를 쓴다 |
| `unsupported relocation type` | 줄에 적힌 컴파일러 옵션 때문이다. SDK의 플래그에 옵션을 더하지 않는다 |
| `compiled for another CPU than` | 다른 CPU용으로 컴파일한 오브젝트나 라이브러리가 섞였다 |
| `would not load` | `check`의 결론이다. 앞의 줄들이 이유다 |
| `this firmware does not export it` | 그 묶음이나 장치가 없는 펌웨어다. 없어도 되는 함수면 `weak`로 선언한다 |
| `declared in another way here` | 선언이나 구조체, `const` 값이 바뀌었다. 뒤에 두 선언의 다른 자리가 나온다. 새 SDK로 다시 빌드한다 |

링커의 `undefined reference to`는 펌웨어가 내보내지 않는 함수를 부른 것이다. `kw_soc.h: No such file or directory`는 모듈이 칩의 헤더를 쓰려 한 것이다.

## 크기

| 항목 | 바이트 |
|------|--------|
| 파일의 머리와 CRC | 44 |
| 펌웨어 함수를 부르는 함수마다, 부르는 이름마다 | RAM 4, 파일 6 |
| 모듈의 RAM: 이미지, bss 말고 | 드라이버 48, 프로그램 208과 스택 |
| 펌웨어: 내보내는 이름마다 | 8 |

예제의 크기는 [SIZES.md](SIZES.md)의 "Loadable modules"에 있다. 트리 안에서 빌드한 모듈은 보드의 `budgets.conf`에 있는 `module:` 한도와 CPU에 없는 명령어를 함께 검사한다.
