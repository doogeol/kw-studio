# 직렬 포트와 콘솔

UART를 쓰는 응용, 콘솔로 출력하는 코드, UART 드라이버를 쓰는 사람을 위한 문서다. 함수마다의 인자, 반환값, 부를 수 있는 곳은 헤더의 주석에 있다. 드라이버 일반은 [드라이버 작성 안내서](drivers.md)를 본다.

- [무엇을 쓸까](#무엇을-쓸까)
- [콘솔](#콘솔)
- [포트 읽고 쓰기](#포트-읽고-쓰기)
- [링 버퍼](#링-버퍼)
- [드라이버](#드라이버)
- [시험](#시험)

## 무엇을 쓸까

| 하고 싶은 일 | 쓸 것 |
|---|---|
| 어디서나(부팅 중, 처리기, 스레드) 콘솔에 글자 내보내기 | `kw_console_puts()`, `kw_console_write()` (`kw/console.h`) |
| 오류 처리기에서 콘솔에 기록 내보내기 | `kw_fault_print(info, kw_console_fault_putc, NULL)`, 끝나면 `kw_console_fault_end()` |
| 서식 있는 글 (줄이 섞이지 않는다) | `kw_printf()`, `kw_serial_printf()` (`kw/fmt.h`, [애플리케이션 안내서](applications.md#글자-출력)) |
| 서식 없는 글, `\n`을 CR LF로 | `kw_serial_write_text()` (`kw/drivers/serial.h`) |
| 콘솔 장치 (모듈에서도) | `kw_console_dev()` (`kw/drivers/serial.h`) |
| 다른 스레드의 줄과 섞이지 않는 한 줄 | `kw_serial_write_atomic()` (`kw/drivers/serial.h`) |
| 포트에 쓰기, 읽기 | `kw_serial_write()`, `kw_serial_read()` |
| 바이트가 올 때마다 처리기에서 받기 | `kw_serial_set_rx_callback()` |
| 직렬 포트 위의 셸 | `kw_shell_serial_io()` (`kw/serial_shell.h`) |
| 적재된 모듈에서 | `kw_dev_find("uart0")`으로 찾은 장치에 `kw_serial_*()`. `kw/console.h`는 펌웨어의 것이라 모듈이 쓰지 못한다 |

## 콘솔

보드의 디바이스트리가 정한다. `main()`이 `kw_dev_init(0)`을 부르면 스케줄러가 돌기 전에 켜진다.

```dts
chosen { stdout-path = &uart0; };
```

```c
#include <kw/console.h>
#include <kw/device.h>

int main(void)
{
    kw_kernel_init();
    (void)kw_dev_init(0);
    kw_console_puts("hello\n");
```

`stdout-path`가 없는 보드에서는 콘솔 함수가 모두 빈 인라인 함수다. `#ifdef` 없이 같은 소스를 쓴다. 출력은 송신 FIFO에 자리가 날 때까지 돌면서 기다리고, 20밀리초 동안 자리가 없으면 버린다. `\n`을 `\r\n`으로 바꾸지 않는다.

`kw_console_fault_putc()`는 잠금을 잡지 않는다. 오류가 난 코드가 그 잠금을 쥐고 있을 수 있기 때문이다. 시스템이 계속 돈다면(`KW_FAULT_KILL_THREAD`) `kw_console_fault_end()`를 부른다. `samples/smp_demo`의 `kw_fault_hook()`이 그 예다.

## 포트 읽고 쓰기

- `kw_serial_read()`는 한 바이트라도 있으면 있는 만큼 들고 바로 돌아온다.
- `kw_serial_write()`는 16바이트까지 한 덩어리다. 두 스레드가 더 긴 글을 쓰면 16바이트 경계에서 섞일 수 있다. 줄이 온전해야 하면 두 스레드 모두 `kw_serial_write_atomic()`을 쓴다.
- 처리기 안이나 인터럽트를 막은 곳에서도 `kw_serial_write()`를 쓸 수 있다. 링이 가득하면 링의 내용을 먼저 내보내고 자기 바이트를 내보낸다. 순서가 바뀌거나 잃는 것은 없지만 그동안 돈다.
- 수신 콜백이 있는 동안 `kw_serial_read()`는 `KW_EINVAL`이다. 콜백은 모든 처리기가 나누어 쓰는 작은 스택에서 돈다. 적어 두고 바로 돌아온다.
- `kw_serial_configure()`는 그때까지 쓴 바이트가 모두 나갈 때까지, 길어야 100 ms 기다린 뒤에 설정을 바꾼다. 그동안 다른 스레드의 `kw_serial_write()`는 기다렸다가 새 설정으로 나간다. 송신 링이 없으면 FIFO가 가득 찼을 때부터 기다리고, 그 전에 FIFO에 들어간 바이트는 옛 설정으로 나간다. 하드웨어 FIFO에 남아 있던 받은 바이트는 사라진다.
- 포트가 절전에 들어가면 기다리던 스레드는 `KW_ENODEV`를 받는다. 깨어난 뒤에는 마지막으로 정한 설정과 콜백이 그대로다.

## 링 버퍼

| 옵션 | 0일 때 | 켜면 |
|---|---|---|
| `KW_CFG_SERIAL_RX_RING` | 읽는 스레드가 틱마다 하드웨어 FIFO를 본다. FIFO보다 많이 오면 잃는다 | 처리기가 받아 둔다. `probe`부터 받으므로 아무도 읽지 않는 동안 온 것도 링만큼 남는다 |
| `KW_CFG_SERIAL_TX_RING` | 쓰는 스레드가 FIFO에 자리가 날 때까지 돈다 | 링에 넣고 돌아온다. 링이 가득하면 스레드가 잠든다 |

크기는 0 또는 2의 거듭제곱이고 모든 포트가 같다. 비용은 [옵션 표](OPTIONS.md)에 있다. 잃은 바이트와 깨진 바이트의 수는 `kw_serial_get_stats()`가 알려 준다.

## 드라이버

드라이버는 버퍼와 FIFO 사이에서 바이트를 옮기기만 한다. 잠금, 링, 콜백, 기다리기는 클래스 코어(`drivers/serial/serial_core.c`)의 것이다. `drivers/serial/xuart.c`가 본보기다. 이 UART는 지어낸 것이다.

| 드라이버가 만드는 것 | 지킬 것 |
|---|---|
| `struct <driver>_data` | 첫 멤버가 `struct kw_serial_port` |
| `fifo_fill`, `fifo_read`, `configure` | 필수. 포트 잠금 안에서 불린다. 기다리지 않는다. 바이트마다 상태를 보고 옮긴다 |
| `rx_irq`, `tx_irq`, `tx_idle` | 셋 다 있거나 셋 다 없다. 없으면 링과 콜백과 `kw_serial_flush()`가 없다 |
| `probe` | 클록을 켜고 `kw_serial_port_init()` |
| `isr` | 받은 것이 있으면 `kw_serial_rx_service()`, 자리가 있으면 `kw_serial_tx_service()`. 잠금을 잡지 않는다 |
| `suspend`, `remove` | 먼저 `kw_serial_port_stop()`. 돌아온 뒤에는 처리기도 스레드도 하드웨어를 건드리지 않으므로 클록을 끌 수 있다. 그 뒤에 절전을 거절하면 안 된다 |
| `resume` | 클록을 켜고 `kw_serial_port_resume()` |

하드웨어가 "자리가 있다"가 아니라 "자리가 났다"는 순간만 알리는 UART도 있다. 그런 드라이버의 `tx_irq(dev, 1)`은 인터럽트를 켠 뒤 `kw_serial_tx_start()`를 불러 링의 첫 바이트를 직접 내보낸다. 받는 쪽도 같다. "받은 것이 있다"가 아니라 "바이트가 왔다"는 순간만 알리는 UART의 `rx_irq(dev, 1)`은 이미 와 있는 바이트가 있으면 `kw_serial_rx_start()`로 처리기를 한 번 부르게 하고, 처리기는 요청만이 아니라 수신 버퍼의 상태도 본다. `drivers/serial/cmsdk_uart.c`가 그 예이고, 이 UART는 지어낸 것이 아니라 Arm의 Cortex-M System Design Kit에 있는 것이다. `qemu_*` 보드의 콘솔이다([qemu.md](qemu.md)).

`drivers/serial/stm32_usart.c`는 STM32F2의 USART 드라이버다(8비트, 패리티, 정지 비트 1개나 2개, 흐름 제어 없음). 요청이 상태 그대로라 `rx_irq`와 `tx_irq`는 비트 하나만 바꾼다. 다른 점은 넘침이다. 이 하드웨어는 잃은 바이트 **앞의** 바이트에 넘침을 표시하고, 때로는 받은 바이트 없이 넘침만 남긴다. 그때 드라이버는 `DR`을 읽어 요청을 끝내고 다음 바이트에 `KW_UART_RX_OVERRUN`을 붙인다. USART의 클록과 핀은 보드의 클록 함수가 켠다. 보드 `netduino2`의 콘솔이다.

칩의 특정 판에만 있는 결함은 바인딩의 플래그로 적고 드라이버는 `cfg->flags`를 본다. `kw,erratum-tx-stall`이 그 예다.

## 시험

`tests/models/xuart_model.c`가 하드웨어를, `tests/drivers/serial/`이 시험을 담는다. `serial_bench.h`에 선 반대편의 함수(`feed()`, `take_all()`)가 있다. 새 UART 드라이버는 모델 하나와 디바이스트리 오버레이로 같은 시험을 돌릴 수 있다.

```sh
ctest --test-dir build/host-make -R 'drv_serial|model_xuart|serial_'
```
