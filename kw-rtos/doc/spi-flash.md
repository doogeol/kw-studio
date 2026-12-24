# SPI와 SPI NOR 플래시

보드에 SPI 플래시를 붙이고, 프로그램에서 파일 시스템 없이 물리 주소로 읽고 쓰고, 쓰기 보호를 거는 방법을 다룬다. 끝에는 예제 컨트롤러 드라이버 `xspi`를 진짜 SPI 컨트롤러의 드라이버로 바꾸는 순서가 있다. 함수 하나하나의 계약(인자, 결과, 부를 수 있는 곳)은 `include/kw/drivers/flash.h`와 `include/kw/drivers/spi.h`의 주석에 있다.

- [프로그램에서 쓰기](#프로그램에서-쓰기)
- [보드에 적기](#보드에-적기)
- [네 줄로 읽고 쓰기](#네-줄로-읽고-쓰기)
- [쓰기 보호](#쓰기-보호)
- [되돌릴 수 없는 잠금](#되돌릴-수-없는-잠금)
- [보안 레지스터와 고유 번호](#보안-레지스터와-고유-번호)
- [여러 스레드, 전원, 절전](#여러-스레드-전원-절전)
- [아는 칩](#아는-칩)
- [표에 없는 칩](#표에-없는-칩)
- [장치 없이 쓰기: kw/spinor.h](#장치-없이-쓰기-kwspinorh)
- [xspi를 진짜 컨트롤러의 드라이버로](#xspi를-진짜-컨트롤러의-드라이버로)

## 프로그램에서 쓰기

펌웨어 안의 코드, 드라이버 모듈, 프로그램이 같은 소스를 쓴다.

```c
#include <kw/drivers/flash.h>

int demo(void)
{
    const struct kw_device *nor = kw_dev_find("nor0");      /* 펌웨어 안에서는 KW_DT_ALIAS_NOR0 */
    struct kw_flash_info fi;
    uint8_t buf[256];
    int r;

    if (nor == NULL || kw_flash_info(nor, &fi) != KW_OK)
        return KW_ENODEV;
    r = kw_flash_read(nor, 0x3F0000, buf, sizeof buf);      /* 물리 주소 */
    if (r == KW_OK)
        r = kw_flash_erase(nor, 0x3F0000, 0x10000);         /* 64 KiB 명령 하나 */
    if (r == KW_OK)
        r = kw_flash_write(nor, 0x3F00F0, buf, sizeof buf); /* 페이지 경계에서 나누는 것은 드라이버가 한다 */
    return r;
}
```

- 쓰기는 지우지 않는다. 지우지 않은 곳에 쓰면 각 비트는 "옛 값 AND 새 값"이 된다. 지우기의 단위는 `fi.erase_min`이다.
- 지우기는 그 주소에서 쓸 수 있는 가장 큰 명령(64 KiB, 32 KiB, 4 KiB, 칩에 따라 256바이트)을 고른다.
- 모듈은 처음 쓰기 전에 `kw_dev_get()`, 다 쓴 뒤에 `kw_dev_put()`을 부른다.
- 칩이 무엇을 할 수 있는지는 `fi.caps`에 있다. 없는 기능은 `KW_ENOTSUP`이다.

이미지에 싣는 내보내기 묶음은 넷이다: `flash`(읽기, 쓰기, 지우기, 정보), `flash_prot`(보호, 상태 레지스터, 잠금), `flash_sec`(보안 레지스터), `flash_cmd`(명령 하나 보내기).

## 보드에 적기

```dts
#include <kw/dt-bindings/spi_nor.h>

&spi0 {
	status = "okay";

	nor0: flash@0 {
		compatible = "jedec,spi-nor";
		reg = <0>;				/* 칩 선택 번호 */
		size = <0x800000>;			/* 바이트 */
		spi-max-frequency = <50000000>;
		spi-rx-bus-width = <4>;
		spi-tx-bus-width = <4>;
		kw,part = <KW_NOR_GD25Q64E>;		/* 같은 ID를 가진 부품이 여럿일 때만 필요하다 */
	};
};
```

| 속성 | 뜻 |
|------|-----|
| `reg` | 칩 선택 번호 |
| `spi-max-frequency` | 보드와 배선이 견디는 클록. 칩의 한도가 더 낮으면 드라이버가 낮춘다 |
| `spi-rx-bus-width`, `spi-tx-bus-width` | 칩과 컨트롤러 사이에 이어진 데이터 선의 수: 1(기본), 2, 4. 4는 IO2와 IO3가 컨트롤러에만 이어져 있다는 뜻이고, 드라이버가 칩의 quad enable 비트를 켜도 된다는 허락이다 |
| `size` | 용량. 파티션이 넘치는지 검사하는 데 쓰고, 칩이 이보다 작으면 시작하지 않는다. 칩의 ID로 용량을 알 수 없을 때는 꼭 있어야 한다 |
| `kw,part` | 정확한 부품 (`KW_NOR_*`). 다른 ID가 읽히면 장치는 "없음"이 된다 |
| `kw,protect-at-start = <시작 길이>` | 시작할 때마다 정확히 이 범위를 보호한다. 할 수 있는 칩에서는 휘발성으로, 아니면 저장된 값이 다를 때만 쓴다. 칩이 그 범위를 정확히 만들 수 없으면 장치는 실패한다 |
| `kw,permanent-locks;` | 되돌릴 수 없는 잠금을 허락한다 |
| `kw,user-opcodes = <0xAABBCCDD>` | `kw_flash_cmd()`가 보낼 수 있는 명령, 넷까지. 00은 빈 자리 |
| `read-only;` | 쓰기와 지우기를 `KW_EPERM`으로 거부한다 |
| `kw,program-timeout-ms`, `kw,erase-timeout-ms`, `m25p,fast-read` | 표에 없는 칩에서만 쓴다 |

보드의 배선에 대한 조건이 하나 있다. **SoC가 리셋되면 칩 선택 선이 올라가야 한다** (풀업을 달고, 리셋이 핀을 놓아야 한다). 상태 레지스터를 쓰는 짧은 순간에 리셋이 걸렸는데 선이 낮게 남으면, 다음 부트 코드의 첫 바이트가 레지스터의 값으로 들어가서 한 번만 켤 수 있는 비트를 켤 수 있다.

## 네 줄로 읽고 쓰기

따로 할 일은 없다. 시작할 때 드라이버가 노드의 폭, 칩, 컨트롤러가 모두 할 수 있는 가장 빠른 명령을 고른다: EBh(주소도 네 줄), 6Bh, 3Bh(두 줄), 0Bh. 결과는 `fi.lines_rd`, `fi.lines_wr`에 있다. 데이터는 어느 쪽이든 같다.

quad enable 비트는 저장되는 비트다. 꺼져 있으면 칩의 일생에 한 번 켜고, 켜져 있으면 아무것도 쓰지 않는다. 켜지지 않으면(레지스터가 잠겨 있는 등) 더 적은 줄을 쓴다. 드라이버는 이 비트를 끄지 않는다.

드라이버는 명령이 끝난 뒤에도 남는 모드(QPI, 연속 읽기, 4바이트 주소)에 들어가지 않는다. 그래서 언제 리셋되어도 부트 코드의 한 줄짜리 읽기가 동작한다.

## 쓰기 보호

```c
struct kw_flash_range r = { 0, 0x90000 };                   /* 부트 슬롯 */
int e = kw_flash_protect(nor, &r, KW_FLASH_PROT_VOLATILE);

if (e == KW_ERANGE)                                         /* r은 이제 { 0, 0x100000 }: 칩이 할 수 있는 가장 가까운 범위 */
    e = kw_flash_protect(nor, &r, KW_FLASH_PROT_VOLATILE);
```

- 칩은 아무 범위나 보호하지 못한다. 대개 칩의 한쪽 끝에 닿는 범위 하나이고, 크기도 몇 가지뿐이다. 정확히 안 되면 아무것도 바꾸지 않고 `KW_ERANGE`와 함께 "원하는 범위를 품는 가장 작은 범위"를 돌려준다.
- `KW_FLASH_PROT_VOLATILE`은 칩이 리셋될 때까지다. 마모가 없다. `KW_FLASH_PROT_STORED`는 저장된다. Macronix에는 휘발성이 없다.
- 보호된 주소에 쓰거나 지우면 `KW_EPROT`이고 칩에는 아무것도 가지 않는다.
- 지금의 상태는 `kw_flash_protection()`이 칩에서 읽어 온다. `ask`에 범위를 넣으면 `hit`가 그 안에 보호된 바이트가 있는지 알려 준다.
- `KW_FLASH_CAP_UNITS`가 있는 칩은 블록마다 잠글 수도 있다(`KW_FLASH_PROT_SCHEME_UNITS`). 이 방식에서는 전원이 들어올 때마다 모든 블록이 잠겨 있다. 저장해서 쓰려면 `kw,protect-at-start`로 원하는 범위만 남긴다.

보호 범위는 칩에 하나뿐이고 모두의 것이다. 열어 둔 동안에는 모든 스레드가 쓸 수 있다. 업데이트는 보호를 스스로 바꾸지 않으므로, 업데이트를 부르는 응용이 열고 닫는다.

**저장된 보호는 부트 로더에도 걸린다.** 시험 부팅을 기록하는 보드에서 그 기록이 있는 슬롯을 저장된 보호로 덮으면 새 펌웨어는 영영 확정되지 않는다.

## 되돌릴 수 없는 잠금

`kw_flash_seal()`이 유일한 길이다. 종류와, 그 종류로 만든 열쇠를 함께 주어야 한다.

```c
kw_flash_seal(nor, KW_FLASH_SEAL_SEC(0), KW_FLASH_SEAL_KEY(KW_FLASH_SEAL_SEC(0)));   /* 보안 레지스터 0을 영구히 읽기 전용으로 */
```

| 종류 | 뜻 |
|------|-----|
| `KW_FLASH_SEAL_SR_POWER` | 상태 레지스터를 전원이 꺼질 때까지 잠근다. 유일하게 되돌아오는 종류 |
| `KW_FLASH_SEAL_SR_PERM` | 상태 레지스터를 영구히 잠근다 |
| `KW_FLASH_SEAL_SEC(n)` | 보안 레지스터 n을 영구히 읽기 전용으로 한다 |
| `KW_FLASH_SEAL_BOTTOM` | Macronix: 보호 범위를 영구히 주소 0부터 센다. 그 전에는 0에서 시작하는 범위를 보호할 수 없다(`KW_EPERM`) |
| `KW_FLASH_SEAL_UNITS` | Macronix: 영구히 블록마다 잠그는 방식으로 바꾼다 |

영구 잠금은 보드의 `kw,permanent-locks`가 있고 부품을 정확히 알 때만 된다. 보호된 부트 슬롯(`kw,index` 1~4)을 얼리는 잠금은 `KW_EPERM`이다. 그것이 정말 원하는 것이면 `KW_FLASH_SEAL_KEY_SLOTS()`로 만든 열쇠를 준다. 다시 부르는 것은 해가 없다: 이미 잠겨 있으면 아무것도 쓰지 않는다.

상태 레지스터를 쓰는 코드는 드라이버 안에 하나뿐이다. 쓰기 전에 두 번 읽어 견주고, 저장할 값은 시작할 때 읽어 둔 저장 값으로 만들고, 한 번만 켤 수 있는 비트는 부른 쪽이 그 이름을 대지 않으면 켜지 않는다.

## 보안 레지스터와 고유 번호

`kw_flash_sec_read()`, `_write()`, `_erase()`는 보안 레지스터 전부를 `sec_count * sec_size` 바이트의 한 영역으로 본다. Macronix의 OTP 영역은 지울 수 없다. `kw_flash_uid()`는 칩의 고유 번호를 준다(Macronix에는 없다).

클래스가 모르는 명령은 보드가 `kw,user-opcodes`에 적어 두면 `kw_flash_cmd()`로 보낼 수 있다. 모드나 잠금을 바꾸는 명령은 적어도 보내지 않는다. 배열을 쓰거나 지우는 명령을 적으면 모든 주소에 닿으므로 조심한다.

## 여러 스레드, 전원, 절전

- 드라이버에는 잠금이 따로 없다. SPI 버스의 잠금이 칩도 지킨다.
- 지우기는 칩이 일하는 동안 버스를 놓는다. 같은 버스의 다른 칩과 다른 장치는 그대로 돈다. 드라이버는 2~10 ms마다 버스를 잠깐 잡고 상태를 본다.
- 지우는 중인 **같은 칩**을 다른 스레드가 쓰려고 하면 돌고 있는 명령이 끝날 때까지 기다린다(길어야 `fi.ms_erase_64k` 밀리초). 여러 명령으로 된 긴 지우기에서는 기다리던 스레드가 다음 명령보다 먼저 들어간다. 칩이 끝나지 않으면 가장 긴 지우기 시간의 10배에서 `KW_ETIMEOUT`이 된다.
- 지우던 스레드를 죽여도 잠긴 것이 남지 않는다. 다음에 그 칩을 쓰는 쪽이 끝을 확인한다.
- 긴 쓰기는 4 KiB마다 버스를 놓는다. 스케줄러가 돌기 전에는 기다리는 동안 잘 수 없으므로 지우기도 버스를 잡은 채로 끝까지 본다.
- 플래시 두 개는 장치 두 개다. 한 버스의 칩 선택 둘에 달아도 되고 컨트롤러 둘에 하나씩 달아도 되며, 업체가 서로 달라도 된다. 보호, 보안 레지스터, 파티션은 칩마다 따로다.
- 네 바이트 배수의 주소에 있는 버퍼로 `kw,dma-min`(기본 128)바이트 이상을 읽거나 쓰면 DMA가 옮긴다(컨트롤러에 `dmas`가 있을 때). 버퍼의 주소가 어긋나면 결과는 같고 CPU가 옮긴다.
- 두 스레드가 같은 곳을 쓰면 순서는 정해지지 않는다. 필요하면 파일 시스템을 쓰거나 스스로 잠근다.
- 칩이 데이터시트의 시간보다 오래 바쁘면 `KW_ETIMEOUT`이다. 그 뒤의 호출은 상태를 한 번 보고, 아직 바쁘면 같은 답을 준다. 바쁜 칩이 돌려주는 FFh가 데이터로 전해지는 일은 없다.
- `kw_pm_suspend()`는 돌고 있는 명령이 끝나기를 기다린다. 남은 부분이 있는 지우기는 `KW_ENODEV`로 끝난다. 깨어날 때 칩은 새로 시작한다: 휘발성 보호는 사라지고 저장된 설정과 `kw,protect-at-start`가 적용된다.
- 지우거나 쓰는 중에 전원이 끊기면 그 부분의 내용은 알 수 없다. 상태 레지스터를 저장하는 중에 끊기면 옛 값, 새 값, 둘이 섞인 값 중 하나가 남는다. 다음 시작에서 `kw_flash_protection()`으로 볼 수 있다.

이미지가 플래시를 읽기만 한다면 `KW_CFG_SPI_NOR_READ_ONLY=1`로 코드를 약 4 KB 줄인다.

## 아는 칩

| 제조사 | 부품 |
|--------|------|
| Winbond | W25Q32JV, W25Q64JV, W25Q128JV (ID가 40h와 70h인 것), W25Q64JW |
| GigaDevice | GD25Q16E, GD25Q32E, GD25Q64E, GD25Q64H, GD25Q128E, GD25LQ128E |
| Puya | P25Q80H, P25Q16H, P25Q32H, P25Q32SH, P25Q128H, PY25Q32HB, PY25Q64HA, PY25Q128HA |
| Macronix | MX25L3233F, MX25L6433F, MX25L12833F, MX25L12835F, MX25U6432F, MX25U12832F, MX25R6435F |

값은 데이터시트에서 왔다. **실제 칩에서 재 본 것은 없다.** ID를 나누어 쓰는 부품은 `kw,part`로 이름을 대지 않으면 공통된 기능만 쓰고 영구 잠금을 거부한다. P25Q32H의 주문 옵션 "D"는 반드시 이름을 대야 한다.

16 MiB보다 큰 칩은 시작하지 않는다(`KW_ENOTSUP`). 주소가 3바이트이기 때문이다.

## 표에 없는 칩

아무것도 하지 않아도 한 줄로 읽기, 쓰기, 4 KiB 지우기는 된다. 용량은 칩의 SFDP 표, ID, 노드의 `size` 순서로 정한다. 나머지는 모두 `KW_ENOTSUP`이다.

칩의 기능을 모두 쓰려면 보드에 `boards/<보드>/nor_parts.c`를 둔다. 공유 파일은 고치지 않는다.

```c
#include "flash/spi_nor_parts.h"

const struct spi_nor_part kw_board_nor_parts[] = {
    { { 0xAA, 0x40, 0x17 }, 0xC0, NOR_FAMILY_BOARD | 0, 0 },        /* ID, 부품 번호(0xC0~0xFF), 계열, 플래그 */
};
const uint32_t kw_board_nor_nparts = 1;
const struct spi_nor_family kw_board_nor_families[] = {
    { .sr = NOR_QE_31H | NOR_R3_11H, .prot = NOR_P_A | NOR_P_VOL, .guard = { 0x83, 0xBF, 0x1F },
      .t_w = 15, .t_pp = 3, .t_4k = 40, .t_64k = 20, .mhz = 104, .mhz4 = 80 },
};
```

세 이름이 모두 있어야 한다. 각 비트의 뜻은 `drivers/flash/spi_nor_parts.h`에 있다. 데이터시트를 읽고 확인한 것만 적는다. 모르는 기능은 0으로 두면 `KW_ENOTSUP`이 된다. 특히 `guard`에는 잠금 비트, quad enable, 예약된 비트를 모두 넣는다.

## 장치 없이 쓰기: kw/spinor.h

디바이스트리에 플래시를 적지 않는 펌웨어, 드라이버 모델이 없는 작은 펌웨어는 칩 선택과 바이트 전송 함수 둘만 주면 파일 시스템용 블록 장치를 얻는다.

```c
#include <kw/kw_fs.h>
#include <kw/spinor.h>

static kw_spinor_t chip = { .select = spi_cs, .xfer = spi_xfer, .ctx = &spi1 };

kw_spinor_init(&chip, 0);
kw_fs_mount(&fs, &chip.dev, 1);
```

한 줄, 4 KiB 지우기만 쓴다. 보호, 네 줄, 보안 레지스터는 없다.

## xspi를 진짜 컨트롤러의 드라이버로

`drivers/spi/xspi.c`는 완전한 예제다. **레지스터는 시뮬레이션을 위해 지어낸 것이고 실제 칩과 관계가 없다.** 가장 흔한 종류를 나타낸다: 시프트 레지스터와 FIFO 두 개, 소프트웨어가 다루는 칩 선택, DMA 컨트롤러로 가는 요청 선 두 개. 인터럽트 선은 없다.

| 오프셋 | 이름 | 비트 |
|--------|------|------|
| 0x00 | `CTRL` | 0 `EN`(0이면 FIFO를 비우고 멈춘다), 1 `CPHA`, 2 `CPOL`, 3 `LSBF`, 4 `CSHIGH`, 10:8 칩 선택 번호, 13:12 `LINES`(0 한 줄, 1 두 줄, 2 네 줄), 14 `DIROUT`(여러 줄일 때 1이면 보낸다), 15 `RXDIS`(받은 바이트를 버린다), 16 `CSON` 칩 선택 |
| 0x04 | `CLKDIV` | 15:0. 클록 = 입력 / (2 x (`CLKDIV` + 1)) |
| 0x08 | `DATA` | 쓰면 송신 FIFO에 넣고, 읽으면 수신 FIFO에서 꺼낸다. 8비트로도 접근한다 |
| 0x0C | `STATUS` | 0 `BUSY`, 1 `RXVALID`, 2 `TXNF`, 3 `RXOVR`(1을 써서 지운다), 13:8 수신 FIFO에 든 수, 21:16 송신 FIFO에 든 수 |
| 0x10 | `FIFOCFG` | 5:0 수신 문턱, 13:8 송신 문턱, 16 수신 DMA 요청, 17 송신 DMA 요청 |
| 0x14 | `CAPS` | 7:0 FIFO 깊이, 9:8 데이터 선, 10 `RXDIS`가 있다 |

바꾸는 순서:

1. `drivers/spi/xspi.{c,h}`와 `dts/bindings/spi/xspi.json`을 새 이름으로 복사하고, `compatible`, 레지스터, 속성을 그 컨트롤러의 것으로 바꾼다. 인터럽트를 쓰면 바인딩에 `"isr": true`를 넣는다.
2. 구조는 그대로 둔다. `xspi_can()`은 레지스터를 건드리지 않고 할 수 있는지만 답한다. `xspi_setup()`은 설정의 **내용**이 달라졌을 때만, **칩 선택을 놓은 채로** 모드와 클록을 바꾼다. 클록은 요청보다 빠르면 안 되고, 시간 한도는 지금의 클록에서 계산한다.
3. 모든 경로에서 칩 선택을 놓는다. 시간이 다 된 경로도 같다.
4. `transfer`는 필수다. `mem`은 플래시 명령 하나를 통째로 받는 연산이다. 데이터 선이 하나뿐이면 두지 않아도 된다: 클래스가 `transfer`로 대신한다. 명령, 주소, 데이터를 레지스터에 받아 스스로 실행하는 컨트롤러는 `mem`을 구현하고, `transfer`에서 `KW_ENOTSUP`을 돌려준다.
5. `mem`은 한 줄짜리 명령을 주소 0, 3, 4바이트와 더미 클록 0, 8로 모두 할 수 있어야 한다. 네 줄짜리 더미 구간에서는 처음 두 클록 동안 선을 모두 높게 둔다. 낮으면 칩이 연속 읽기 모드에 들어간다. `KW_SPI_MEM_CHECK`가 있으면 아무 레지스터도 건드리지 않고 답만 한다.
6. 잠금은 클래스의 것 하나로 충분하다. 인터럽트 처리기와 나누어 쓰는 것이 생기면 [드라이버 규칙](drivers.md#규칙) 5번의 스핀락을 더한다.
7. FIFO 루프에서는 가는 중인 바이트가 수신 FIFO의 깊이를 넘지 않게 한다. 이 종류의 컨트롤러는 받는 쪽이 늦어도 클록을 멈추지 않는다.
8. DMA는 `include/kw/drivers/spi_dma.h`의 호출 둘 사이에 레지스터를 쓰는 것이 전부다. 요청 선은 채널을 시작한 **뒤에** 켜고, 멈추기 **전에** 끈다. 문턱은 `kw_spi_dma.burst` 하나로 정한다. 받는 채널에 더 급한 번호를 준다. DMA가 한 번 실패하면 그 전송만 오류로 끝나고, 그 뒤로는 같은 결과를 CPU가 옮긴다.
9. 시험은 `tests/models/xspi_model.c`를 본떠 그 컨트롤러의 모델을 만들고, `tests/drivers/spi`와 `tests/drivers/flash`의 시험을 그 위에서 돌린다. NOR 드라이버와 `spi_dma.c`는 고치지 않는다.

컨트롤러의 노드에 채널 둘을 적으면 DMA를 쓴다. 둘 다 적거나 둘 다 적지 않는다. 숫자의 뜻은 DMA 컨트롤러의 바인딩에 있다.

```dts
&spi0 {
	dmas = <&dma0 2 4>, <&dma0 3 5>;	/* PL080: 채널, 요청 선 */
	dma-names = "rx", "tx";
	kw,dma-min = <128>;			/* 이보다 짧은 데이터는 CPU가 옮긴다 */
};
```

DMA를 쓰지 않는 파생 보드는 두 속성을 `/delete-property/`로 지우거나 `dma0`을 끈다. 그러면 DMA 코드가 이미지에서 빠진다.
