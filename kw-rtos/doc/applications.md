# 애플리케이션 작성 안내서

애플리케이션은 커널, 장치, 파일 시스템의 함수를 **그대로 부른다.** 사이에 파일 디스크립터도, `errno`도, 표도 없다. 결과는 반환값이고, 오류 코드는 `KW_E...`다. POSIX 층은 없다.

- [첫 애플리케이션](#첫-애플리케이션)
- [소스 하나, 빌드 두 가지](#소스-하나-빌드-두-가지)
- [끝내기와 종료 코드](#끝내기와-종료-코드)
- [글자 출력](#글자-출력)
- [장치 쓰기](#장치-쓰기)
- [무엇을 무엇으로 하나](#무엇을-무엇으로-하나)
- [크기와 비용](#크기와-비용)

## 첫 애플리케이션

`samples/native/hello.c` 전체다.

```c
#include <kw/app.h>
#include <kw/drivers/serial.h>

static int hello_main(int argc, char **argv)
{
    const struct kw_device *con = kw_console_dev();

    if (con == NULL || kw_dev_get(con) != KW_OK)        /* 콘솔이 없거나 준비되지 않았다 */
        return 1;
    (void)kw_printf("%s: %d argument(s), up %lu ms\n", argv[0], argc - 1, (unsigned long)kw_uptime_ms());
    kw_dev_put(con);
    return 0;
}
KW_APP("hello", 1, hello_main, 1024, KW_PRIO_LOWEST / 2);
```

`KW_APP(이름, 버전, main 함수, 스택 바이트, 우선순위)`는 소스 파일 하나에 한 번 쓴다. 이름은 1~15자이고 `argv[0]`이 된다. 스택은 256~65520바이트, 16의 배수다. 틀린 값은 컴파일되지 않는다.

## 소스 하나, 빌드 두 가지

**펌웨어에 넣기.** 이미지의 `SOURCES`에 파일을 더한다. 애플리케이션을 시작하는 쪽은 `samples/native/main.c`처럼 첫 스레드에서 `kw_dev_init(1)` 다음에 `kw_apps_start()`를 한 번 부른다. 이미지에 든 모든 `KW_APP()`이 저마다의 스레드에서 돈다. `argc`는 1이다.

```cmake
kw_add_image(native COMPONENTS kernel work arch arch_kernel arch_common soc board boot libc crc fmt print err
             SOURCES main.c hello.c)
```

**프로그램 파일(`.kwm`)로 만들기.** 같은 소스를 `kw_add_module()`에 준다. 펌웨어는 프로그램이 쓸 함수의 그룹을 `EXPORTS`로 내보낸다. 실행은 쉘의 `insmod`, `run`이나 `kw_mod_load()`다.

```cmake
kw_add_image(native_mod COMPONENTS ... module shell libgcc SOURCES main.c CONFIG KW_CFG_MODULES=1 KW_CFG_SHELL=1
             EXPORTS kernel ipc libc device serial text module)
kw_add_module(hello_app FIRMWARE native_mod SOURCES hello.c)
```

소스에 `#if`는 필요 없다. 프로그램 파일은 SDK의 헤더와 컴파일러 자체 헤더만 본다. SDK에 없는 `<stdio.h>`를 넣으면 컴파일되지 않고, 내보내지 않은 함수를 부르면 파일이 만들어지지 않는다.

| 그룹 | 내용 |
|---|---|
| `kernel`, `ipc` | 스레드, 시간, 세마포어, 뮤텍스, 이벤트, 타이머 / 큐, 메시지 큐, 파이프, 풀, 힙 |
| `text` | `kw_printf` `kw_serial_printf` `kw_snprintf`와 `v` 형태, `kw_vprint` `kw_vfmt` `kw_err_text` |
| `device`, `serial`, `i2c`, ... | 장치 찾기와 참조, 클래스마다 한 그룹 |
| `fs`, `libc`, `module` | 파일과 디렉터리 / `mem*` `str*` `strtol` `atoi` / `kw_app_exit` |

## 끝내기와 종료 코드

- main 함수의 반환값이 종료 코드다. 깊은 곳에서는 `kw_app_exit(코드)`로 끝낸다. 다른 스레드가 부르면 그 스레드만 끝난다.
- 읽는 쪽: 펌웨어의 애플리케이션은 `kw_app_result("hello")` (끝나기 전에는 `KW_APP_RUNNING`), 프로그램 파일은 `kw_mod_wait("hello", &code, 제한 시간)`.
- **가져온 것은 소스가 돌려준다**: 장치 참조, 열린 파일, 타이머, 스레드. 프로그램 파일을 언로드하면 로더가 남은 것을 거두지만, 그것은 강제 종료와 폴트에 대비한 그물이다. 펌웨어에 넣은 애플리케이션 뒤는 아무도 치우지 않는다.
- 언제든 강제로 끝낼 수 있어야 하는 프로그램은 `kw_mutex_t` 대신 `kw_sem_t`로 잠근다. 뮤텍스를 쥔 채 죽은 스레드는 프로그램을 메모리에 붙들어 둔다.

## 글자 출력

| 함수 | 어디로 |
|---|---|
| `kw_printf(fmt, ...)` | 콘솔. 콘솔이 없는 보드에서는 `KW_ENODEV` |
| `kw_serial_printf(dev, fmt, ...)` | 직렬 장치 |
| `kw_snprintf(buf, size, fmt, ...)` | 버퍼. C의 `snprintf()`와 같다 |
| `kw_vprint(put, ctx, fmt, ap)` | 내가 만든 함수. 최대 32자씩 받는다. `\n`을 바꾸지 않는다 |

- 앞의 둘은 `\n`을 CR LF로 보낸다. `kw_serial_write()`는 바이트를 그대로 보낸다. 서식 없는 글은 `kw_serial_write_text()`로 보내면 CR LF가 된다.
- **스레드의 출력 한 번은 한 덩어리다.** 두 스레드가 동시에 `kw_printf()`를 불러도 줄이 섞이지 않는다. 그 사이에 직접 부른 `kw_serial_write()`는 끼어들 수 있다.
- 출력하는 중에 프로그램을 언로드하면 그 줄을 끝까지 쓴 다음에 끝난다. `%s`에 잘못된 포인터를 준 스레드가 폴트로 끝나도(`KW_FAULT_KILL_THREAD`) 줄 잠금은 풀리고 다른 스레드의 출력은 계속된다.
- 스레드는 전송 링이 차면 기다린다. 인터럽트 핸들러, 부팅 코드, 인터럽트를 막은 코드에서는 잠금 없이 폴링으로 보낸다. 핸들러 스택을 약 400바이트 쓰므로 `KW_CFG_HANDLER_STACK_SIZE`를 512보다 크게 잡는다. 폴트 핸들러에서는 부르지 않는다.
- 실수는 컴파일러가 찾는다. Arm에서 `uint32_t`는 `unsigned long`이므로 `%lu`나 `<inttypes.h>`의 `PRIu32`를 쓴다. 부동소수점 변환은 없다. 변환 목록은 `include/kw/fmt.h`에 있다.
- `kw_printf()`만 부르는 스레드가 Cortex-M3에서 스택 320바이트를 쓴다(저장한 레지스터 포함). 출력하는 스레드에는 512바이트부터 준다.

## 장치 쓰기

```c
const struct kw_device *port = kw_dev_find("uart1");    /* 디바이스트리의 별명 */

if (port == NULL || kw_dev_get(port) != KW_OK)          /* 쓰는 동안 드라이버가 사라지지 않는다 */
    return 1;
(void)kw_serial_write(port, "AT\r\n", 4);
n = kw_serial_read(port, buf, sizeof buf, KW_MS(100));  /* 받은 수, 또는 KW_ETIMEOUT 같은 오류 */
kw_dev_put(port);
```

장치에는 경로도 `ioctl()`도 없다. 클래스마다 자기 함수가 있다: `include/kw/drivers/<클래스>.h`.

## 무엇을 무엇으로 하나

| 할 일 | 함수 |
|---|---|
| 스레드 | `kw_thread_create` `_join` `_exit` `_yield` (객체와 스택은 내 것) |
| 끝내기 | main에서 반환, `kw_app_exit` |
| 시간 | `kw_uptime_ms`, `kw_thread_sleep(KW_MS(n))` |
| 잠금 | `kw_mutex_*` (우선순위 상속), `kw_sem_*`, `kw_cond_*` |
| 메시지 | `kw_msgq_*`, `kw_queue_*`, `kw_pipe_*` |
| 비동기 이벤트 | `kw_evt_*`, `kw_thread_notify`, `kw_timer_*`, 수신 콜백 |
| 메모리 | 정적 객체, 내 배열 위의 `kw_pool_*`와 `kw_heap_*`. `KW_CFG_SYS_HEAP=1`인 펌웨어에는 `kw_malloc()`, `kw_free()`도 있다 |
| 파일 | `kw_fs_open(kw_fs_root(), &file, ...)`, `_read` `_write` `_close` ... |
| 콘솔 | `kw_console_dev()`에 `kw_serial_write` `_write_text` `_read` |
| 서식 있는 글 | `kw_printf`, `kw_serial_printf`, `kw_snprintf` |
| 문자열, 숫자 | `mem*` `str*` `strtol` `atoi`, `<ctype.h>` (C의 이름 그대로) |
| 장치 | `kw_dev_find`, 클래스 함수 |
| 오류 설명 | `kw_err_text(코드)` |

## 크기와 비용

Cortex-M3, GCC 13.3 `-Os`. 명령어 수는 QEMU `mps2-an385`에서 센 것이다 (`ctest -R qemu.native_cost`). 사이클은 `scripts/kwemu`의 Cortex-M3 모델 값으로 (`ctest -R emu.print`), 무대기 메모리 기준이다. 실제 칩에서 잰 값은 없다. 두 시험이 상한을 지킨다.

| 항목 | 값 |
|---|---|
| `kw_vfmt()` | 676 B |
| `kw_vprint()` / `kw_snprintf()`와 `kw_vsnprintf()` | 94 B / 94 B |
| `kw_printf()`, `kw_serial_printf()`와 `v` 형태 / `kw_serial_write_text()` / 줄 잠금 | 106 B / 134 B / 48 B |
| 애플리케이션 시작과 종료 / 애플리케이션 하나 | 154 B / 상수 24 B, RAM 164 B와 스택 |
| `hello_app.kwm` | 178 B, 그중 실행 이미지 120 B |
| 이미지 `native` 전체 (보드 `qemu_m3`, 커널과 직렬 드라이버 포함) | 코드와 상수 11.1 KB, RAM 3.5 KB |
| `kw_printf("%d\n", 12345)`, `kw_serial_write()`의 몫 제외 | 645 명령어 (줄 잠금 85 포함), 스택 228 B |
| 같은 호출에서 `kw_serial_write_text()`와 줄 잠금의 몫 제외 | 740 사이클 (M0: 903) |
| `kw_snprintf(buf, 64, "%d", 12345)` | 350 명령어, 561 사이클 (M0: 692), 스택 144 B |

이미지, 내보내기 표, SDK, 프로그램 파일에 POSIX 이름이 없는지는 `ctest -R qemu.native_names`가 확인한다.
