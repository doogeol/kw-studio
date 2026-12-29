# 드라이버 안내서: 쓰기와 만들기

장치를 쓰는 사람은 [클래스를 쓰는 법](#클래스를-쓰는-법)만 읽으면 된다. 나머지는 장치 드라이버를 새로 쓰거나 고치는 사람을 위한 것이다. 함수 하나하나의 자세한 계약(인자, 반환값, 부를 수 있는 곳)은 헤더의 주석에 있다. 이 문서는 전체 구조, 지켜야 할 규칙과 그 이유, 처음부터 끝까지 이어지는 예제 하나를 다룬다.

- [구조](#구조)
- [클래스를 쓰는 법](#클래스를-쓰는-법)
- [헤더](#헤더)
- [장치의 일생](#장치의-일생)
- [규칙](#규칙)
- [클래스의 틀](#클래스의-틀)
- [완전한 예제](#완전한-예제)
- [버스 위의 장치](#버스-위의-장치)
- [I2C 타깃](#i2c-타깃)
- [기다리기와 잠금](#기다리기와-잠금)
- [DMA 버퍼](#dma-버퍼)
- [DMA 컨트롤러를 쓰는 드라이버](#dma-컨트롤러를-쓰는-드라이버)
- [모듈로 싣는 드라이버](#모듈로-싣는-드라이버)
- [파생 칩과 보드](#파생-칩과-보드)
- [호스트에서 시험하기](#호스트에서-시험하기)
- [자주 하는 실수](#자주-하는-실수)

## 구조

```
디바이스트리 (.dts) + 바인딩 (.json)
        |  빌드할 때 생성
        v
struct kw_device  --api-->  struct kw_<class>_ops <driver>_api      클래스의 연산: 부를 때 거치는 유일한 표
   cfg  (const)   --drv-->  struct kw_driver kw_drv_<driver>       장치의 일생: isr, probe, remove, suspend, resume
   data (RAM)
   state
```

- **장치**(`struct kw_device`)는 하드웨어 하나다. 디바이스트리에서 만들어지며, 레지스터 주소와 클록 같은 설정(`cfg`)은 상수, 상태(`data`)는 0으로 채운 RAM이다. 실행 중에 디바이스트리를 읽는 코드는 없다.
- **드라이버**(`struct kw_driver`)는 같은 종류의 하드웨어를 다루는 코드 하나다. 이름은 `kw_drv_<driver>`다.
- **클래스**는 쓰는 쪽에서 본 기능(`serial`, `i2c`, `watchdog` ...)이다. 쓰는 쪽은 장치와 클래스 함수만 알고 드라이버 이름은 모른다.
- **장치 종류를 확인한 뒤 연산 표를 사용한다.** 예를 들어 `kw_flash_read()`는 등록된 플래시인지 검사한 다음 `dev->api->read(dev, ...)`로 드라이버를 부른다. 펌웨어에서 직접 지정한 장치는 컴파일러가 이 검사를 상수로 처리할 수 있다. 표가 장치에 달려 있으니 한 클래스에 드라이버가 여럿이어도 장치마다 자기 드라이버로 간다. 모든 장치에 공통인 open, read, write, ioctl은 없다.
- **드라이버 코어**(`drivers/core/`)는 정해진 순서로 장치를 켜고, 인터럽트 선을 켜고 끄고, 절전과 모듈 드라이버의 등록을 맡는다.

`KW_CFG_DRIVER_MODEL=0`은 드라이버가 없는 작은 펌웨어를 위한 스위치다. 그러면 드라이버 코어, 장치, `kw_drv_wait()`가 모두 빠진다. 드라이버와 클래스 헤더의 형태는 하나뿐이고, 이 옵션에 맞춘 다른 형태는 없다.

## 클래스를 쓰는 법

애플리케이션, 서브시스템, 다른 드라이버가 장치를 쓰는 길이다. 드라이버를 쓸 사람만 있다면 [헤더](#헤더)로 넘어가도 된다.

**앱에서 장치 고르기.** `<kw/typed.h>`를 포함하면 클래스마다 다른 C11 타입을 쓸 수 있다. [플래시 읽기 예제](examples/flash_read.c)는 `ref_m3`에서 NOR의 `0x1000` 바이트 위치부터 16바이트를 읽는다.

| 장치를 정하는 시점 | `kw_flash_t`를 얻는 식 | 잘못 선택했을 때 |
|---|---|---|
| 펌웨어 빌드 | `KW_HANDLE(NOR0)` | `KW_HANDLE(UART0)`을 플래시 인자에 넣으면 컴파일 실패 |
| 실행 중, 모듈 포함 | `kw_flash_find(name)` | 이름이 없거나 다른 종류이면 `.slot == 0` |
| 실행 중, 보드에서 정한 NOR0만 허용 | `kw_flash_bind(KW_HANDLE(NOR0), kw_dev_find(name))` | 같은 종류인 NOR1도 거부 |

이름은 [보드의 별칭](devicetree.md#aliases)이다. `KW_HANDLE`은 보드가 정해진 펌웨어에서만 쓴다. 모듈은 이름으로 찾는다. 핸들을 얻어도 참조 수는 바뀌지 않는다. `kw_dev_get()`이 성공한 다음에만 장치를 쓰고, 읽기가 실패해도 반드시 `kw_dev_put()`으로 한 번 반납한다.

핸들은 장치 목록에서의 순서를 1부터 세어 1바이트에 저장한다. `kw_flash_t[16]`은 16바이트다. 포인터 16개는 32비트 CPU에서 64바이트다. 개별 지역 변수의 스택 사용량은 정렬과 최적화에 따라 달라진다. 펌웨어를 바꾸면 순서도 바뀔 수 있으므로 핸들을 파일이나 플래시에 저장하지 않는다.

같은 종류의 장치 수에 따라 주소를 확인하는 방식이 달라진다. 6개 이하면 장치 주소를 직접 비교한다. 7개부터는 공용 함수가 기존 `kw_devices` 목록에서 포인터를 찾고 그 자리에 있는 `kw_dev_class`를 검사한다. 등록되지 않은 포인터는 역참조하지 않는다. 장치 구조체에 필드를 추가하지 않으며 클래스별로 포인터 배열을 복제하지 않는다.

**반복 호출 비용.** 고정된 장치는 `KW_HANDLE(NOR0)`처럼 지정한다. 최적화 빌드는 고정된 슬롯을 장치 주소로 바꿀 수 있다. 동적 핸들을 보관하면 이름 조회를 줄이지만 클래스 호출의 주소 확인은 남는다. 장치가 많은 보드에서는 공용 함수가 장치 목록 뒤쪽까지 순회할 수 있다. 마감이 짧은 경로에서는 장치 선택을 미리 끝내고 실제 보드의 최악 실행 시간을 확인한다.

예제의 `read16()`은 `kw_flash_unwrap()`으로 슬롯과 장치 종류를 먼저 확인한다. 참조를 얻고 반납할 때는 같은 포인터를 사용하며 `kw_flash_read()`에는 처음 받은 플래시 핸들을 전달한다.

핸들을 여러 번 쓸 때는 이름 조회 결과를 보관하고 장치를 사용하는 동안만 참조를 유지한다. `kw_dev_get()`에 실패했다면 `kw_dev_put()`을 호출하지 않는다. `kw_shell_serial_io()`와 `kw_i2c_port_bind()`는 장치 종류가 맞지 않으면 설정을 바꾸기 전에 거부한다. `kw_sup_start(kw_watchdog_find(name), ms)`에서 잘못된 핸들은 `KW_EINVAL`이다. 워치독 없이 감시하려면 `kw_sup_start(NULL, ms)`로 명시한다.

[호출 경로 측정표](generated/paths.md)에서 `kw_flash_read 16 B`의 고정 포인터와 `fixed`(고정 핸들), `pointer`(이미 찾은 포인터)와 `handle`(이미 찾은 핸들)을 각각 비교할 수 있다. 이름 조회와 참조 획득·반납은 읽기 시간에 포함되지 않는다.

**기존 포인터 호출.** `KW_DT_ALIAS_NOR0`, `KW_DT_CONSOLE`, `&kw_dev_uart1`과 `kw_dev_find_class("nor0", KW_CLASS_FLASH)`도 계속 쓸 수 있다. 핸들은 범위와 클래스를 먼저 검사한다. 드라이버를 부르기 전에는 포인터가 해당 클래스의 등록 장치를 가리키는지 검사한다. 같은 클래스의 서로 다른 장치는 둘 다 유효하므로 정해진 대상만 허용할 때는 위의 `bind` 예를 쓴다. 삭제나 쓰기 범위도 제한하려면 보드에 등록한 파티션을 사용한다.

**결과.** 모든 함수가 성공이면 `KW_OK`나 개수, 실패면 음수를 돌려준다. `KW_ENODEV`는 "준비되지 않았다"이다. 아직 `kw_dev_init()` 앞이거나, `probe`가 실패했거나, 절전 중이다. 준비되지 않은 장치를 불러도 멈추거나 폴트가 나지는 않는다.

| 클래스 | 헤더 | 쓰는 함수 | 부를 수 있는 곳 | 한 번에 지켜지는 단위 |
|--------|------|-----------|-----------------|----------------------|
| clock | `kw/drivers/clock.h` | `kw_clk_enable()`, `kw_clk_disable()`, `kw_clk_get_rate()`, `kw_clk_set_rate()`. 켜고 끄는 것은 드라이버의 일이다 | any | 호출 하나. 켠 수를 센다 |
| serial | `kw/drivers/serial.h`, 콘솔은 `kw/console.h`, 형식 있는 글자는 `kw/fmt.h` | `kw_serial_read()`, `kw_serial_write()`, `kw_serial_write_atomic()`, `kw_printf()` | 읽기: thread. 쓰기: any | `kw_serial_write()`는 16바이트. 줄 전체는 `kw_serial_write_atomic()`과 `kw_printf()` |
| i2c | `kw/drivers/i2c.h` | `kw_i2c_write_read()`, `kw_i2c_write()`, `kw_i2c_read()`, `kw_i2c_transfer()`, `kw_i2c_lock()` | thread, boot | 전송 하나(START부터 STOP). 여럿은 `kw_i2c_lock()` |
| spi | `kw/drivers/spi.h` | `kw_spi_transfer()`, `kw_spi_mem()`, `kw_spi_lock()`, `kw_spi_transfer_held()`. 플래시의 칩 선택은 `KW_EPERM`: 플래시는 아래의 flash로 쓴다 | thread, boot | 칩 선택 한 번. 여럿은 `kw_spi_lock()` |
| spmi | `kw/drivers/spmi.h` | `kw_spmi_read()`, `kw_spmi_write()`, `kw_spmi_update()` | thread, boot | 호출 하나. `update`는 읽기와 쓰기를 함께 |
| flash | `kw/drivers/flash.h` ([설명](spi-flash.md)) | `kw_flash_read()`, `kw_flash_write()`, `kw_flash_erase()` | thread, boot | 읽기는 호출 하나. 긴 쓰기와 지우기는 조각(4 KiB) 사이에 버스를 놓는다 |
| block | `kw/drivers/block.h` ([설명](storage.md)) | `kw_block_read()`, `kw_block_write()` | thread, boot | 없다. 부르는 쪽이 잠근다 |
| mmc | `kw/emmc.h` ([설명](drivers/mmc.md)) | `kw_emmc_read()`, `kw_emmc_write()`, `kw_emmc_sync()` | thread | 호출 하나 |
| timer | `kw/drivers/timer.h` | `kw_hwtimer_read()`, `kw_hwtimer_set_alarm()`, `kw_hwtimer_set_periodic()`, `kw_hwtimer_cancel_alarm()` | any. 취소는 thread, boot, 자기 콜백 | 호출 하나. 알람은 타이머마다 하나 |
| watchdog | `kw/drivers/watchdog.h` | `kw_wdt_start()`, `kw_wdt_feed()`, 먹이는 스레드 `kw_wdt_service_start()` | `feed`: any | 호출 하나 |
| dma | `kw/drivers/dma.h` | 드라이버만 쓴다: [DMA 컨트롤러를 쓰는 드라이버](#dma-컨트롤러를-쓰는-드라이버) | - | - |

파티션이나 파일이 필요하면 flash, block, mmc를 직접 부르지 말고 `kw/storage.h`나 `kw/kw_fs.h`를 쓴다. 어느 저장 장치인지 몰라도 된다.

각 클래스의 가장 흔한 쓰임이다. 이 파일은 시험에서 모든 CPU용으로 컴파일된다.

<!-- file: app/use_classes.c -->
```c
/* The most common use of each class. Every function: a thread that may wait; KW_OK or a negative code. */
#include <kw/device.h>
#include <kw/drivers/flash.h>
#include <kw/drivers/i2c.h>
#include <kw/drivers/serial.h>
#include <kw/drivers/spi.h>
#include <kw/drivers/spmi.h>
#include <kw/drivers/timer.h>
#include <kw/drivers/watchdog.h>
#include <kw/kw.h>
#include "use_classes.h"

/* serial: one line, up to 100 ms between two bytes. Returns its length. */
int read_line(const struct kw_device *uart, char *line, uint32_t size)
{
    uint32_t n = 0;
    int r;

    while (n + 1u < size) {
        r = kw_serial_read(uart, &line[n], 1, KW_MS(100));      /* 1 or more; 0 never comes */
        if (r < 0)
            return r;
        if (line[n] == '\n')
            break;
        n++;
    }
    line[n] = 0;
    return (int)n;
}

/* i2c: a register of 16 bits, high byte first. */
int read_sensor(const struct kw_device *bus, uint16_t addr, uint8_t reg, uint16_t *value)
{
    uint8_t in[2];
    int r = kw_i2c_write_read(bus, addr, &reg, 1, in, sizeof in);

    if (r == KW_OK)
        *value = (uint16_t)(in[0] << 8 | in[1]);
    return r;                                                   /* KW_ENODEV: also "nobody answers at this address" */
}

/* spi: a command and its answer in one chip-select cycle. */
int read_id(const struct kw_device *bus, uint8_t cs, uint8_t id[3])
{
    const struct kw_spi_config cfg = { .hz = 10000000u, .mode = KW_SPI_MODE_0, .bits = 8, .cs = cs };
    const uint8_t command = 0x9Fu;
    const struct kw_spi_buf bufs[] = { { .tx = &command, .len = 1 }, { .rx = id, .len = 3 } };

    return kw_spi_transfer(bus, &cfg, bufs, 2);
}

/* spmi: two bits of a register; nobody else gets in between the read and the write. */
int set_mode(const struct kw_device *bus, uint8_t sid, uint8_t mode)
{
    return kw_spmi_update(bus, sid, 0x0045u, 0x03u, mode);
}

/* flash: a sector is erased, then written. A power cut in between leaves it empty. */
int replace_sector(const struct kw_device *flash, uint32_t off, const void *data, uint32_t len)
{
    int r = kw_flash_erase(flash, off, 4096u);

    return r == KW_OK ? kw_flash_write(flash, off, data, len) : r;
}

/* timer: a semaphore after `us` microseconds, finer than the tick. */
static void alarm(void *arg)
{
    (void)kw_sem_give((kw_sem_t *)arg);                         /* the interrupt handler of the timer */
}

int wait_us(const struct kw_device *timer, uint32_t us, kw_sem_t *sem)
{
    uint32_t now = kw_hwtimer_read(timer);
    int r = kw_hwtimer_set_alarm(timer, now + kw_hwtimer_us_to_counts(timer, us), alarm, sem);

    return r == KW_OK ? kw_sem_take(sem, KW_FOREVER) : r;
}

/* watchdog: started once, then fed from the loop whose life it proves. */
int guard(const struct kw_device *wdt, int (*round)(void))
{
    int r = kw_wdt_set_timeout(wdt, 2000);

    if (r == KW_OK)
        r = kw_wdt_start(wdt);
    while (r == KW_OK) {
        r = round();
        if (r == KW_OK)
            r = kw_wdt_feed(wdt);
    }
    return r;                                                   /* nobody feeds any more: the chip resets */
}
```

<!-- file: app/use_classes.h -->
```c
#ifndef USE_CLASSES_H
#define USE_CLASSES_H

#include <kw/device.h>
#include <kw/kw.h>

int read_line(const struct kw_device *uart, char *line, uint32_t size);
int read_sensor(const struct kw_device *bus, uint16_t addr, uint8_t reg, uint16_t *value);
int read_id(const struct kw_device *bus, uint8_t cs, uint8_t id[3]);
int set_mode(const struct kw_device *bus, uint8_t sid, uint8_t mode);
int replace_sector(const struct kw_device *flash, uint32_t off, const void *data, uint32_t len);
int wait_us(const struct kw_device *timer, uint32_t us, kw_sem_t *sem);
int guard(const struct kw_device *wdt, int (*round)(void));

#endif /* USE_CLASSES_H */
```

### 두 스레드가 한 장치를 쓸 때

돌아가는 예제가 `samples/two_users`다. 스레드 하나는 SPI 플래시에 기록을 쓰고, 다른 하나는 그것을 읽어 콘솔에 찍는다. 콘솔은 둘 다 쓴다.

- **호출 하나는 드라이버가 지킨다.** 위 표의 "한 번에 지켜지는 단위" 안에서는 다른 스레드가 끼어들지 않는다. 지우기가 도는 동안 읽으러 온 스레드는 칩이 끝날 때까지 잠들어 기다린다. 스레드마다 따로 잠금을 둘 필요도, 누가 함께 쓰는지 알 필요도 없다.
- **여러 호출이 한 덩어리면 쓰는 쪽이 지킨다.** 지운 뒤 쓰기 전의 자리는 0xFF이고, "가장 새 기록은 여기"라는 변수는 플래시보다 늦게 바뀐다. 드라이버는 이 관계를 모른다. 예제의 `log_lock`이 그것을 지킨다.
- 버스에는 덩어리를 위한 잠금이 따로 있다. `kw_i2c_lock()`과 `kw_spi_lock()`은 같은 버스의 **다른 장치를 쓰는 스레드까지** 막는다. 쥐고 있는 동안 오래 자지 않는다. SPI에서는 쥔 동안 `kw_spi_transfer_held()`를 부르면 잠금을 다시 거치지 않는다.
- 자기 잠금을 잡은 채로 드라이버를 부르는 것은 괜찮다. 반대로 드라이버가 부르는 콜백(수신, 알람, DMA 완료) 안에서는 뮤텍스를 잡을 수 없다. 세마포어나 메시지 큐로 스레드에 넘긴다.
- 인터럽트를 막았거나 스핀락을 잡은 채로 기다리는 함수를 부르면 `KW_EISR`이다.

**스택.** Arm GCC 13.3.1의 `-Os`로 빌드한 `emu_m0`와 `emu_m3`에서 `emu.drv_1`, `emu.drv_2`, `emu.drv_dma`를 실행했다. 단위는 바이트다. 초기화 열은 다른 스레드가 `kw_dev_init(1)`을 실행할 때의 최대 사용량이다. 나머지 두 열은 주 스레드가 클록·UART·SPI 호출을 마친 시점과 플래시 지우기·쓰기·읽기까지 마친 시점의 최대 사용량이다. 스레드 전환 때 저장하는 레지스터도 포함한다.

| 보드와 구성 | 초기화 | 플래시 호출 전 | 플래시 호출 후 | 시험 한도 |
|---|---:|---:|---:|---:|
| Cortex-M0 1코어 | 492 | 212 | 508 | 560 |
| Cortex-M0 2코어 | 524 | 252 | 500 | 560 |
| Cortex-M0 2코어 + SPI DMA | 572 | 252 | 532 | 608 |
| Cortex-M3 1코어 | 476 | 164 | 428 | 560 |
| Cortex-M3 2코어 | 484 | 172 | 428 | 560 |
| Cortex-M3 2코어 + SPI DMA | 532 | 196 | 480 | 608 |

세 측정값은 서로 더하지 않는다. 실제 스레드에는 호출자의 지역 변수와 여유 공간도 필요하다. 예제 `read16()`의 16바이트는 그 함수 자체의 스택 프레임 크기다. SPI DMA 구성에서 DMA 인터럽트 처리기의 사용량은 M0 168바이트, M3 136바이트로 별도 한도 200바이트 이내였다. 컴파일러나 설정을 바꾸면 다시 측정한다.

`emu.drv_planted`는 두 이미지의 정상 코드를 같은 절차로 다시 링크해 먼저 실행한다. 이후 드라이버 결함을 한 번에 하나씩 넣어 19개를 확인한다. 스택 한도 초과나 실행 시간 초과만으로는 결함을 발견했다고 판정하지 않는다. 예를 들어 타이머 인터럽트를 해제하지 않으면 모델이 기록한 일치 횟수보다 콜백 횟수가 많아지는지 확인한다. 이때 강제로 발생시킨 일치도 횟수에 포함한다.

eMMC는 더 쓴다([mmc.md](drivers/mmc.md)). `kw_printf()`는 320바이트다. 처리기는 스레드의 스택이 아니라 코어마다 하나인 처리기 스택을 쓴다.

### 비용

호출 하나의 사이클, 인터럽트를 막는 시간, 지나는 바이트, 함수 포인터와 잠금의 수는 [generated/paths.md](generated/paths.md)에 있고, 예산을 넘으면 시험 `emu.paths`가 실패한다. 드라이버와 클래스마다 차지하는 바이트는 [generated/drivers.md](generated/drivers.md)에 있다. 쓰지 않는 클래스와 드라이버는 0바이트다. 디바이스트리에 장치가 없으면 소스가 컴파일되지 않는다.

### 모듈에서

모듈은 묶음(`EXPORTS`) 단위로 허락된 함수만 부를 수 있다. 이름과 바이트는 [generated/exports.md](generated/exports.md)에 있다.

| 묶음 | 누구에게 |
|------|----------|
| `device`, `serial`, `i2c`, `spi`, `spmi`, `flash`, `block`, `mmc`, `timer`, `watchdog`, `dma`, `storage` | 프로그램과 드라이버 |
| `clock` | 프로그램과 드라이버. 속도를 읽는 함수뿐이다 |
| `flash_prot`, `flash_sec`, `flash_cmd` | 쓰기 보호, 보안 레지스터, 임의의 명령. 믿는 모듈에만 연다 |
| `<class>_drv` | 드라이버 모듈. `KW_CFG_DRIVER_MODULES=1`인 펌웨어에만 있다. 클래스 `mmc`에는 없다: eMMC 호스트의 드라이버는 펌웨어에 들어 있어야 한다 |

`clock_drv`를 내보내지 않는 펌웨어는 클록을 켜려는 프로그램을 싣기 전에 거절한다. 강제로 끝난 프로그램이 켜 둔 클록은 아무도 끄지 않기 때문이다. 묶음은 이미지에 그 클래스의 장치가 있을 때만 있다. 파생 보드에서 마지막 워치독을 없애면 `watchdog` 묶음도 없어지고, 그것을 쓰는 모듈은 `kwmod.py check`에서 걸린다.

## 헤더

드라이버가 포함해도 되는 헤더는 아래가 전부다.

| 헤더 | 내용 |
|------|------|
| `kw/kw_err.h` | 결과 코드. 성공은 0이나 개수, 실패는 음수 |
| `kw/typed.h` | C11 앱의 클래스별 핸들, `KW_HANDLE()`, 이름 검색과 대상 확인 |
| `kw/device.h` | 장치, 드라이버, 장치 찾기와 참조, `KW_API()` |
| `kw/linker.h` | `KW_THIN`: 점프 한 번짜리 클래스 함수의 표시 |
| `kw/reg.h` | 레지스터 접근, 비트 필드, FIFO, 짧은 폴링 |
| `kw/drv_os.h` | 지연, 잠들기, 잠금, 인터럽트 기다리기 |
| `kw/dma_map.h` | 버스 마스터와 나누어 쓰는 버퍼 |
| `kw/partition.h` | 저장 장치의 고정 파티션 |
| `kw/drivers/<class>.h` | 자기 클래스와, 쓰는 클래스(클록, DMA, 버스) |
| `kw/dtcfg/<driver>.h` | 바인딩에서 생성: `struct <driver>_cfg`, `KW_DT_COMPAT_<DRIVER>` |

그 밖에 `memcpy`, `memset`, `memcmp`를 쓸 수 있다. 커널 함수(`kw_thread_*`, `kw_sem_*` ...)는 직접 부르지 않는다. `kw/drv_arch.h`와 `kw/arch/`는 아키텍처, SoC, 보드 코드가 쓰는 헤더다.

헤더 주석에 나오는 "부를 수 있는 곳"의 뜻은 이렇다.

| 표기 | 뜻 |
|------|-----|
| boot | 그 코어의 스케줄러가 시작하기 전. 무엇도 잠들 수 없다 |
| thread | 인터럽트가 켜져 있고 스핀락을 잡지 않은 스레드 |
| interrupt | 인터럽트 처리기 |
| any | 모두. 인터럽트를 막은 상태도 포함 |

## 장치의 일생

| 때 | 코어가 부르는 것 | 인터럽트 선 | 맥락 |
|----|------------------|-------------|------|
| 시작 | `probe(dev)` 장치마다 한 번 | 꺼짐. 성공하면 코어가 켠다 | `early` 장치는 boot, 나머지는 thread |
| 동작 중 | `isr(dev)`. 클래스 연산은 코어를 거치지 않는다 | 켜짐 | - |
| 절전 | `suspend(dev)`, 쓰는 쪽 장치부터 | 켜진 채로 부르고, 성공하면 끈다 | thread |
| 깨어남 | `resume(dev)`, 주는 쪽 장치부터 | 꺼짐. 성공하면 켠다 | thread |
| 모듈 드라이버의 해제 | `remove(dev)` | 끈 뒤에 부른다 | thread |

펌웨어의 `main()`은 `kw_kernel_start()` 앞에서 `kw_dev_init(0)`을, 첫 스레드에서 `kw_dev_init(1)`을 부른다.

- `probe`가 `KW_ENODEV`를 돌려주면 "그런 하드웨어가 없다"는 뜻이고 실패로 세지 않는다. 다른 오류는 장치를 `KW_DEV_FAILED`로 만든다. 펌웨어에 들어 있는 드라이버는 다시 시도되지 않는다.
- 어떤 장치가 실패하면 그것을 쓰는 장치는 `probe`되지 않는다.
- `probe`는 언제나 있다. 디바이스트리에 `interrupts`가 있는 장치의 드라이버에는 `isr`이 있어야 한다. 인터럽트 분배는 묻지 않고 그 함수로 뛴다. `remove`, `suspend`, `resume`은 할 일이 없으면 `NULL`로 둔다.
- 드라이버마다 한 번 부르는 함수는 없다. 모듈 드라이버에는 모듈의 `init()`과 `exit()`가 있다.

## 규칙

코드와 검사 도구의 주석이 이 번호를 쓴다.

1. **레지스터는 `kw/reg.h`로만 건드린다.** 주소는 `cfg`의 base에 오프셋을 더한 값이다. `volatile`, 주소 상수, 레지스터 구조체, 인라인 어셈블리, 아키텍처 헤더, `kw_arch_*` 호출은 쓰지 않는다. 그래야 같은 소스가 호스트의 시뮬레이션 버스에서도 돈다.
2. **설정은 `dev->cfg`, 상태는 `dev->data`에 있다.** 파일 범위 변수는 두지 않는다. 같은 하드웨어가 둘 있어도 동작해야 한다.
3. **`<driver>_hw_init()`은 하드웨어만 건드리고 여러 번 불러도 결과가 같다.** `probe`와 `resume`이 함께 쓴다. 하드웨어에서 읽은 값을 `data`에 적는 것은 괜찮다. 도는 동안 아무도 장치를 쓰지 않는다고 믿어도 된다. 잠금은 여기가 아니라 `probe`에서 만든다.
4. **`probe`는 하드웨어가 없거나 다른 것이면 `KW_ENODEV`, 있는데 동작하지 않으면 다른 오류를 돌려준다.** 실패할 때는 자기가 시작한 것을 되돌린다. `resume`은 `probe`에서 한 번만 하는 일을 뺀 것이다. 드라이버는 인터럽트 선을 켜거나 끄지 않는다.
5. **처리기는 할 일이 있었으면 1, 없었으면 0을 돌려준다.** 읽은 원인만 정확히 지우고, 절대 기다리지 않는다. 할 일이 없는 것은 정상이다. `kw_drv_wait()`가 폴링할 때도 이 함수를 부르기 때문이다. **원인을 읽기 전부터 `kw_drv_wake()` 뒤까지 `kw_drv_spin_t`를 잡고 있는다.** 스레드 쪽도 처리기와 나누어 쓰는 것을 만질 때 같은 잠금을 잡는다. ([이유](#기다리기와-잠금)) 인터럽트 선은 `suspend`가 돌아온 뒤에 꺼진다. 그 전에 시작된 처리기가 잠금 앞에 서 있다가 클록이 꺼진 뒤에 들어올 수 있으므로, `suspend`는 클록을 끄기 전에 이 잠금을 잡고 `on`을 0으로 하고, 처리기는 레지스터보다 먼저 `on`을 본다.
6. **연산은 잠금을 잡기 전과 잡은 뒤에 `kw_dev_is_ready(dev)`를 보고, 아니면 `KW_ENODEV`를 돌려준다.** 앞의 검사는 `probe`가 한 번도 돌지 않은 장치(공급자가 실패한 장치 등)를 거른다. 거기에는 잠금이 아직 없어서, 두 스레드가 만나면 커널이 없는 목록을 따라간다. 뒤의 검사는 그 사이에 시작된 절전과 해제를 거른다. `kw_drv_mutex_t`가 있거나 `kw_drv_wait()`를 부르는 드라이버는 `suspend`와 `remove`를 모두 가지며, 둘 다 다른 할 일이 없어도 그 잠금을 잡는다. 진행 중인 연산을 기다리게 하는 것이 바로 그 잠금이다. 클래스 함수도 코어도 상태를 보지 않으므로 여기가 유일한 검사다.
7. **`kw_drv_wait()`가 `KW_OK`가 아니면 연산을 멈추고 인터럽트 원인을 지운다.** 5번의 스핀락을 잡고, 장치 잠금을 놓기 전에 한다. 그래야 늦게 온 완료가 다음 기다림을 끝내지 않는다.
8. **`kw_drv_mutex_lock()`의 결과를 반드시 본다.** 기다릴 때는 `kw_drv_wait()`, `kw_reg_poll*()`, `kw_drv_sleep()`만 쓴다. 끝이 없는 기다림은 없고, 스핀락을 잡은 채로나 처리기 안에서는 기다리지 않는다. 예외는 하나, 클래스 `dma`의 컨트롤러 드라이버다. 채널이 멈췄는지, 디버그 명령을 받아 갔는지를 하드웨어가 확인해 줄 때까지 컨트롤러의 잠금을 잡은 채 `kw_reg_poll32()`를 불러도 된다. `kw_dma_start()`나 `kw_dma_stop()` 한 번의 폴링을 모두 더해 `KW_CFG_DMA_TIMEOUT_US`를 넘지 않는다.
9. **하드웨어에 주는 버퍼는 `kw_dma_map()`을 거친다.** 모든 경로에서, 하드웨어가 멈춘 **뒤에** `kw_dma_unmap()`을 부른다. 멈췄다는 것은 아직 답하는 하드웨어가 스스로 그렇게 말하는 것이다: 상태 비트를 본 다음, 절대로 0이 아닌 레지스터(버전 등)를 같은 순서 안에서 읽는다. 클록을 잃은 컨트롤러는 모든 것을 0으로 읽어 주므로 "리셋 비트가 0"만으로는 아무것도 확인되지 않는다. 그렇게 말하지 않으면 먹이를 주는 쪽(자기 주변장치의 요청 선, 컨트롤러의 버스 클록)을 끄고 계속 꺼 둔다. 둘 다 없으면 그 메모리는 매핑된 채로 두고 장치를 다시 쓰지 않는다. 무시한 시간 초과 뒤에서 `unmap`하는 일은 없다. ([이유](#dma-버퍼))
10. **[헤더](#헤더) 표에 있는 것만 쓴다.** `early` 장치는 스케줄러가 시작하기 전에 켜지는데, 거기서도 동작하는 것이 이 함수들이다.
11. **`remove`는 드라이버가 시작한 것을 모두 멈춘다.** 불릴 때는 장치를 쓰는 사람도, 도는 처리기도 없다. 모듈 해제 때(실패한 `resume` 뒤일 수도 있다), 그리고 `probe`는 성공했지만 인터럽트 컨트롤러가 선을 거절했을 때 불린다. `early` 장치라면 뒤의 경우는 boot 맥락이다.
12. **드라이버 객체는 `probe`와 `api`를 멤버 이름으로 적는다.** 표의 이름은 `<driver>_api`이고 `static`이 아니며, 클래스의 필수 연산이 모두 들어 있다. 생성된 장치 객체가 그 이름을 가리킨다. 클래스 `none`의 드라이버는 `probe`만 적는다. 바인딩에 `"isr": true`가 있으면 `isr`도 적는다.
13. **칩이나 보드 이름을 쓰지 않는다.** 이름에 대한 `#ifdef`도 비교도 없다. `KW_SOC_HAS_*`가 아닌 `KW_SOC_*`, `KW_BOARD_*` 매크로도 쓰지 않는다. 변형은 디바이스트리 속성, 바인딩의 `by-compatible` 값, 설정에 든 오류(erratum) 플래그로 나타낸다.
14. **폴링 함수는 느린 길에서만 부른다.** 전송 루프는 상태 레지스터를 그 자리에서 한 번 읽어 보고, 아직이면 그때 `kw_reg_poll32()`를 부른다.

## 클래스의 틀

클래스 하나는 다음으로 이루어진다. 예제의 1~4번 파일이 그 본보기다.

| 무엇 | 어디 |
|------|------|
| 번호와 필수 연산의 수 | `dts/bindings/classes.json`의 한 줄 |
| 연산 표 `struct kw_<class>_ops`와 클래스 함수 | `include/kw/drivers/<class>.h` |
| 드라이버들이 나누어 쓰는 코드, 등록 함수, 모듈이 부르는 진짜 함수 | `drivers/<class>/<class>_core.c` |
| 모듈에 내보내는 줄 | 함수 옆의 `KW_EXPORT...()`, 묶음 `<class>`와 `<class>_drv` (`include/kw/kw_export.h`) |

- `<class>`는 `classes.json`의 이름 그대로다. 쓰는 쪽 함수는 더 짧은 앞머리를 가질 수 있다 (`kw_wdt_`, `kw_clk_`).
- 연산 표는 바이너리 인터페이스다. 필수 연산이 앞에 오고, 새 연산은 끝에 붙인다. 옵션에 따라 빼거나 옮기지 않는다. 필요 없는 연산은 구현만 빼고 칸은 `NULL`로 둔다.
- 연산은 16개까지다(`KW_API_NONE_OPS`). 드라이버 모듈을 기다리는 장치에는 `KW_ENODEV`만 돌려주는 16칸짜리 표가 달려 있다. 클래스마다 표가 그보다 길지 않은지 컴파일할 때 검사한다.
- 공개 클래스 함수는 장치의 필드를 읽기 전에 등록된 종류부터 확인한다. 예를 들어 `int`를 반환하는 함수는 `KW_DEVICE_REQUIRE(DIGEST, dev)`로 진입한다. 골라 쓸 수 있는 연산의 함수 포인터가 `NULL`이면 `KW_ENOTSUP`을 돌려준다.
- 클래스 함수는 장치 상태를 검사하지 않는다. 드라이버가 6번 규칙대로 한다. `KW_CFG_DRIVER_DEBUG=1`이면 준비되지 않은 장치에 대한 호출을 `kw_dev_unready_calls`에 센다.

클래스 함수는 세 가지다.

| 종류 | 꼴 | 모듈에서 |
|------|-----|----------|
| 쓰는 쪽이 부르는 점프 한 번 | `KW_THIN` 원형 한 줄, `#ifndef KW_MODULE_BUILD` 안에 본문 | 클래스 코어의 진짜 함수를 부른다 |
| 클래스 코어만 부르는 점프 한 번 | `#ifndef KW_MODULE_BUILD` 안의 `static inline __attribute__((always_inline))` | 보이지 않는다 |
| 클래스 코어에 본문이 있는 함수(잠금, 버퍼) | 보통 함수. 감싸는 함수를 더 두지 않는다 | 같은 함수를 부른다 |

모듈은 클래스의 표를 컴파일해 넣지 않는다. 그래서 클래스가 연산을 더해도 옛 모듈이 그대로 돈다.

다른 장치에 대한 참조는 생성된 설정 안의 장치 포인터와 번호다. 클록은 `kw_clk_enable(&cfg->res.clk)`, 버스는 `cfg->bus`와 주소나 칩 선택 번호, DMA는 `cfg->dma`와 요청 번호의 꼴이다.

## 완전한 예제

메모리 블록의 바이트를 모두 더하는 가상의 장치 `acme,digest`다. **이 하드웨어와 레지스터는 예제를 위해 지어낸 것이다.** DMA로 메모리를 읽고 끝나면 인터럽트를 건다. 아래 파일들은 시험(`tool.driver_headers`, `drivers_example.*`)이 이 문서에서 꺼내어 모든 CPU 종류로 컴파일하고(RISC-V는 문법 검사만), 호스트에서 실행한다.

### 1. 클래스 등록

`dts/bindings/classes.json`에 한 줄을 더한다. 번호는 바이너리 인터페이스이므로 한 번 정하면 바꾸거나 다시 쓰지 않는다.

```json
"digest":   {"id": 40, "mandatory-ops": 1, "sources": ["digest/digest_core.c"]},
```

### 2. 클래스 헤더

<!-- file: include/kw/drivers/digest.h -->
```c
/* Class "digest" (KW_CLASS_DIGEST): units that compute a check sum of a memory block. */
#ifndef KW_DRIVERS_DIGEST_H
#define KW_DRIVERS_DIGEST_H

#include <kw/device.h>
#include <kw/linker.h>

/* Operations of a digest driver. The mandatory ones come first: "mandatory-ops": 1 in classes.json. New operations are
 * appended; none is ever removed, moved or made to depend on an option. */
struct kw_digest_ops {
    int (*sum)(const struct kw_device *dev, const void *buf, uint32_t len, uint32_t *sum);  /* thread, boot */
    int (*set_seed)(const struct kw_device *dev, uint32_t seed);                            /* optional; thread, boot */
};
_Static_assert(sizeof(struct kw_digest_ops) <= KW_API_NONE_OPS * sizeof(void *), "kw_api_none of the driver core is too short");

/* Computes the sum of `len` bytes at `buf` (any alignment, len > 0) and stores it in *sum. Blocks until it is done.
 * KW_OK, KW_EINVAL, KW_ENODEV (device not ready), KW_ETIMEOUT, KW_EIO (the unit reports a bus error). Thread, boot. */
KW_THIN int kw_digest_sum(const struct kw_device *dev, const void *buf, uint32_t len, uint32_t *sum);
/* Sets the start value of all later sums. KW_OK, KW_EINVAL, KW_ENODEV, KW_ENOTSUP (this unit has none). Thread, boot. */
KW_THIN int kw_digest_set_seed(const struct kw_device *dev, uint32_t seed);

#ifndef KW_MODULE_BUILD
/* Built-in code: one jump through the table of the device, in the place of the call. The state is asked by the driver. */
KW_THIN int kw_digest_sum(const struct kw_device *dev, const void *buf, uint32_t len, uint32_t *sum)
{
    KW_DEVICE_REQUIRE(DIGEST, dev);
    return KW_API(dev, struct kw_digest_ops)->sum(dev, buf, len, sum);
}
KW_THIN int kw_digest_set_seed(const struct kw_device *dev, uint32_t seed)
{
    KW_DEVICE_REQUIRE(DIGEST, dev);
    const struct kw_digest_ops *ops = KW_API(dev, struct kw_digest_ops);

    return ops->set_seed != NULL ? ops->set_seed(dev, seed) : KW_ENOTSUP;
}
#endif

#if KW_CFG_DRIVER_MODULES
/* What a loadable digest driver calls instead of kw_driver_register(), whose contract it has. Thread. */
int kw_digest_driver_register(const struct kw_driver *drv, uint32_t compat);
#endif

#endif /* KW_DRIVERS_DIGEST_H */
```

### 3. 클래스 코어

<!-- file: drivers/digest/digest_core.c -->
```c
/* Class core "digest": what all digest drivers share. */
#include <kw/drivers/digest.h>
#include <kw/kw_export.h>

#if KW_CFG_DRIVER_MODULES
/* A function of its own, so that its export key covers struct kw_digest_ops. */
int kw_digest_driver_register(const struct kw_driver *drv, uint32_t compat)
{
    return kw_driver_register(drv, compat);
}
KW_EXPORT_HEADER(digest_drv, "kw/drivers/digest.h");
KW_EXPORT_RULE(digest_drv, "const " KW_EXPORT_CODES);
KW_EXPORT_ATTR(digest_drv, kw_digest_driver_register, kw_digest_driver_register, "uses=kw_driver,kw_digest_ops");
#endif

#if KW_CFG_MODULES
/* This file holds the real functions that a module calls, made of the text in the header, and exports them. */
KW_EXPORT_HEADER(digest, "kw/drivers/digest.h");
KW_EXPORT_RULE(digest, "const " KW_EXPORT_CODES);
KW_EXPORT_THIN(digest, kw_digest_sum);
KW_EXPORT_THIN(digest, kw_digest_set_seed);
#endif
```

### 4. 내보내기 묶음

모듈이 부를 수 있는 함수는 그 옆의 `KW_EXPORT...()` 줄이 정한다. 위의 파일에 이미 있다. 클래스를 쓰는 모듈의 함수는 묶음 `<class>`, 드라이버 모듈의 함수는 `<class>_drv`에 넣는다. 새 클래스는 `include/kw/kw_export.h`의 목록에 두 묶음을 더한다. 이미지는 줄이 있는 코드를 담으면 묶음도 갖는다. 키는 선언만 본다. 모듈에 값으로 굳어 들어가는 것은 두 묶음의 `const` 줄에 이름을 적는다: `KW_EXPORT_CODES`(오류 코드), 헤더의 플래그와 열거 값 모두, 틱으로 시간을 받는 함수가 있으면 `KW_CFG_TICK_HZ KW_NO_WAIT KW_FOREVER`. 빠진 이름은 `tests/tools/test_export_rules.py`가 찾는다.

```c
    KW_XG_digest,           /* 담당 영역 */
    KW_XG_digest_drv,       /* 담당 영역 */
```

드라이버의 소스에는 줄을 두지 않는다. 모듈은 드라이버가 아니라 클래스의 함수를 부른다.

`uses=`는 드라이버 모듈이 자기 안에 컴파일해 넣는 구조체를 그 함수의 키에 넣는다. 그 구조체가 바뀐 펌웨어는 옛 드라이버 모듈을 거절한다. 드라이버가 데이터의 첫 멤버로 품는 구조체(`kw_serial_port` 같은 것)가 있는 클래스는 그것도 적는다. 클래스를 쓰기만 하는 모듈에는 표도 장치의 상태도 컴파일되어 들어가지 않는다. 그래서 클래스에 연산이 하나 늘어도 그 프로그램은 그대로 실린다.

### 5. 바인딩

디바이스트리 노드의 속성이 드라이버 설정의 어느 멤버가 되는지 적는다.

<!-- file: dts/bindings/digest/xdigest.json -->
```json
{
  "doc": "EXAMPLE of doc/drivers.md: an invented unit that adds up the bytes of a memory block",
  "compatible": "acme,digest",
  "driver": "xdigest",
  "class": "digest",
  "sources": ["digest/xdigest.c"],
  "header": "digest/xdigest.h",
  "data": "struct xdigest_data",
  "data-words": 48,
  "isr": true,
  "fields": [
    {"name": "res",   "type": "res"},
    {"name": "burst", "type": "u8", "prop": "acme,burst-words", "default": 1, "enum": [1, 4, 8, 16]}
  ]
}
```

생성기는 이것만으로 `kw/dtcfg/xdigest.h`를 만든다. 손으로 쓰지 않는다.

<!-- file: kw/dtcfg/xdigest.h -->
```c
/* GENERATED by kwdtgen.py from digest/xdigest.json. Do not edit. */
#ifndef KW_DTCFG_XDIGEST_H
#define KW_DTCFG_XDIGEST_H

#include <kw/device.h>

/* Id of "acme,digest" and of the layout of struct xdigest_cfg below. */
#define KW_DT_COMPAT_XDIGEST 0x6499bf80u
/* Words of per-device data the firmware reserves when this driver is a loadable module. */
#define KW_DT_DATA_WORDS_XDIGEST 48u

struct xdigest_cfg {
    struct kw_res res;                  /* reg 0; clocks 0 */
    uint8_t burst;                      /* acme,burst-words, default 1: 1, 4, 8, 16 */
};

#if KW_CFG_DRIVER_MODEL
extern const struct kw_driver kw_drv_xdigest;
extern const struct kw_digest_ops xdigest_api;
#endif

#endif /* KW_DTCFG_XDIGEST_H */
```

### 6. 드라이버

<!-- file: drivers/digest/xdigest.h -->
```c
/* Data of the digest driver, one object per device. The generated devicetree code reserves it, zeroed. */
#ifndef XDIGEST_H
#define XDIGEST_H

#include <kw/dma_map.h>
#include <kw/drv_os.h>

#define XDIGEST_BOUNCE 64u              /* bytes of a buffer that is not aligned for DMA go through here */

struct xdigest_data {
    kw_drv_mutex_t lock;                /* one operation at a time; suspend and remove take it, too */
    kw_drv_spin_t irq_lock;             /* between the interrupt handler and the thread */
    struct kw_drv_wait wait;
    uint32_t cause;                     /* status bits of the operation, written by the handler */
    uint32_t seed;
    uint8_t on;                         /* clock on and unit enabled. Changed with both locks held */
    KW_DMA_BUF(bounce, XDIGEST_BOUNCE);
};

#endif /* XDIGEST_H */
```

<!-- file: drivers/digest/xdigest.c -->
```c
/* Driver of the digest unit "acme,digest". The unit is INVENTED for this example. */
#include <string.h>
#include "digest/xdigest.h"
#include <kw/drivers/clock.h>
#include <kw/drivers/digest.h>
#include <kw/dtcfg/xdigest.h>
#include <kw/reg.h>

#define XD_ID           0x00u           /* RO: XD_ID_VALUE */
#define XD_ID_VALUE         0x44494731u
#define XD_CTRL         0x04u           /* RW */
#define XD_CTRL_EN          KW_BIT(0)   /* 0 stops an operation at once */
#define XD_CTRL_IRQ_EN      KW_BIT(1)
#define XD_CTRL_BURST       KW_MASK(12, 8)
#define XD_SRC          0x08u           /* RW: bus address of the block */
#define XD_LEN          0x0Cu           /* RW: its length in bytes */
#define XD_START        0x10u           /* WO: 1 starts the operation */
#define XD_STATUS       0x14u           /* write 1 to clear */
#define XD_STATUS_DONE      KW_BIT(0)
#define XD_STATUS_ERR       KW_BIT(1)   /* bus error */
#define XD_STATUS_ALL       (XD_STATUS_DONE | XD_STATUS_ERR)
#define XD_SUM          0x18u           /* RW: the sum so far */

#define XD_TIMEOUT_US   100000u         /* far more than the largest block takes */

/* Brings the hardware up. Touches nothing but the hardware and can be repeated: probe and resume use it. */
static int xdigest_hw_init(const struct kw_device *dev)
{
    const struct xdigest_cfg *cfg = dev->cfg;
    int r = kw_clk_enable(&cfg->res.clk);

    if (r < 0)
        return r;
    if (kw_reg_read32(cfg->res.base + XD_ID) != XD_ID_VALUE) {
        (void)kw_clk_disable(&cfg->res.clk);
        return KW_ENODEV;               /* no such unit here: the device is absent, which is no error */
    }
    kw_reg_write32(cfg->res.base + XD_CTRL, 0u);
    kw_reg_write32(cfg->res.base + XD_STATUS, XD_STATUS_ALL);
    kw_reg_write32(cfg->res.base + XD_CTRL,
                   XD_CTRL_EN | XD_CTRL_IRQ_EN | KW_FIELD_PREP(XD_CTRL_BURST, cfg->burst));
    return KW_OK;
}

/* Interrupt handler; kw_drv_wait() calls it for polling, too. Holds irq_lock from before it reads the cause until
 * after the wake-up. The line goes off only when suspend() has returned: an entry that began before may get the lock
 * when the unit has no clock any more. */
static int xdigest_isr(const struct kw_device *dev)
{
    const struct xdigest_cfg *cfg = dev->cfg;
    struct xdigest_data *d = dev->data;
    uint32_t key = kw_drv_spin_lock(&d->irq_lock);
    uint32_t st;

    if (!d->on) {
        kw_drv_spin_unlock(&d->irq_lock, key);
        return 1;                       /* not a line that nobody serves */
    }
    st = kw_reg_read32(cfg->res.base + XD_STATUS) & XD_STATUS_ALL;
    if (st != 0u) {
        kw_reg_write32(cfg->res.base + XD_STATUS, st);      /* clears exactly what was seen */
        d->cause = st;
        kw_drv_wake(&d->wait);
    }
    kw_drv_spin_unlock(&d->irq_lock, key);
    return st != 0u;
}

/* Adds `len` bytes at `p` to the sum in the unit. `p` is aligned for DMA and so is the end of its storage. Lock held. */
static int xdigest_block(const struct kw_device *dev, const void *p, uint32_t len)
{
    const struct xdigest_cfg *cfg = dev->cfg;
    struct xdigest_data *d = dev->data;
    uint32_t bus, key;
    int r = kw_dma_map(p, KW_DMA_SIZE(len), KW_DMA_TO_DEVICE, &bus);

    if (r < 0)
        return r;
    kw_drv_wait_prepare(&d->wait, dev);
    kw_reg_write32(cfg->res.base + XD_SRC, bus);
    kw_reg_write32(cfg->res.base + XD_LEN, len);
    kw_reg_write32(cfg->res.base + XD_START, 1u);
    r = kw_drv_wait(&d->wait, dev, xdigest_isr, XD_TIMEOUT_US);
    if (r == KW_OK && (d->cause & XD_STATUS_ERR) != 0u)
        r = KW_EIO;
    if (r != KW_OK) {
        /* Stop the operation and take its cause away, under the lock of the handler: a late completion must not end
         * the next wait. */
        key = kw_drv_spin_lock(&d->irq_lock);
        kw_reg_clear32(cfg->res.base + XD_CTRL, XD_CTRL_EN);
        kw_reg_write32(cfg->res.base + XD_STATUS, XD_STATUS_ALL);
        kw_reg_set32(cfg->res.base + XD_CTRL, XD_CTRL_EN);
        kw_drv_spin_unlock(&d->irq_lock, key);
    }
    kw_dma_unmap(p, KW_DMA_SIZE(len), KW_DMA_TO_DEVICE, bus);       /* the unit has stopped on every path */
    return r;
}

static int xdigest_sum(const struct kw_device *dev, const void *buf, uint32_t len, uint32_t *sum)
{
    const struct xdigest_cfg *cfg = dev->cfg;
    struct xdigest_data *d = dev->data;
    const uint8_t *p = buf;
    uint32_t n;
    int r;

    if (len == 0u)
        return KW_EINVAL;
    if (!kw_dev_is_ready(dev))                      /* probe() may never have run and created the lock */
        return KW_ENODEV;
    if ((r = kw_drv_mutex_lock(&d->lock)) < 0)
        return r;
    if (!kw_dev_is_ready(dev)) {                    /* asked again with the lock held, which suspend and remove take */
        kw_drv_mutex_unlock(&d->lock);
        return KW_ENODEV;
    }
    kw_reg_write32(cfg->res.base + XD_SUM, d->seed);
    while (len != 0u && r == KW_OK) {
        if (((uintptr_t)p & (KW_DMA_ALIGN - 1u)) == 0u && len >= KW_DMA_ALIGN) {
            n = len & ~(KW_DMA_ALIGN - 1u);         /* straight from the caller's memory */
            r = xdigest_block(dev, p, n);
        } else {
            n = len < XDIGEST_BOUNCE ? len : XDIGEST_BOUNCE;
            memcpy(d->bounce, p, n);
            r = xdigest_block(dev, d->bounce, n);
        }
        p += n;
        len -= n;
    }
    if (r == KW_OK)
        *sum = kw_reg_read32(cfg->res.base + XD_SUM);
    kw_drv_mutex_unlock(&d->lock);
    return r;
}

static int xdigest_set_seed(const struct kw_device *dev, uint32_t seed)
{
    struct xdigest_data *d = dev->data;
    int r;

    if (!kw_dev_is_ready(dev))
        return KW_ENODEV;
    if ((r = kw_drv_mutex_lock(&d->lock)) < 0)
        return r;
    if (kw_dev_is_ready(dev))
        d->seed = seed;
    else
        r = KW_ENODEV;
    kw_drv_mutex_unlock(&d->lock);
    return r;
}

static int xdigest_resume(const struct kw_device *dev)
{
    struct xdigest_data *d = dev->data;
    int r = xdigest_hw_init(dev);

    d->on = r == KW_OK;
    return r;
}

static int xdigest_probe(const struct kw_device *dev)
{
    struct xdigest_data *d = dev->data;

    kw_drv_mutex_init(&d->lock);                    /* once, here: never in resume */
    return xdigest_resume(dev);                     /* the core switches the interrupt line on afterwards */
}

/* Stops the unit; waits for an operation in progress, because that holds the lock. */
static int xdigest_suspend(const struct kw_device *dev)
{
    const struct xdigest_cfg *cfg = dev->cfg;
    struct xdigest_data *d = dev->data;
    uint32_t key;
    int r = kw_drv_mutex_lock(&d->lock);

    if (r < 0)
        return r;
    if (d->on) {                                    /* off already after a resume that failed */
        key = kw_drv_spin_lock(&d->irq_lock);
        kw_reg_write32(cfg->res.base + XD_CTRL, 0u);
        d->on = 0;                                  /* before the clock goes: the handler looks at it */
        kw_drv_spin_unlock(&d->irq_lock, key);
        (void)kw_clk_disable(&cfg->res.clk);
    }
    kw_drv_mutex_unlock(&d->lock);
    return KW_OK;
}

static void xdigest_remove(const struct kw_device *dev)
{
    (void)xdigest_suspend(dev);
}

const struct kw_digest_ops xdigest_api = {          /* not static: the generated device objects point to it */
    .sum = xdigest_sum, .set_seed = xdigest_set_seed,
};

const struct kw_driver kw_drv_xdigest = {
    .isr = xdigest_isr, .probe = xdigest_probe, .remove = xdigest_remove,
    .suspend = xdigest_suspend, .resume = xdigest_resume,
    .api = &xdigest_api,
};

#ifdef KW_MODULE_BUILD
/* The firmware reserved the data of the device before it knew this driver. */
_Static_assert(sizeof(struct xdigest_data) <= KW_DT_DATA_WORDS_XDIGEST * sizeof(uintptr_t) &&
               _Alignof(struct xdigest_data) <= KW_DEV_DATA_ALIGN, "raise \"data-words\" in xdigest.json");
#endif
```

눈여겨볼 곳:

- `xdigest_sum()`은 정해진 순서를 따른다. 준비되었는지 본다, 잠금을 잡는다(오류면 그대로 돌려준다), 준비되었는지 다시 본다, `kw_drv_wait_prepare()`, 시작, `kw_drv_wait()`, 실패하면 처리기의 스핀락 아래에서 멈추고 원인을 지운다, 잠금을 놓는다.
- 처리기가 `data`에 적은 `cause`는 `kw_drv_wait()`가 `KW_OK`를 돌려준 뒤에만 읽는다.
- 정렬이 맞지 않는 버퍼는 실패가 아니다. 드라이버 자신의 정렬된 버퍼를 거친다.
- `remove`는 실패한 `resume` 뒤에도 불리므로, 클록이 꺼진 장치의 레지스터를 건드리지 않도록 `on`을 본다.

### 7. 보드

```dts
/ {
	aliases {
		digest0 = &digest0;	/* KW_DT_ALIAS_DIGEST0, kw_dev_find("digest0") */
	};
	soc {
		digest0: digest@4000c000 {
			compatible = "acme,digest";
			reg = <0x4000c000 0x1000>;
			interrupts = <12 2>;	/* 선 번호, 우선순위 (0이 가장 급하다) */
			clocks = <&clkc 12>;
			acme,burst-words = <4>;
		};
	};
};
```

### 8. 쓰는 쪽

<!-- file: app/check_image.c -->
```c
/* A user of the class: names a device, never a driver. */
#include "devicetree_generated.h"
#include <kw/drivers/digest.h>

/* KW_OK if the bytes add up to `want`, KW_EIO if not, else the error of the device. Thread. */
int check_image(const void *image, uint32_t len, uint32_t want);
int check_image(const void *image, uint32_t len, uint32_t want)
{
    uint32_t sum;
    int r = kw_digest_sum(KW_DT_ALIAS_DIGEST0, image, len, &sum);

    if (r < 0)
        return r;
    return sum == want ? KW_OK : KW_EIO;
}
```

펌웨어 안의 코드는 장치를 이름으로 찾지 않는다. `KW_DT_ALIAS_*`, `KW_DT_CONSOLE`, `&kw_dev_<label>`은 링크할 때 정해지는 상수다. `kw_dev_find("digest0")`은 셸과 모듈을 위한 것이다. 모듈은 시작할 때 한 번 찾고, 드라이버도 모듈일 수 있는 장치라면 쓰기 전에 `kw_dev_get()`, 다 쓴 뒤에 `kw_dev_put()`을 부른다.

## 버스 위의 장치

I2C, SPI, SPMI는 버스다. 버스 위의 칩은 레지스터 주소가 없고, 버스와 그 위의 번호로 정해진다. 칩의 드라이버는 둘을 바인딩에서 받아 클래스 함수에 넘긴다. 칩에 자기 클래스가 없으면 클래스는 `none`이다.

| 버스 | 바인딩의 필드 | 쓰는 함수 |
|------|---------------|-----------|
| I2C (`"on-bus": "i2c"`) | `{"name": "bus", "type": "dev", "parent": true, "class": "i2c"}`, `{"name": "addr", "type": "u8", "reg": 0, "local": true, "max": 127}` | `kw_i2c_write_read(cfg->bus, cfg->addr, &reg, 1, buf, len)`, `kw_i2c_write()`, `kw_i2c_read()`, `kw_i2c_transfer()` |
| SPI (`"on-bus": "spi"`) | `{"name": "bus", "type": "dev", "parent": true, "class": "spi"}`, `{"name": "cs", "type": "u8", "reg": 0, "local": true, "max": 7}` | `kw_spi_transfer(cfg->bus, &conf, bufs, n)`, `kw_spi_write_then_read()`, 메모리 칩은 `kw_spi_mem()`. 플래시만은 클래스 `flash`의 드라이버가 자기 문으로 들어온다 (아래) |
| SPMI (`"on-bus": "spmi"`, 노드는 `reg = <번호 0>`) | `{"name": "bus", "type": "dev", "parent": true, "class": "spmi"}`, `{"name": "sid", "type": "u8", "reg": 0, "local": true, "max": 15}` | `kw_spmi_read(cfg->bus, cfg->sid, addr, buf, len)`, `kw_spmi_write()`, `kw_spmi_update()` |

- 클래스 함수가 버스를 잠그고 상태를 본다. 칩의 드라이버는 자기 잠금이 없어도 된다. 여러 전송이 한 덩어리여야 하면 `kw_i2c_lock()`과 `kw_i2c_unlock()` 사이에 둔다. 레지스터의 비트 몇 개만 고칠 때는 `kw_spmi_update()`가 읽기와 쓰기를 한 번에 잠근다.
- I2C에서 `KW_ENODEV`는 "그 주소에 아무도 없다"이기도 하다. `probe()`가 그대로 돌려주면 코어는 "없는 장치"로 안다.
- 클래스는 실패한 전송을 다시 하지 않는다. `KW_EAGAIN`(다른 컨트롤러가 버스를 이겼다)은 다시 해도 되고, `KW_EBUSY`가 이어지면 `kw_i2c_recover()`를 부른다.
- SPMI 1.0 슬레이브는 쓰기에 답하지 않는다. 그런 칩의 `sid`에는 `KW_SPMI_SID_NOACK`를 더한다. 플래그 속성 `kw,spmi-v1`로 나타낸다.
- `KW_CFG_I2C_TARGET=1`이면 칩 자신이 I2C 타깃(슬레이브)도 된다. 아래 "I2C 타깃"에 있다.

본보기는 `drivers/none/xpmic.c`(I2C 위의 칩)와 `tests/drivers/spmi/spmidev.c`(SPMI 위의 칩)다.

버스 컨트롤러의 본보기는 `drivers/i2c/xi2c.c`(바이트마다 인터럽트)와 `drivers/spmi/xspmi.c`(명령마다 인터럽트)다. **이 두 IP의 레지스터는 지어낸 것이다.** 진짜 컨트롤러의 드라이버를 쓸 때는 이렇게 한다.

1. 바인딩을 복사해 `compatible`과 필드를 바꾸고 `"bus"`를 남긴다. 데이터 구조체의 **첫 멤버**는 클래스의 몫(`struct kw_i2c_bus`, `struct kw_spmi_bus`)이다.
2. `probe()`는 하드웨어를 켠 뒤 `kw_i2c_bus_init()`(속도, 할 수 있는 것, 한계) 또는 `kw_spmi_bus_init()`을 부른다. `resume()`은 그것을 다시 부르지 않는다.
3. 표의 연산은 버스가 잠기고 인자가 검사된 뒤에 불린다. 상태 검사도 잠금도 넣지 않는다 (SPI만 `KW_SPI_HELD()`로 잠금을 확인한다. 아래에 있다). `suspend()`와 `remove()`는 `kw_i2c_bus_lock()` / `kw_spmi_bus_lock()`으로 진행 중인 전송을 기다린다.
4. 시간이 다 되면 규칙 7대로 멈춘다. 그 뒤의 전송이 성공하는지를 모델에 결함을 넣어 시험한다. `tests/drivers/i2c/`와 `tests/drivers/spmi/`의 경우들은 모델만 바꾸면 그대로 쓸 수 있다.

**SPI 컨트롤러와 플래시.** 플래시의 칩 선택은 버스 함수에 닫혀 있다 ([이유와 층](spi-flash.md#용량과-주소를-지키는-검사)). 컨트롤러 드라이버가 그 마지막 검사를 맡는다. 본보기는 `drivers/spi/xspi.c`와 `drivers/spi/xqspi.c`다.

- 바인딩에 `{"name": "flash_cs", "type": "flash-cs"}`를 넣는다. 없으면 생성기가 멈춘다.
- `struct kw_spi_ops`의 **모든** 연산에서 두 번 묻는다. 설정보다 먼저 `KW_SPI_HELD()`로 부른 스레드가 버스를 잡고 있는지 묻는다. 잠금 없이 연산 표로 뛰어든 호출은, 비어 있는 칩 선택을 부르더라도 검사와 레지스터 쓰기 사이에 플래시 드라이버에게 추월당하면 자기 바이트를 플래시로 보내거나 진행 중인 플래시 명령을 끊는다. 설정을 마친 뒤 칩 선택을 내리거나 명령을 시작하는 첫 레지스터 쓰기 앞에서는 `KW_SPI_ISSUE()`로 묻는다. 그 넷째 인자는 `cfg->cs`가 아니라 하드웨어로 나갈 값에서 꺼낸 번호다. 그래야 옛 설정이나 깨진 메모리도 걸린다.
- `probe()`, `resume()`, `suspend()`의 첫 줄에서 `KW_SPI_LIFE()`로 드라이버 코어가 부른 것인지 묻는다. `dev->drv`는 누구나 읽을 수 있다. 진행 중인 플래시 쓰기 아래에서 컨트롤러를 다시 켜면 칩 선택이 올라갔다 내려가고, 칩은 남은 데이터를 새 명령으로 받는다.
- 검사한 값과 쓰는 값이 같아야 한다. 연산 안에서 칩 선택 번호를 레지스터에 다시 쓰는 드라이버는 그 값을 지역 변수에 한 번만 읽어 검사하고 끝까지 그것을 쓴다.

```c
r = KW_SPI_HELD(XSPI_ANY_FLASH_CS, dev, x->flash_cs, cfg->cs);
if (r == KW_OK)
    r = xspi_setup(dev, cfg);
if (r != KW_OK)
    return r;                           /* KW_EPERM, KW_EGUARD: 아무 선도 내리지 않은 채로 */
ctrl = d->ctrl;                         /* 한 번만 읽는다. 아래의 모든 쓰기가 이 값을 쓴다 */
kw_barrier();
r = KW_SPI_ISSUE(XSPI_ANY_FLASH_CS, dev, x->flash_cs, KW_FIELD_GET(XSPI_CTRL_CS, ctrl));
if (r != KW_OK)
    return r;                           /* KW_EGUARD */
```

- 설정이 칩 선택 번호를 레지스터에 쓰면(`xspi_new_setup()`) 그 앞에서도 `KW_SPI_ISSUE()`로 묻는다.
- 활성 높음(`KW_SPI_CS_HIGH`)은 고른 칩 선택 하나에만 걸려야 한다. 극성 비트 하나가 모든 선에 걸리는 컨트롤러에서는 놓여 있어야 할 플래시의 선이 내려간다. 그런 드라이버는 `flash_cs`가 0이 아닐 때 `KW_SPI_CS_HIGH`에 `KW_ENOTSUP`을 돌려준다.
- 플래시가 없는 이미지에서는 코드가 남지 않는다. 모듈로 올리는 컨트롤러 드라이버에는 이 검사가 없고, 그 버스에 플래시를 둘 수 없다.
- 플래시 드라이버는 `spi/spi_owner.h`의 `kw_spi_mem_owner(dev, &conf, &op)`로 명령을 보낸다. 버스와 선은 생성된 표에서 나오고 `conf.cs`는 그것과 같아야 한다. 이미지에 든 다른 오브젝트가 이 이름을 부르면 `scripts/kwlint.py`가 빌드를 멈춘다. 다른 드라이버의 소스에 쓰인 이름은 [소스 검사](#소스-검사)도 찾는다. 모듈에는 내보내지 않는다.

## I2C 타깃

다른 컨트롤러가 이 칩에 쓰고 이 칩에서 읽는 역할이다(슬레이브 모드). 받는 일은 인터럽트 처리기 안에서 한다. 층이 둘이고, 둘 다 공개다.

| 층 | 옵션 | 헤더 | 무엇 |
|----|------|------|------|
| 이벤트 | `KW_CFG_I2C_TARGET` | `kw/drivers/i2c.h` | 자기 주소마다 처리 함수 하나. 이벤트 넷(`START`, `RX`, `TX`, `END`). 서브 어드레스라는 것을 모른다. 어떤 프로토콜이든 만들 수 있다 |
| 프레임 | `KW_CFG_I2C_MAP` | `kw/drivers/i2c_map.h` | 서브 어드레스, 길이, 파라미터, 데이터로 된 커맨드. 커맨드마다 애플리케이션의 함수가 모든 것을 정하거나, 고정 규칙을 적는다 |

쓰지 않는 이미지에는 1바이트도 남지 않는다. 예제는 `samples/i2c_target/examples.c`다.

### 프레임

버스 위의 프레임은 이렇게 생겼다. 모든 개수는 0부터이고, 그 값은 애플리케이션만 안다.

```
쓰기  DEV+W | SUB[s] | LEN[l] | PARA[p] | DATA[d] | STOP
읽기  DEV+W | SUB[s] | LEN[l] | PARA[p] | 반복 START, DEV+R | DATA[d] | STOP
      DEV+R | DATA[d] | STOP                                   (읽기만: s = l = p = 0)
```

**커맨드마다 애플리케이션의 함수 하나**가 기본이다. 함수는 주소 바이트까지 포함한 프레임 전체(`struct kw_i2c_frame`)를 보고, PARA와 DATA가 어디서 끝나는지, ACK인지 NACK인지, 무엇을 보낼지를 모두 정한다. 함수가 필요 없는 커맨드는 고정 규칙만 적는다. 같은 구조체에서 `.fn`을 비우면 된다.

```c
static const struct kw_i2c_cmd cmds[] = {
    { .sub = 0x00, .flags = KW_I2C_C_R,  .data = 2, .mem = (void *)id },                /* 메모리뿐: 상수 28바이트 */
    { .sub = 0x02, .flags = KW_I2C_C_RW, .data = 2, .mem = &limit,                      /* 받으면 스레드를 깨운다 */
      .at = KW_I2C_AT_DATA, .fn = kw_i2c_do_sem, .obj = &limit_changed },
    { .sub = 0x40, .flags = KW_I2C_C_W, .para = 1,                                      /* 길이를 함수가 정한다 */
      .at = KW_I2C_AT_PARA | KW_I2C_AT_DATA, .fn = vendor_fn },
};
static const struct kw_i2c_unit unit = { .cmds = cmds, .n = 3, .sub_len = 1 };
static struct kw_i2c_port port;
static struct kw_i2c_use use;
static uint8_t room[40];                                /* 받은 바이트의 자리: 1 + s + l + p + d, 읽기는 DEV+R과 답만큼 더 */
r = kw_i2c_port_bind(&port, bus, &(struct kw_i2c_target){ .addr = 0x48 }, room, sizeof room);
r = kw_i2c_port_attach(&port, &use, &unit, &my_state, 0);
```

| 말 | 뜻 |
|----|----|
| 커맨드 | SUB 하나(또는 `span`으로 이어진 여럿)의 뜻 |
| 유닛 | 장치의 기능 하나. 커맨드 표, 또는 모든 SUB을 받는 커맨드 하나(`any`). SUB 길이 `sub_len`은 0~4 |
| 포트 | 자기 주소 하나. 프레임을 담는 버퍼가 여기 있다 |
| 유즈 | 포트에 붙은 유닛. `arg`는 프레임보다 오래 사는 상태이고 함수는 `f->arg`로 받는다 |

한 주소에 유닛을 여럿 붙일 수 있고, 유닛 하나를 여러 주소와 여러 컨트롤러에 붙일 수 있다. 함수는 한 번에 하나만 돌기 때문에 유닛끼리 나눠 쓰는 메모리에 잠금이 필요 없다.

**언제 불리는가**는 `.at`으로 고른다. 고르지 않은 지점에서는 부르지 않는다. 지점 사이의 바이트는 클래스 코어가 이 층을 부르지 않고 모은다.

| 지점 | 때 |
|------|----|
| `KW_I2C_AT_SUB` | SUB이 다 왔다(`sub_len` 0이면 주소 바이트). `KW_I2C_F_PASS`를 돌려주면 다음 유닛에 넘긴다 |
| `KW_I2C_AT_BYTE` | SUB 뒤의 모든 바이트. `f->byte` |
| `KW_I2C_AT_LEN` | LEN이 왔다. 무엇을 세는 값인지 함수가 `kw_i2c_frame_set()`으로 말한다 |
| `KW_I2C_AT_PARA` | PARA가 다 왔다. 더 달라고 하면 다 온 뒤에 다시 불린다 |
| `KW_I2C_AT_DATA` | DATA가 다 왔거나 `kw_i2c_frame_recv()`로 준 자리가 찼다 |
| `KW_I2C_AT_READ` | DEV+R이 왔고 아직 ACK하지 않았다. 답을 준다 |
| `KW_I2C_AT_TX` | 준 것이 다 나갔고 더 달라고 한다 |
| `KW_I2C_AT_STOP` | 오류 없이 끝났다 |
| `KW_I2C_AT_ERR` | 거절됐거나 끊겼다. 이유는 `f->why` |

비어 있는 부분의 지점은 바로 앞 지점과 같은 바이트에서 이어서 불린다. 결과는 `KW_I2C_T_ACK`, 음수(NACK. 프레임의 나머지도 거절), `KW_I2C_T_HOLD`(클록을 잡아 둔다)다.

함수가 쓰는 부품은 이렇다.

| 부품 | 하는 일 |
|------|---------|
| `kw_i2c_frame_set(f, p, d)` | PARA는 p바이트, DATA는 d바이트라고 말한다. 언제든 다시 말할 수 있다. `KW_I2C_C_VAR`와 함께 d를 `UINT32_MAX`로 주면 DATA에 끝이 없다 |
| `kw_i2c_frame_recv(f, buf, len)` | DATA를 포트의 버퍼가 아니라 내 메모리로 바로 받는다 |
| `kw_i2c_frame_send(f, buf, len)` | 답, 또는 답의 다음 조각 |
| `kw_i2c_frame_para(f)`, `_data(f)`, `_room(f)` | PARA, DATA, 답을 만들 자리 |
| `kw_i2c_pec(crc, buf, len)` | CRC-8. `kw_i2c_pec(0, f->b, f->n)`이 0이면 맞는 프레임이다 |

표로는 적을 수 없는 커맨드도 짧다. 아래는 `0x40 | op | 인자 | 블록 | CRC`다. op가 2바이트 인자의 수를 말하고, 마지막 인자가 블록의 길이를 말한다.

```c
static int vendor_fn(struct kw_i2c_frame *f, uint32_t ev)
{
    const uint8_t *para = kw_i2c_frame_para(f);

    if (ev == KW_I2C_AT_PARA) {
        if (f->p == 1u && (para[0] & 3u)) {                         /* op가 왔다: 인자를 더 받고 다시 불린다 */
            kw_i2c_frame_set(f, 1u + 2u * (para[0] & 3u), 1u);
            return KW_I2C_T_ACK;
        }
        kw_i2c_frame_set(f, f->p, (f->p > 1u && (para[0] & 0x80u) ? para[f->p - 1u] : 0u) + 1u);
        return f->n + f->d > f->cap ? KW_I2C_T_NACK : KW_I2C_T_ACK;
    }
    return kw_i2c_pec(0, f->b, f->n) != 0u ? KW_I2C_T_NACK : execute(f);    /* CRC 바이트, ACK하기 전 */
}
```

**스레드로 넘기기.** 바로 쓸 수 있는 함수가 있다. 어느 지점에나 쓴다.

| 함수 | 하는 일 |
|------|---------|
| `kw_i2c_do_sem`, `kw_i2c_do_notify`, `kw_i2c_do_evt` | 스레드를 깨운다 |
| `kw_i2c_do_work` | 워크 큐에 맡긴다 |
| `kw_i2c_do_msgq` | PARA와 DATA를 큐로 보낸다. 큐가 차 있으면 그 바이트를 거절하고 센다 |

스레드가 답을 만들 때까지 버스를 세우려면 자기 함수에서 `KW_I2C_T_HOLD`를 돌려주거나, 위의 함수에 `KW_I2C_C_HOLD`를 준다. 스레드는 `port.f`를 읽고, 필요하면 `set`, `recv`, `send`를 부른 뒤 `kw_i2c_frame_reply(port, token, KW_I2C_T_ACK)`로 잇는다. 그 바이트에서 아직 남은 지점은 이 호출 안에서 불리고, 거기서 또 홀드하면 거절이 된다. 시간이 지난 답은 `KW_ENOENT`이고 다음 프레임에 영향을 주지 않는다. 포트 하나의 답은 한 번에 스레드 하나만 한다. 큐로 온 메시지의 `token`이 0이면 잡힌 클록이 없으니 답할 것도 없다.

**규칙.** 함수가 없거나 함수가 손대지 않은 곳에 적용된다.

- `mem`: DATA를 한 번에 저장하고 읽기에는 거기서 답한다. 스레드는 `kw_i2c_val_get()`과 `kw_i2c_val_set()`으로 반쪽 값 없이 읽고 쓴다.
- `KW_I2C_C_RUN`: `mem`이 이어진 바이트다. SUB부터 끝까지 어디서 멈춰도 된다. 이어진 레지스터는 커맨드 하나로 적는다.
- `KW_I2C_C_VAR`: DATA가 0~d바이트이고 STOP이 끝을 정한다. 없으면 모자란 프레임은 버린다.
- `KW_I2C_C_PVAR`: PARA가 0~p바이트이고 반복 START나 STOP이 끝을 정한다. 길이를 아무도 미리 모르는 질문에 쓴다. 끝난 뒤 `f->p`는 온 바이트 수이고, 일찍 끝나면 `KW_I2C_AT_PARA`는 오지 않는다.
- `KW_I2C_C_AT_STOP`: STOP에서 저장한다. 넘치거나 끊긴 프레임은 아무것도 바꾸지 않는다.
- `.len` 1 또는 2: LEN 바이트. DATA의 수이고, `KW_I2C_C_LEN_ALL`이면 PARA까지 센 수다. 2바이트면 높은 바이트가 먼저다.
- `KW_I2C_C_RCOUNT`: 답 앞에 개수 바이트를 붙인다. `KW_I2C_C_PEC`: DATA 뒤에 SMBus PEC가 한 바이트 더 있다. `.data`, LEN, 개수 바이트는 PEC를 세지 않고, `f->d`와 `f->got`은 센다.

**누가 받는가.** 붙인 순서로 묻되 `sub_len`이 짧은 유닛이 먼저다. 표에 있으면 그 커맨드가, 없으면 `any`가 받는다. 같은 길이의 표가 겹치면 `kw_i2c_port_attach()`가 `KW_EEXIST`로 거절한다. 일부러 앞에 끼우려면 `first`를 1로 준다. SUB이 4바이트보다 길거나 길이가 변하면 `sub_len` 0인 유닛이 PARA로 받는다. `sub_len` 0인 유닛에는 주소만 오는 프레임(SMBus quick command)도 온다. 읽기만 오면 `sub_len` 0인 유닛이 먼저이고, 없으면 마지막 쓰기 프레임의 커맨드가 답한다. 그 프레임이 SUB에서 거절됐으면 아무도 답하지 않는다. `f->sr`이 1이면 반복 START로 시작한 읽기다. 유닛은 실행 중에 붙이고 뗄 수 있다. `kw_i2c_port_detach()`에서 돌아오면 유닛과 그 버퍼는 더 쓰이지 않는다.

**조용히 버리는 것은 없다.** 모르는 SUB, 권한 없음, 길이 오류, 거절, PEC 오류, 끊긴 프레임을 `port.stat[]`가 세고, 커맨드가 정해진 뒤의 실패는 `KW_I2C_AT_ERR`로도 온다. 커맨드가 받은 프레임은 `KW_I2C_AT_STOP`과 `KW_I2C_AT_ERR` 가운데 하나로 꼭 한 번 끝난다. 반복 START가 다른 장치로 가면 클래스가 볼 수 없어서, 읽을 수 있는 커맨드의 `KW_I2C_AT_STOP`은 우리에게 오는 다음 START에서 늦게 온다.

다른 프로토콜의 본보기는 `tests/drivers/i2c/test_i2c_custom.c`에 있다. 페이지가 도는 EEPROM(이벤트로 직접), SMBus block process call, 길이가 변하는 서브 어드레스다. `tests/drivers/i2c/test_i2c_devices.c`에는 반복 START가 와야 길이를 아는 질문, 버퍼 48바이트로 주고받는 14만 바이트 프레임, 한 주소를 나눠 쓰는 세 기능이 있다.

### 이벤트로 직접

```c
static int stream(void *arg, uint32_t event, struct kw_i2c_txn *x)
{
    if (event == KW_I2C_TEV_RX)
        put(x->buf[0]);
    return event == KW_I2C_TEV_TX ? KW_I2C_T_NACK : KW_I2C_T_ACK;   /* 읽을 것은 없다: 0xFF가 나간다 */
}
static const struct kw_i2c_target target = { .fn = stream, .addr = 0x62 };
r = kw_i2c_target_register(bus, &target);
```

- 단위는 블록이다. `START`나 `RX`에서 `x->buf`와 `x->len`을 정하면 그만큼 찬 뒤에 다음 이벤트가 온다. 블록 안의 바이트에는 함수를 부르지 않는다.
- `ACK`나 `HOLD`로 답한 `START`마다 `END`가 꼭 한 번 온다. `x->status`가 STOP, 반복 START, 오류를 가르고, `x->count`는 정말로 오간 바이트 수다.
- `KW_I2C_T_HOLD`를 돌려주면 클록이 잡힌 채로 끝난다. 답은 `kw_i2c_target_reply(x->bus, x->token, ...)`로 어디서든 한다. 시간(`hold_ms`, 없으면 `KW_CFG_I2C_TARGET_HOLD_MS`)이 지나면 `END`가 `KW_ETIMEOUT`으로 오고 나머지는 거절된다. 늦은 답은 `KW_ENOENT`다. 토큰이 있어서 다음 교환으로 가지 않는다.
- 처리 함수는 인터럽트를 막고 `bus.irq_lock`을 잡은 채로 불린다. "아무 데서나"나 "인터럽트에서는 `KW_NO_WAIT`"인 커널 함수, 레지스터, 다른 장치만 쓴다. 같은 컨트롤러의 `kw_i2c_*()`는 부르지 않는다.

두 역할은 한 컨트롤러에서 함께 된다. 다른 컨트롤러가 우리와 이야기하는 동안 우리의 전송은 `KW_EBUSY`다. 그래서 홀드에 답할 스레드가 같은 버스로 전송하면 안 된다. 타깃이 있는 컨트롤러는 절전에 들어가지 않는다. `KW_I2C_TGT_WAKE`를 준 타깃만 있으면 들어가고, 주소가 오면 클록을 잡은 채 `kw_pm_resume()`을 기다린다.

모듈은 자기 포트와 유닛을 `init()`에서 묶고 `exit()`에서 푼다. 풀지 않고 내려가도 로더가 `kw_i2c_map_purge()`와 `kw_i2c_target_purge()`로 정리하고, 진행 중인 교환은 끝까지 거절된다.

### 컨트롤러 드라이버가 할 일

본보기는 `drivers/i2c/xi2c.c`다. `probe()`에서 `kw_i2c_bus_init()` 뒤에 `kw_i2c_target_init()`으로 할 수 있는 것(`KW_I2C_TCAP_*`)과 주소 수를 알린다. 처리기는 `bus.irq_lock`을 잡고 `kw_i2c_target_start()`, `_rx()`, `_tx()`, `_end()`를 부르고 답을 하드웨어에 옮긴다. 표에는 `target_set`과 `target_resume` 둘을 넣는다.

1. IP가 답을 기다리는 동안 클록을 잡거나 FIFO가 있어야 한다. 아니면 늦은 바이트는 `KW_EIO`로 끝나는 오버런이다.
2. 인터럽트 한 번에 끝과 다음 주소가 함께 보이면 끝을 먼저 알린다.
3. `HOLD`를 받으면 클록을 둔 채 그 원인의 인터럽트만 끄고 나온다. `target_resume()`에서 잇는다.

## 기다리기와 잠금

드라이버에는 보통 잠금이 둘 있다.

| 잠금 | 지키는 것 | 잡는 쪽 |
|------|-----------|---------|
| `kw_drv_mutex_t` | 장치. 한 번에 연산 하나 | 연산, `suspend`, `remove` |
| `kw_drv_spin_t` | 처리기와 나누어 쓰는 레지스터와 데이터. 클래스 i2c에서는 클래스 몫의 `bus.irq_lock`이다 | 처리기, 실패 뒤의 정리 |

`kw_drv_wait()`는 두 가지 방식으로 기다린다. 스케줄러가 돌고 장치의 인터럽트 선이 켜져 있으면 스레드가 잠들고 처리기의 `kw_drv_wake()`가 깨운다. 그렇지 않으면(boot, `probe`, `resume`, `remove`) 1마이크로초마다 처리기 함수를 직접 부른다. 드라이버는 어느 쪽인지 알 필요가 없다. 잠들어 있는 동안 모듈 드라이버가 내려가면 코어가 선을 먼저 끄므로, 스레드는 20밀리초 안에 그것을 알아채고 폴링으로 연산을 마친다. `remove`는 잠금에서 그 연산을 기다린다.

| 결과 | 뜻 |
|------|-----|
| `KW_OK` | `kw_drv_wake()`가 불렸다. 성공인지 오류인지는 드라이버가 적어 둔 원인을 본다 |
| `KW_ETIMEOUT` | 시간이 다 되었고, 마지막으로 하드웨어를 한 번 더 보아도 끝나지 않았다. 정한 시간보다 일찍 오는 일은 없다 |
| `KW_EISR` | 인터럽트를 막았거나 스핀락을 잡은 채로 불렀다. 드라이버의 잘못이다 |

인터럽트가 끝내 오지 않았는데 하드웨어는 끝나 있었다면 연산은 성공하고 `kw_drv_irq_missed`가 하나 늘어난다. 이 값이 연산마다 늘면 디바이스트리의 선 번호부터 의심한다. 완료와 시간 초과가 같은 순간이면 멀쩡한 장치에서도 드물게 하나 늘 수 있다.

**처리기가 스핀락을 잡아야 하는 이유.** 시간이 다 되면 `kw_drv_wait()`는 스레드에서 처리기 함수를 부른다. 같은 순간에 진짜 처리기가 다른 코어에서 돌고 있을 수 있다. 잠금이 없으면 이런 일이 생긴다.

1. 진짜 처리기가 원인 레지스터를 읽는다.
2. 스레드는 시간 초과로 연산을 멈추고, 원인을 지우고, 다음 연산을 준비한다.
3. 처리기가 1번에서 읽은 값으로 `kw_drv_wake()`를 부른다. 하드웨어는 아직 일하는 중인데 **다음** 연산이 성공으로 끝난다.

처리기가 원인을 읽기 전부터 깨운 뒤까지 잠금을 잡고, 정리도 같은 잠금 아래에서 하면 2번은 3번이 끝난 뒤에만 일어난다.

짧은 기다림의 기준:

| 길이 | 쓸 것 |
|------|-------|
| 몇 마이크로초 | `kw_drv_udelay()`, `kw_reg_poll32()` |
| 1밀리초 정도까지, 상태 비트 | `kw_reg_poll8/16/32()`. 스레드에서만 |
| 인터럽트가 있는 연산 | `kw_drv_wait()` |
| 인터럽트가 없는 긴 연산 (플래시 지우기) | `kw_drv_sleep()`과 상태 읽기를 되풀이. 횟수를 제한한다 |

`kw_drv_sleep()`은 잠들 수 있으면 틱 단위로 잠들고, 없으면 돈다. 장치 잠금을 잡은 채로 불러도 되지만 스핀락을 잡은 채로는 안 된다.

레지스터의 읽고-고쳐쓰기(`kw_reg_update32()`, `set`, `clear`, `KW_REG_FIELD_SET32()`)는 원자적이지 않다. 처리기도 같은 레지스터에 쓴다면 스핀락을 잡는다. "1을 쓰면 지워지는" 비트가 있는 레지스터에는 쓰지 않는다. 읽은 1을 그대로 써서 남의 원인까지 지우게 된다.

## DMA 버퍼

```
데이터 쓰기 -> kw_dma_map() -> 시작 레지스터 쓰기 -> 완료 -> kw_dma_unmap() -> 데이터 읽기
```

- `kw_dma_map()`과 `kw_dma_unmap()` 사이에 버퍼는 장치의 것이다. CPU는 읽지도 쓰지도 않는다.
- 시작 주소와 길이는 `KW_DMA_ALIGN`(데이터 캐시가 있는 Cortex-M7에서 32, 그 밖에는 4)의 배수여야 한다. 아니면 `KW_EINVAL`이고 아무것도 매핑되지 않는다. 이때 드라이버 자신의 `KW_DMA_BUF()`를 거치거나 DMA 없이 처리한다.
- 장치가 닿지 않는 메모리도 `KW_EINVAL`이다. 버퍼는 디바이스트리의 메모리 노드 하나(`kw_dt_ram[]`, `kw,no-dma`인 것은 뺀다) 안에 있어야 하고, 장치가 **쓰는** 버퍼는 실행 중인 펌웨어의 이미지와 겹치면 안 된다. ROM이나 레지스터, 디바이스트리에 없는 외부 RAM은 매핑되지 않는다. DMA로 쓸 외부 RAM은 메모리 노드로 적는다.
- 하드웨어에 시작을 쓰기 바로 앞에서 `kw_dma_ram_ok(버스 주소, 길이, 방향)`로 한 번 더 본다. 스스로 버스 마스터가 되는 드라이버가 서술자를 만들면, 그 합과 주소가 매핑한 것과 같은지도 본다(`drivers/mmc/dw_mshc.c`의 `dw_dma_start()`). 틀리면 `kw_guard_trip()`의 결과인 `KW_EGUARD`를 돌려주고 시작하지 않는다. `kw_dma_start()`는 이미 그렇게 한다. 장치 쪽 주소가 [DMA에 닫힌 레지스터](#dma에-닫힌-레지스터)여도 거절한다.
- 네 함수는 모든 빌드에서 완전한 메모리 배리어다. 드라이버에 배리어를 따로 넣지 않는다.
- `unmap`은 하드웨어가 멈춘 **뒤에**, 성공, 오류, 시간 초과의 모든 경로에서 부른다. `remove()` 뒤까지 남는 매핑은 없다. 예외는 하나, 멈추지 못했고 버스에서 떼어 놓을 방법도 없는 하드웨어의 것이다.

버스를 스스로 쓰는 하드웨어(DMA 채널, eMMC 호스트의 내부 DMA)는 시작시킬 수 있는 레지스터 쓰기부터 다음 가운데 하나까지 메모리의 주인이다.

| 증거 | 뜻 | 버퍼 |
|---|---|---|
| 확인된 멈춤 | 자기 상태가 "멈췄다"고 하고, 같은 순서에서 읽은 0이 아닌 레지스터가 0도 모두 1도 아니다 | `unmap` |
| 울타리 | 다른 무엇이 버스에서 떼어 놓고 계속 그렇게 둔다: 꺼 둔 요청 선과 한 번의 멈춤 대기 시간, 또는 다시 켜지 않을 버스 클록 | `unmap`. 채널이나 컨트롤러는 돌려받지 못한다 |
| 아무것도 없음 | 아직 읽고 쓸 수 있다 | 매핑된 채로 둔다. 부른 쪽에 돌아가는 버퍼에 쓸 수 있다면 `kw_fatal_hook(7)` |

계속 매핑해 두는 서술자 표는 이렇게 고친다.

```c
kw_dma_sync_for_cpu(d->list_bus, sizeof d->list, KW_DMA_TO_DEVICE);
d->list[0].src = src_bus;
kw_dma_sync_for_device(d->list_bus, sizeof d->list, KW_DMA_TO_DEVICE);
kw_reg_write32(base + X_START, 1u);             /* 여기서야 시작한다 */
```

## DMA 컨트롤러를 쓰는 드라이버

PL080, DMA-330, DMA-250 같은 DMA 컨트롤러는 클래스 `dma`의 장치이고, 그 채널을 쓰는 드라이버가 소비자다. 함수의 계약은 `kw/drivers/dma.h`에 있다. 소비자의 소스는 어느 컨트롤러인지 모른다. 파생 칩에서 컨트롤러가 바뀌면 디바이스트리의 `dmas`만 다시 쓴다.

- `probe`에서 `kw_dma_request()`로 채널을 잡고, 주변장치의 요청 문턱값을 `kw_dma_burst()`가 돌려준 값으로 맞춘다. 전송의 `burst`도 같은 값이다. 다른 값은 반올림하지 않고 `KW_EINVAL`이다.
- `kw_dma_start()`가 먼저고, 주변장치의 DMA 요청은 그 뒤에 켠다. 끝에는 요청을 먼저 끄고 `kw_dma_stop()`을 부른다.
- **전송의 결과는 언제나 `kw_dma_stop()`이 말해 준다.** 콜백은 스레드를 깨우기만 한다. `KW_OK`에 남은 바이트 0이면 다 온 것이고, `KW_EIO`면 버스 오류다.
- `kw_dma_stop()`이 `KW_ETIMEOUT`이면 하드웨어가 멈췄다고 확인해 주지 않은 것이다. 자기 주변장치의 요청을 멈추기 **전에** 껐고 계속 꺼 둔다면 그 버퍼는 소비자의 것이다: `unmap`하고, 그 장치는 더 이상 DMA를 쓰지 않으며, `kw_dma_release()`로 채널을 돌려준다. 메모리에서 메모리로 가는 전송의 버퍼는 매핑된 채로 둔다. 그런 버퍼는 소비자 자신의 것에서 고른다.
- `kw_dma_release()` 뒤에는 결과가 무엇이든 채널이 소비자의 것이 아니고 콜백도 오지 않는다. `KW_ETIMEOUT`이면 클래스가 그 채널을 "잃은 채널"로 갖고 있다. 그동안 컨트롤러는 절전하지도 해제되지도 않는다(`KW_EBUSY`). 하드웨어가 멈춘 뒤의 첫 `kw_dma_request()`가 넘겨받는다.
- 잠금 순서는 컨트롤러가 먼저, 소비자의 스핀락이 나중이다. 콜백은 컨트롤러의 잠금 안에서 불리므로, 콜백이 잡는 스핀락을 쥔 채로 `kw_dma_*()`를 부르지 않는다.
- `kw_drv_wait()`에 주는 함수는 자기 처리기보다 `kw_dma_poll(cfg->dma)`을 먼저 부른다. 그래야 부팅 중에도, 인터럽트를 놓쳤을 때도 끝난다.

이대로 쓴 드라이버가 `tests/drivers/dma/dmatest.c`이고, 클래스가 컨트롤러 드라이버에 바라는 것을 모두 갖춘 가장 작은 드라이버가 `tests/drivers/dma/simdma.c`다. 새 컨트롤러는 `tests/drivers/dma/dma_bench.h`의 벤치를 채워 공통 시험을 그대로 통과해야 한다.

### DMA에 닫힌 레지스터

DMA 채널은 다른 모든 검사를 지나쳐 레지스터에 쓸 수 있다. 그래서 다음 레지스터는 어떤 전송도 읽거나 쓰지 못한다. 꺼 둔 노드의 것도 같다.

- eMMC 호스트: 명령 하나가 저장 장치를 지운다.
- 플래시가 달린 SPI 컨트롤러.
- DMA 컨트롤러 자신: 채널 레지스터로 가는 전송은 다음 전송을 만든다.

어느 자리인지는 `devicetree_report.txt`의 "register blocks closed to DMA"에 나온다. DMA 컨트롤러가 없거나 앞의 두 가지가 없는 보드에서는 닫히는 것도, 드는 코드도 없다. 예외는 하나다. 플래시가 달린 SPI 컨트롤러의 **데이터 레지스터**는 그 노드의 `dmas`에 적힌 채널에만, 그 버스를 잡고 있는 스레드에만 열린다. `drivers/spi/spi_dma.c`가 `drivers/dma/dma_owner.h`의 문으로 들어온다.

그 문을 지나는 데이터 전송은 채널마다 약 450클록이 더 든다(Cortex-M3 한 코어, 시뮬레이터). `kw,dma-min` 바이트가 넘는 전송에 한 번씩이다.

| 언제 | 무엇을 보나 | 틀리면 |
|---|---|---|
| 빌드 | 디바이스트리, 이미지에 든 드라이버의 소스([소스 검사](#소스-검사)), 오브젝트의 심볼(`scripts/kwlint.py`), 모듈에 내보내는 이름 | 빌드가 멈춘다 |
| `kw_dma_start()` | 부른 쪽이 말한 장치 쪽 주소 | `KW_EGUARD`. 기록하고(`KW_GUARD_SITE_DMA`) 채널을 건드리지 않는다 |
| 컨트롤러 드라이버의 `start()` | 클래스 코어가 부른 것인지, 그리고 하드웨어에 쓸 두 주소와 길이 | `KW_EGUARD`. 앞의 것은 `KW_GUARD_SITE_DMA_PASS`, 뒤의 것은 `KW_GUARD_SITE_DMA`로 기록하고 아무것도 건드리지 않는다 |
| 컨트롤러 드라이버의 `stop()`, `left()` | 있는 채널인지. 채널 번호도 주소다: 없는 번호의 레지스터는 옆 장치의 것이고, 멈추는 함수는 거기에 쓴다 | `KW_EGUARD`(`left()`는 0), `KW_GUARD_SITE_DMA_PASS`로 기록하고 아무것도 건드리지 않는다 |
| 처리기가 전송을 이어 가기 앞 | 하드웨어나 프로그램이 지금 갖고 있는 주소 | 채널을 멈추고 `done(KW_EIO)`, 기록한다 |
| 컨트롤러를 켜고 끄는 함수 | 드라이버 코어가 지금 이 장치를 켜거나 끄는 중인지 | `KW_EGUARD`, `KW_GUARD_SITE_DMA_PASS`로 기록한다 |

플래시의 데이터가 지나가는 채널은 그 SPI 버스를 잡고 있는 스레드만 멈출 수 있다. 다른 쪽의 `kw_dma_stop()`, `kw_dma_release()`, 시간이 다 된 `kw_dma_wait()`는 `KW_EPERM`이고 전송은 그대로 간다. 기록은 남지 않는다. 막지 않으면 플래시 드라이버가 잘린 페이지를 다 쓴 것으로 안다. 다른 소비자의 채널은 이렇게 지키지 않는다.

`dev->api`에서 `start`를 꺼내 부르면 주소가 옳아도 셋째 줄에서 막힌다. 기록이 남으면 리셋할 때까지 모든 저장 장치의 쓰기가 멈춘다([저장 장치](storage.md)).

소비자가 지킬 것이 둘 있다. `kw_dma_start()`가 대신 봐 주지 않는다.

- **장치 쪽 주소는 디바이스트리에서 온 상수여야 한다.** `kw_dma_start()`는 그 주소가 닫힌 자리인지만 본다. 닫히지 않은 다른 주소, 예를 들어 RAM을 레지스터라고 적으면 그대로 시작한다. 주변장치 쪽 주소는 나아가지 않으므로 틀려도 그 한 자리의 `width`바이트만 바뀐다.
- **`struct kw_dma_xfer`는 호출이 돌아올 때까지 바꾸지 않는다.** 여러 코어가 함께 쓰는 변수에 두지 않고 부르는 함수의 스택에 둔다. 닫힌 자리가 있는 보드에서는 `kw_dma_start()`가 먼저 복사하므로, 처리기나 다른 코어가 도중에 고쳐도 검사한 주소만 하드웨어에 간다. 닫힌 자리가 없는 보드에서는 복사하지 않고, 검사한 뒤에 다시 읽는다.

DMA 컨트롤러의 드라이버를 쓸 때는 다음을 지킨다. 매크로의 계약은 `kw/drivers/dma.h`에 있고, 닫힌 자리가 없는 이미지에서는 모두 0바이트다.

```c
static int x_start(const struct kw_device *dev, uint32_t chan, const struct kw_dma_xfer *x, uint32_t wl)
{
    const int issue = KW_DMA_ISSUE(X_ANY_CLOSED, dev, chan, x, wl, X_CLOSED_LO, X_CLOSED_HI);
    ...
    if (issue != KW_OK)
        return issue;                   /* 레지스터도, 목록이나 프로그램의 바이트도 쓰기 전에 */
```

- `start()`의 **첫 문장**이 `KW_DMA_ISSUE()`다. `probe()`와 `resume()`은 `KW_DMA_LIFE(X_ANY_CLOSED, dev, KW_DMA_LIFE_START)`, `suspend()`와 `remove()`는 `KW_DMA_LIFE_STOP`으로 먼저 묻는다. `stop()`과 `left()`의 첫 문장은 `KW_DMA_SLOT(X_ANY_CLOSED, dev, chan, X_SLOTS)`다. `X_SLOTS`는 상수다: `nchan`은 RAM에 있다. 빠뜨리면 [소스 검사](#소스-검사)가 빌드를 멈춘다.
- 하드웨어가 한 번에 끝내지 못하는 전송을 **소프트웨어가 이어 가는 곳**마다, 레지스터나 프로그램에서 주소를 다시 읽어 `KW_DMA_REISSUE()`로 묻는다. `drivers/dma/dma250.c`의 `dma250_again()`(긴 전송의 다음 명령)과 `drivers/dma/pl330.c`의 `pl330_again()`(고리의 다음 바퀴)이 예다. 이 자리는 도구가 찾지 못한다. 시험으로 지킨다: `tests/drivers/dma/test_dma_closed.c`.
- 닫힌 자리가 있는 보드에서는 드라이버를 모듈로 실을 수 없다. 마지막 검사가 펌웨어 안에 있어야 한다.

**소프트웨어가 막지 못하는 것**: DMA 컨트롤러의 레지스터에 CPU로 직접 쓰는 것. 마지막 검사 뒤에 하드웨어가 스스로 읽는 RAM을 고치는 것(PL080의 목록, DMA-330의 프로그램, DMA-250의 문맥 메모리)과, 드라이버가 RAM에 적어 둔 그 목록과 프로그램의 시작 주소(`lli_bus`, `prog_bus`)를 고치는 것. 이 검사의 변수나 장치 상태를 일부러 고치는 것. `stop`을 `dev->api`에서 꺼내, 있는 채널에 부르는 것: 전송이 끊기고 그 소비자가 오류를 받는다. 권한이 있는 코드에는 MPU도 소용없고, CPU의 MPU는 버스 마스터를 가두지 않는다.

### DMA-330의 프로그램 읽기

DMA-330(`arm,pl330`)에는 주소와 길이를 적는 레지스터가 없다. 채널마다 스레드가 하나 있어 메모리의 작은 프로그램을 실행하고, 드라이버가 전송마다 그 프로그램을 쓴다(`struct pl330_data`의 `prog[채널]`, 많아야 65바이트). 전송이 이상하면 디버거로 그 바이트들을 떠서 풀어 본다.

```sh
python3 scripts/kwpl330.py dis --base 0x20001240 prog.bin      # 명령을 한 줄씩. CPCn과 바로 비교할 수 있는 주소로
python3 scripts/kwpl330.py check --chan 1 prog.bin             # 드라이버가 쓰는 형식이 맞는지, 무엇을 옮기는지
```

- `KW_CFG_DRIVER_DEBUG=1`이면 마지막 채널 오류의 종류(FTRn)와 그 명령의 주소(CPCn)가 `fault[]`에 남는다.
- `probe`가 `KW_ENODEV`면 `reg`가 매니저 스레드의 보안 상태와 다른 창일 수 있다. 그 창에서는 모든 레지스터가 0으로 읽힌다.
- 첫 요청에서 영원히 기다리면 요청 인터페이스가 `DMAFLUSHP`에 답하지 않는 것이다: `arm,pl330-broken-no-flushp;`. 주변장치가 버스트 요청만 내면 `arm,pl330-periph-burst;`를 준다. 이것이 빠지면 전송이 요청을 기다리지 않고 달려가 FIFO가 넘치거나 빈다.
- `kw_dma_stop()`이 말하는 남은 바이트는 실제보다 작지 않다. 요청을 기다리다 멈춘 전송(더 오지 않는 수신)에서는 정확하고, 달리던 전송에서는 아직 버스에 나가지 않았을 수 있는 쓰기를 남은 것으로 센다: 주변장치 전송은 버스트 하나, 메모리 복사는 컨트롤러의 쓰기 대기열만큼.
- **리비전 r1p0, r1p1의 오류 784573**: 버스트 요청을 기다리는 전송을 `kw_dma_stop()`으로 멈추면, 그 주변장치가 다음 버스트 요청을 낼 때까지 컨트롤러가 단일 요청을 듣지 않는다. 버스트 하나보다 짧은 다음 전송은 끝나지 않는다. 시간 초과로 멈추는 수신은 이 리비전에서 `burst`를 1로 쓰거나, 길이를 버스트 하나 이상으로 한다.
- 컨트롤러는 프로그램을 특권 명령 읽기로 가져간다. 데이터 RAM을 그렇게 읽을 수 없는 칩이면 모든 전송이 `KW_EIO`로 끝난다.

### 소스 검사

드라이버가 마지막 검사를 묻는지는 `scripts/kwcheck.py`가 소스를 읽어 확인한다. **이미지를 만들 때마다** 그 이미지에 든 드라이버를 본다. 이 트리의 `drivers/`에 있든 트리 밖(`--root`, `--app`)의 `drivers/`에 있든 같다. 빠진 것이 있으면 파일과 줄을 말하고 빌드가 멈추며 `.bin`이 생기지 않는다.

이미지에 들지 않은 소스까지 보려면 직접 돌린다. 이 트리의 소스는 시험 `tool.sources`가 이렇게 본다(`kw check`, 타깃 `check-tools`와 `check-all`).

```sh
python3 scripts/kwcheck.py sources ../xy          # drivers/와 dts/bindings/가 있는 디렉터리
```

찾은 것이 없으면 아무것도 나오지 않고 종료 상태가 0이다. 이 명령은 저장 장치와 관계없는 규칙도 본다. eMMC 호스트와 플래시의 드라이버는 바인딩의 클래스로 알아보므로, 직접 돌릴 때는 바인딩도 그 디렉터리에 있어야 한다.

검사가 보지 못하는 것: `drivers/`가 아닌 곳에 둔 소스, 모듈과 호스트 시험에 넣은 소스, 드라이버가 포함하는 헤더 안의 코드. 드라이버는 `drivers/` 아래의 `.c`에 쓴다.

## 모듈로 싣는 드라이버

드라이버를 펌웨어 대신 모듈에 넣을 수 있다 (`KW_CFG_DRIVER_MODULES=1`). 소스는 같다. 빌드하고 싣는 방법과 완전한 예는 [모듈 작성 안내서](modules.md#디바이스트리의-장치를-맡는-드라이버)에 있다. 장치를 쓰는 스레드가 있을 때 절전과 언로드가 어떻게 되는지도 [거기](modules.md#쓰는-중에-재우고-내리기)에 표로 있다.

- 바인딩의 `data-words`만큼의 RAM을 펌웨어가 장치마다 미리 잡아 둔다. 모듈은 예제 끝의 `_Static_assert`로 그 크기와 정렬(`KW_DEV_DATA_ALIGN`)이 맞는지 검사한다.
- 그 RAM은 `probe`마다 0이다. 앞의 드라이버나 실패한 `probe`가 남긴 값은 코어가 먼저 지운다. `resume` 앞에서는 지우지 않는다. 내장 드라이버의 데이터는 리셋 때 한 번 0이다.
- 데이터의 맨 앞에 클래스의 구조체가 있으면 클래스 코어가 `probe`마다 `kw_drv_class_part(dev, 크기, &잠금)`으로 알린다. 그 부분은 참조 없이 부르는 스레드도 쓴다. 드라이버가 바뀌는 순간에도 그 잠금을 기다리거나, 막 넘겨받았거나, 이제 잡으려는 스레드가 있을 수 있다. 그래서 그 부분은 첫 `probe`부터 계속 남는다. 데이터를 지울 때도 지우지 않고, 잠금도 다시 만들지 않는다. 돌려준 값이 1이면 처음이므로 세마포어 같은 다른 커널 객체도 만든다. 0이면 커널 객체는 그대로 두고 나머지 값만 새로 채운다.
- `kw_driver_unregister()`는 `remove` 뒤에 그 잠금을 가졌거나 기다리는 스레드가 모두 나갈 때까지 기다린다. `KW_CFG_MOD_KILL_WAIT_MS` 안에 나가지 않으면 `KW_EBUSY`이고 드라이버의 모듈은 실린 채로 남는다. 장치는 이미 멈추어 `KW_DEV_FAILED`이고, 나중에 다시 부르면 이어서 끝난다. `remove`는 한 번만 불린다.
- 모듈의 시작 함수는 클래스의 등록 함수를, 끝 함수는 `kw_driver_unregister()`를 부른다. 클래스의 등록 함수를 거쳐야 한다. 그 함수의 키에 `struct kw_driver`, 클래스의 연산 표, 데이터의 맨 앞에 품는 클래스의 구조체가 들어 있어서, 그중 하나라도 다른 펌웨어는 이 모듈을 싣기 전에 `KW_ENOSYM`으로 거절한다. `kw_driver_register()`를 직접 부르면 `struct kw_driver`가 다른 것만 걸린다. 그것은 클래스 `none`의 드라이버만 쓴다.

```c
static int  xdigest_mod_init(void) { return kw_digest_driver_register(&kw_drv_xdigest, KW_DT_COMPAT_XDIGEST); }
static void xdigest_mod_exit(void) { (void)kw_driver_unregister(&kw_drv_xdigest); }
```

- `KW_DT_COMPAT_XDIGEST`는 compatible 문자열과 `struct xdigest_cfg`의 배치에서 나온 번호다. 바인딩이 다른 펌웨어는 이 드라이버에 장치를 주지 않는다.
- 드라이버를 기다리는 장치에 대한 클래스 호출은 `KW_ENODEV`를 돌려준다. 등록하면 드라이버의 표가 장치에 걸리고, `probe`가 실패하거나 드라이버가 내려가면 다시 떼어진다.
- 참조(`kw_dev_get()`)가 있거나 절전 중이거나 다른 드라이버의 장치가 쓰고 있으면 `kw_driver_unregister()`는 `KW_EBUSY`이고 아무것도 바뀌지 않는다.
- 클래스 `none`의 드라이버에는 표가 없다. `.api`를 채워서 등록하면 `KW_EINVAL`이다.
- 모듈의 코드가 잡은 참조는 코어가 그 모듈의 것으로 적어 둔다(모듈 전체에서 8개까지). 부른 스레드가 아니라 부른 코드가 속한 모듈이 주인이다. 모듈에서 `kw_dev_get()`과 `kw_dev_put()`은 자기 이미지의 시작 주소를 함께 넘긴다. 반환 주소로는 알 수 없다. ARMv7-M에서 함수의 마지막 호출은 점프가 되어, 반환 주소가 부른 쪽의 부른 쪽을 가리킨다. 펌웨어 안의 참조는 세기만 한다. 프로그램이 강제로 끝나면 적재기가 `kw_dev_purge()`로 되돌리고, 클래스에 남긴 콜백과 타이머 알람은 `kw_dev_cb_purge()`가 거둔다.
- 모듈에서는 `probe(dev)`로 전달받은 장치, `kw_dev_find_class()`로 찾은 포인터 또는 `kw_flash_find()`처럼 이름으로 얻은 클래스별 핸들을 사용한다.
- 모듈이 쓸 수 있는 함수는 묶음 `device`와 `device_drv`다. 줄은 `drivers/core/*.c`의 함수 옆에 있다. `KW_API()`로 표를 읽는 코드는 모듈에 두지 않는다.

## 파생 칩과 보드

바탕과 거의 같은 칩이나 보드는 **다른 것만** 디바이스트리에 적는다. 드라이버의 C 소스는 한 줄도 바뀌지 않는다. 문법과 명령은 [디바이스트리 안내서](devicetree.md#파생-칩과-보드)에 있고, 여기서는 드라이버 쪽에서 본 것만 적는다.

| 파생에서 달라진 것 | 적는 곳 | 드라이버가 할 일 |
|--------------------|---------|------------------|
| 주소, 인터럽트 선, 클록 번호 | 노드를 지우고 같은 라벨로 다시 | 없다. 모두 `cfg`에서 온다 |
| 클록이 더 많거나 적다, 게이트 비트가 다르다 | `kw,reg-clocks` 노드의 자식 | 없다. 표가 따라간다. 지운 클록이 남의 부모면 `probe`가 `KW_EINVAL` |
| 장치가 없어졌다 | `status = "disabled"`, 별명도 지운다 | 없다. 마지막 장치면 클래스 코드와 묶음까지 이미지에서 빠진다 |
| 같은 클래스의 다른 IP가 하나 더 있다 | 새 노드와 그 드라이버 | 없다. 장치마다 자기 표로 간다 |
| FIFO 깊이, 채널 수처럼 IP를 만들 때 정하는 값 | 하드웨어가 알려 주면 읽는다. 아니면 바인딩의 속성 | 상수로 적지 않는다 |
| 이름만 다른 변형 | 바인딩에 `compatible`을 더하고 값은 `by-compatible` | `cfg`의 값을 쓴다 |
| 실리콘 개정판의 결함 | 그 개정판의 `soc.dtsi`에 `<회사>,erratum-<이름>;` | 바인딩의 `flags`에 비트 하나, 코드에 `if (cfg->flags & ...)` 하나 |
| 버퍼 크기, 선택 기능 | `KW_SOC_CONFIG`, `KW_BOARD_CONFIG`의 옵션 | 옵션으로 연산 표나 `cfg`의 배치를 바꾸지 않는다 |

칩이나 보드의 이름을 묻는 코드는 어디에도 쓰지 않는다(규칙 13). 이름을 묻는 순간 다음 파생마다 소스를 고쳐야 한다.

새 드라이버가 이것을 지키는지는 파생을 하나 만들어 같은 시험을 다시 돌려 보면 안다. 오버레이 하나와 CMake 한 줄이다.

```cmake
kw_add_host_test(drivers_timer_moved ${stub} ${KW_ROOT}/tests/drivers/derived/moved_timer.overlay.dts)
```

- 시험은 모델을 `KW_DT_<라벨>_REG_BASE`, `_IRQ`와 생성된 `cfg`의 값에 맞추어 놓는다. 주소나 번호를 시험에 적으면 이 줄은 통과하지 못한다.
- `tests/drivers/derived/test_chip.c`는 다섯 클래스를 쓰는 애플리케이션 하나를 바탕 칩, 자리를 옮긴 칩, 작은 칩, 결함이 있는 개정판에서 고치지 않고 돌린다. 결함 속성을 빼면 실패하는 것도 확인한다.
- 트리 안의 예: `soc/kwref_arm_s`와 `boards/ref_m3_s`(I2C가 옮겨 가고 UART 하나와 워치독이 없다), `soc/kwref_arm_r1`(결함이 있는 UART), `soc/kwref_arm_b`(다른 DMA 컨트롤러).

## 호스트에서 시험하기

보드 `sim`에서는 `kw/reg.h`의 모든 접근이 가짜 레지스터 버스 `arch/sim/kw_sim_bus.h`로 간다. 버스는 인터럽트 컨트롤러, 지연 타이머, 장치가 보는 메모리도 겸한다. 같은 드라이버 소스를 고치지 않고 시험한다.

- **모델**(`tests/models/<ip>_model.c`)이 하드웨어를 흉내 낸다. 레지스터 표(`kw_regfile.h`)와 콜백 몇 개면 된다. 가장 짧은 예는 `busmaster_model.c`, FIFO와 인터럽트와 DMA가 있는 예는 `regtest_model.c`다.
- **커널 대역**(`tests/harness/kw_stub_kernel.h`)은 드라이버가 쓰는 커널 함수만 스레드 하나로 구현한다. 시간은 가상이고 실행할 때마다 결과가 같다.
- **진짜 커널**에서만 보이는 것이 있다. 스레드가 드라이버 안에서 잠든 동안 다른 코어가 하는 일이다. `tests/drivers/core/test_drv_kernel.c`가 그 예다. 처리기를 원하는 자리에 세워 두고(`kw_sim_watch()`) 다른 코어의 스레드를 움직인다. 장치를 스케줄러 앞에서 켜려면 `kw_test_boot()`를 쓴다.
- **위반**(`kw_sim_violations`): 없는 레지스터, 틀린 접근 폭, 읽기 전용 비트에 쓰기, 매핑하지 않은 메모리의 DMA, 끝나지 않는 인터럽트, 처리기 안에서 기다리기를 버스와 모델과 커널 대역이 센다. 시험은 `kw_sim_violations == 0`과 `kw_sim_dma_live() == 0`으로 끝난다.
- **방해**: `kw_sim_at_access(n, ...)`는 n번째 레지스터 접근 바로 뒤에 함수를 부른다. 이것으로 모든 자리에서 하드웨어를 죽이거나 인터럽트를 일으켜 본다.

`tests/drivers/core/`가 전체 예다: 디바이스트리 오버레이, 바인딩, 드라이버, 시험. 새 드라이버의 시험은 `tests/drivers/<class>/`에 두고, 거기에 `<드라이버>.cmake`를 더한다. 있는 `CMakeLists.txt`는 고치지 않는다.

같은 모델과 드라이버를 Cortex-M3과 Cortex-M0의 기계어로도 시험할 수 있다. `tests/emu/kwsim.py`가 모델을 시뮬레이터 `scripts/kwemu`의 장치로 붙이고, 인터럽트는 벡터 표와 NVIC를 거쳐 온다. 컨트롤러 뒤의 카드처럼 레지스터가 없는 모델은 주소 없이 `attach()`하고, 컨트롤러를 붙일 때 `link=[카드]`로 넘긴다. 예는 `tests/emu/test_drv_m0.py`와 `tests/emu/drv/`다. 커널 전체와 함께 돌리는 예는 `tests/target/drv/`와 `tests/emu/kernel/run_drv.py`이고, 드라이버를 모듈로 싣는 예는 `tests/target/drvmod/`와 `tests/emu/run_drvmod.py`다.

## 자주 하는 실수

| 증상 | 살펴볼 곳 |
|------|-----------|
| 모든 연산이 시간 초과까지 걸리지만 성공하고 `kw_drv_irq_missed`가 는다 | 디바이스트리의 `interrupts` |
| `undefined reference to '<driver>_api'` | 표의 이름이 다르거나 `static`이다 (규칙 12) |
| `kw_driver_register()`가 `KW_EINVAL` | `probe`나 표가 없다, 필수 연산이 `NULL`이다, 인터럽트 선이 있는데 `isr`이 없다 |
| 장치가 `KW_DEV_FAILED`이고 `kw_dev_error()`가 `KW_EINVAL` | 없는 선 번호, 표현할 수 없는 우선순위 |
| 얼마 뒤 인터럽트 선이 꺼지고 `kw_irq_spurious`가 는다 | 처리기가 원인을 지우지 않았거나, 일을 하고도 0을 돌려준다 |
| 시간 초과가 난 다음 연산이 엉뚱한 결과로 성공한다 | 규칙 5와 7의 스핀락 |
| `kw_drv_wait()`가 바로 `KW_EISR` | 스핀락을 잡았거나 인터럽트를 막은 채로 불렀다 |
| `bit-field ... not an integer constant` 오류 | `KW_FIELD_*`의 마스크가 상수가 아니거나 0이다 |
| Cortex-M7에서만 받은 데이터가 옛 값이다 | `kw_dma_unmap()` 전에 읽었거나, `kw_dma_map()`의 `KW_EINVAL`을 무시했다 |
