# 디바이스트리 안내서

보드와 칩을 기술하는 사람을 위한 문서다. 보드에 어떤 하드웨어가 어느 주소에 있고, 어떤 인터럽트와 클록을 쓰며, 메모리와 저장 장치가 어떻게 나뉘는지를 `.dts` 파일에 적는다. 빌드가 그 파일을 읽어 C 표를 만든다. 실행 중에 디바이스트리를 읽는 코드는 없으므로 쓰지 않는 하드웨어는 이미지에 1바이트도 남기지 않는다.

- [전체 흐름](#전체-흐름)
- [처음부터 만드는 예제](#처음부터-만드는-예제)
- [파일과 찾는 순서](#파일과-찾는-순서)
- [문법](#문법)
- [노드와 표준 속성](#노드와-표준-속성)
- [인터럽트](#인터럽트)
- [chosen, aliases, 루트 노드](#chosen-aliases-루트-노드)
- [파티션](#파티션)
- [파생 칩과 보드](#파생-칩과-보드)
- [바인딩](#바인딩)
- [장치 클래스](#장치-클래스)
- [생성되는 파일](#생성되는-파일)
- [빌드에서 쓰기](#빌드에서-쓰기)
- [도구를 직접 부르기](#도구를-직접-부르기)
- [메시지](#메시지)

드라이버를 쓰는 법은 [드라이버 작성 안내서](drivers.md), 빌드 전체는 [빌드 설명서](BUILD.md)에 있다.

## 전체 흐름

```
soc/<칩>/soc.dtsi      칩에 있는 것 전부 (대부분 꺼 둔다)
boards/<보드>/board.dts  보드가 켜는 것, 보드에만 있는 부품
        |  C 전처리기 (#include, #define)
        v
scripts/kwdtgen.py  <--  dts/bindings/<클래스>/<드라이버>.json   속성을 C 구조체로 옮기는 규칙
        |
        v
devicetree_facts.h         숫자: 메모리, 코어 수, 인터럽트 수     (C, 어셈블리, 링커 스크립트)
devicetree_generated.h/.c  장치 객체, 인터럽트 표, 파티션 표
devicetree_generated.cmake 필요한 드라이버 소스 목록
```

여기서 세 가지가 나온다.

1. **보드가 켠 장치의 드라이버만 컴파일된다.** 드라이버를 빌드에 넣는 다른 설정은 없다.
2. **틀린 것은 구성할 때 멈춘다.** 속성 이름을 잘못 쓰거나, 두 장치가 한 인터럽트를 쓰거나, 파티션이 겹치면 `파일:줄: error: ...` 한 줄이 나오고 아무것도 만들지 않는다.
3. **장치는 필요한 순서대로 켜진다.** 클록, 버스, DMA처럼 참조하는 장치가 먼저다.

문법은 `dtc`가 받는 것의 엄격한 부분집합이다. DTB는 만들지 않고 `dtc`도 필요 없다.

## 처음부터 만드는 예제

소스 트리 밖의 디렉터리 `../my-hw`에 칩 하나, 보드 하나, UART 드라이버 하나를 만든다. 명령은 모두 `kw-rtos` 디렉터리에서 실행한다. 이 문서의 예제는 테스트 `dt.doc`가 그대로 돌린다. **주소와 번호는 모두 지어낸 것**이고, 그래서 루트 노드에 `kw,placeholder;`가 있다. 실제 하드웨어를 기술할 때는 이 줄을 쓰지 않는다.

칩. 있는 것을 모두 적고, 보드마다 다를 수 있는 것은 `status = "disabled"`로 꺼 둔다.

```sh
mkdir -p ../my-hw/soc/demo ../my-hw/boards/demo_board ../my-hw/dts/bindings/serial ../my-hw/drivers/serial
cat > ../my-hw/soc/demo/soc.cmake <<'EOF'
set(KW_SOC_CONFIG KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_UP)
EOF
cat > ../my-hw/soc/demo/soc.dtsi <<'EOF'
#include "armv7-m.dtsi"

&nvic {
	arm,num-irq-priority-bits = <4>;
};

/ {
	#address-cells = <1>;
	#size-cells = <1>;
	kw,placeholder;

	chosen {
		kw,rom = &rom;
		kw,code-ram = &code_ram;
		kw,data-ram = &data_ram;
		kw,loader-ram-size = <0x4000>;
		kw,irq-lines = <48>;
	};

	rom: rom@0 {
		reg = <0x00000000 0x4000>;
	};

	code_ram: memory@10000000 {
		reg = <0x10000000 0x20000>;
	};

	data_ram: memory@20000000 {
		reg = <0x20000000 0x10000>;
	};

	cpus {
		#address-cells = <1>;
		#size-cells = <0>;

		cpu@0 {
			compatible = "arm,cortex-m3";
			reg = <0>;
		};
	};

	osc: clock-24000000 {
		compatible = "fixed-clock";
		#clock-cells = <0>;
		clock-frequency = <24000000>;
	};

	soc {
		compatible = "simple-bus";
		#address-cells = <1>;
		#size-cells = <1>;
		ranges;

		com0: serial@40001000 {
			compatible = "acme,uart";
			reg = <0x40001000 0x100>;
			interrupts = <5 3>;
			clocks = <&osc>;
			status = "disabled";
		};
	};
};
EOF
```

보드. 칩의 파일을 읽고, 쓰는 것을 켜고, 보드에서 정해지는 값을 준다. `budgets.conf`는 [크기 한도](BUILD.md#크기-보고서와-한도)다.

```sh
cat > ../my-hw/boards/demo_board/board.cmake <<'EOF'
set(KW_SOC          demo)
set(KW_CPU_DEFAULT  cortex-m3)
set(KW_BOARD_CONFIG KW_CFG_NUM_CORES=1)
EOF
printf 'image:* load=114688 ram=65472\nmodule:* file=16384 ram=16384\n' > ../my-hw/boards/demo_board/budgets.conf
cat > ../my-hw/boards/demo_board/board.dts <<'EOF'
/dts-v1/;
#include "soc.dtsi"

/ {
	model = "demo board";

	aliases {
		console = &com0;
	};

	chosen {
		stdout-path = &com0;
	};
};

&com0 {
	status = "okay";
	current-speed = <115200>;
};
EOF
```

바인딩과 드라이버. 바인딩은 노드의 속성이 드라이버의 설정 구조체에서 어떤 멤버가 되는지를 정한다.

```sh
cat > ../my-hw/dts/bindings/serial/acme_uart.json <<'EOF'
{
  "doc": "example UART",
  "compatible": "acme,uart",
  "driver": "acme_uart",
  "class": "serial",
  "sources": ["serial/acme_uart.c"],
  "header": "serial/acme_uart.h",
  "data": "struct acme_uart_data",
  "isr": true,
  "fields": [
    {"name": "res",   "type": "res"},
    {"name": "baud",  "type": "u32", "prop": "current-speed", "default": 115200, "min": 1200, "max": 4000000},
    {"name": "flags", "type": "flags", "width": "u8", "bits": [["hw-flow-control", "FLOW"]]}
  ]
}
EOF
cat > ../my-hw/drivers/serial/acme_uart.h <<'EOF'
#ifndef ACME_UART_H
#define ACME_UART_H
#include <kw/drivers/serial.h>
struct acme_uart_data {
    struct kw_serial_port port;         /* the part of the class, always first */
};
#endif
EOF
cat > ../my-hw/drivers/serial/acme_uart.c <<'EOF'
#include "serial/acme_uart.h"
#include <kw/dtcfg/acme_uart.h>

/* No such hardware exists: probe says "absent", so the class never calls the operations below. */
static int acme_uart_probe(const struct kw_device *dev)
{
    (void)dev;
    return KW_ENODEV;
}

static int acme_uart_isr(const struct kw_device *dev)
{
    (void)dev;
    return 0;
}

static uint32_t acme_uart_fifo_fill(const struct kw_device *dev, const uint8_t *buf, uint32_t len)
{
    (void)dev; (void)buf; (void)len;
    return 0;
}

static uint32_t acme_uart_fifo_read(const struct kw_device *dev, uint8_t *buf, uint32_t len, uint32_t *status)
{
    (void)dev; (void)buf; (void)len;
    *status = 0;
    return 0;
}

static int acme_uart_configure(const struct kw_device *dev, const struct kw_uart_config *cfg)
{
    (void)dev; (void)cfg;
    return KW_ENOTSUP;
}

const struct kw_serial_ops acme_uart_api = {
    .fifo_fill = acme_uart_fifo_fill, .fifo_read = acme_uart_fifo_read, .configure = acme_uart_configure,
};

const struct kw_driver kw_drv_acme_uart = {
    .isr = acme_uart_isr, .probe = acme_uart_probe, .api = &acme_uart_api,
};
EOF
```

보드를 구성하면 디바이스트리 단계가 모든 이미지마다 한 번씩 돈다. 결과는 `<빌드 트리>/images/<이미지>/gen/`에 있다.

```sh
cmake -S . -B build/demo -G "Unix Makefiles" -DKW_BOARD=demo_board "-DKW_EXTRA_ROOTS=$(cd ../my-hw && pwd)"
```

사람이 읽을 요약은 `devicetree_report.txt`다.

```console
$ sed -n 3,4p build/demo/images/smp_demo/gen/devicetree_report.txt
devices, in probe order:
   0  com0      /soc/serial@40001000                 acme_uart class serial     irq 5  early  alias console
```

드라이버가 받는 설정은 `devicetree_generated.c`에 있다.

```console
$ sed -n '/acme_uart_cfg com0_cfg/,/^};/p' build/demo/images/smp_demo/gen/devicetree_generated.c
static const struct acme_uart_cfg com0_cfg = {
    .res = { .base = 0x40001000u, .clk = { NULL, 24000000u } },     /* /clock-24000000 */
    .baud = 115200u,
    .flags = 0u,
};
```

속성 이름을 잘못 쓰면 구성이 멈추고, 원래 파일의 줄 번호가 나온다. 구성하지 않고 검사만 하는 방법은 [도구를 직접 부르기](#도구를-직접-부르기)에 있다.

## 파일과 찾는 순서

| 파일 | 내용 | 누가 고치나 |
|------|------|------|
| `dts/common/armv6-m.dtsi`, `armv7-m.dtsi` | 코어 안에 있는 인터럽트 컨트롤러(라벨 `nvic`)와 `/soc`의 `interrupt-parent` | 고치지 않는다 |
| `soc/<칩>/soc.dtsi` | 칩의 메모리, `/cpus`, 우선순위 비트 수, 클록, 모든 주변 장치 | 칩을 올리는 사람 |
| `boards/<보드>/board.dts` | `/dts-v1/;`, 켜는 장치, 버스에 달린 부품, 별명, 파티션 | 보드를 만드는 사람 |
| 오버레이 (`*.dts`, 이름은 자유) | 한 이미지에서만 다른 것. `DT_OVERLAYS`로 준다 | 이미지나 테스트를 만드는 사람 |
| `dts/bindings/<클래스>/<드라이버>.json` | 드라이버마다 하나 | 드라이버를 쓰는 사람 |

보드 파일과 오버레이는 이 순서로 **한 입력**으로 이어진다. 그래서 오버레이는 `/dts-v1/;`를 쓰지 않고, 보드 파일의 매크로를 쓸 수 있다.

`#include`는 다음 순서로 찾는다.

1. `#include "..."`이면 그 파일이 있는 디렉터리
2. `dts/common`, 그다음 `include` (바인딩의 숫자를 담은 `<kw/dt-bindings/spi_nor.h>` 같은 헤더)
3. 빌드하는 칩의 디렉터리, 그 바탕 칩의 디렉터리, 그 바탕의 바탕 ... (`KW_SOC_BASE`), 그다음 보드의 디렉터리도 같은 순서로 (`KW_BOARD_BASE`)
4. 이 트리의 `soc`와 `boards`, 그다음 `KW_EXTRA_ROOTS`에 적은 디렉터리마다 `soc`와 `boards`

그래서 보드 파일의 `#include "soc.dtsi"`는 **지금 빌드하는 칩**의 파일이고, 그 칩에 없으면 가장 가까운 바탕의 파일이다. 바탕을 이름으로 가리킬 때는 `<kwref_arm/soc.dtsi>`, `<ref_m3/board.dts>`처럼 쓴다. 보드에 `board.dts`가 없으면 바탕 보드의 파일을 쓴다.

칩이나 보드의 `.dtsi`, `.dts`가 **같은 디렉터리의 파일**을 읽을 때는 `#include <kwref_clocks.h>`처럼 `< >`로 쓴다. 따옴표로 쓰면 1번 때문에 언제나 바탕의 파일이 읽히고, 파생한 칩이나 보드가 같은 이름으로 둔 파일은 무시된다. 그래서 구성할 때 오류로 막는다 (`scripts/kwcheck.py chain`).

칩의 클록 번호처럼 C 코드와 함께 쓰는 숫자는 `#define`만 있는 헤더에 두고 양쪽에서 읽는다 (`soc/kwref_arm/kwref_clocks.h`).

## 문법

```
파일     = "/dts-v1/;" 항목*
항목     = "/ { ... };"                     루트 노드. 여러 번 써도 되고 합쳐진다
         | 라벨:* "&라벨 { ... };"           이미 있는 노드를 고친다. &{/경로} 도 된다
         | "/delete-node/ &라벨;"
노드 안  = 속성과 "/delete-property/ 이름;"  먼저,
           자식 노드와 "/delete-node/ 이름;" 나중
속성     = 이름;  또는  이름 = 값, 값, ... ;
값       = "문자열" | <셀 ...> | [16진 바이트] | /bits/ 8|16|32|64 <셀 ...> | &라벨
셀       = 정수 | (식) | &라벨               참조는 32비트 셀에만 쓴다
```

| 항목 | 규칙 |
|------|------|
| 매크로 | C 전처리기가 먼저 돈다. `#include`, `#define`, `#if`를 쓸 수 있고 매크로 이름은 대문자로 쓴다. `__DTS__`가 정의되어 있다 |
| `/include/ "파일"` | 전처리기 없이도 되는 포함. 그 파일 옆, 그다음 `-I` 디렉터리에서 찾는다. 이렇게 읽은 파일의 매크로는 펼쳐지지 않으므로 보통은 `#include`를 쓴다 |
| 노드 이름 | 영문자로 시작하는 31자 이하 `A-Za-z0-9,._+-`. 주소가 있으면 뒤에 `@주소` |
| 속성 이름 | 31자 이하 `A-Za-z0-9,._+?#-` |
| 라벨 | C 식별자, 31자 이하, 전체에서 하나뿐. 한 노드에 여러 개도 된다 |
| 정수 | 10진 또는 `0x`. 앞에 0을 붙인 10진수는 오류다 (`dtc`는 8진수로 읽는다). `U`, `L` 접미사는 무시한다 |
| 식 | 괄호 안에 쓴다. `dtc`의 연산자와 우선순위, 부호 없는 64비트 계산. 결과는 셀의 폭에 들어가야 한다. `(-1)`처럼 작은 음수는 2의 보수로 들어간다 |
| 문자열 | 한 줄, 출력 가능한 ASCII. 이스케이프는 `\"`와 `\\`뿐 |
| 파일 | UTF-8. 주석에는 한글을 써도 된다 |

**합치기.** 같은 노드를 다시 쓰면 뒤에 쓴 속성이 이기고, 자식은 이름으로 합쳐지고, 라벨은 더해진다. **참조는 모든 파일을 다 읽은 뒤에 남아 있는 것만 찾는다.** 그래서 노드를 지우는 줄과 그 노드를 가리키던 속성을 지우는 줄의 순서는 상관없고, 지운 뒤 같은 라벨로 다시 쓴 노드는 앞에서 그 라벨을 쓴 곳에서도 새 노드로 통한다.

`/memreserve/`, `/plugin/`, `/incbin/`, `/omit-if-no-ref/`, 속성이나 값에 붙인 라벨, 문자 상수는 받지 않는다.

## 노드와 표준 속성

### 켜짐과 꺼짐

`status`가 없거나 `"okay"`이고 **모든 부모도 그러면** 켜진 노드다. `"disabled"`, `"reserved"`, `"fail"`, `"fail-..."`는 꺼진 노드다. 꺼진 버스 아래의 장치는 함께 빠지고 보고서에 이유가 적힌다. 꺼진 버스 아래에서 `status = "okay"`라고 쓰면 오류다.

켜진 노드는 모두 `compatible`이 있어야 하고, 그 문자열 중 하나에 바인딩이 있어야 한다. 이름을 잘못 쓴 노드가 말없이 사라지지 않게 하려는 규칙이다. 예외는 다음뿐이다.

- `compatible` 없이 되는 것: `/`, `/aliases`, `/chosen`, `/cpus`, `/chosen`이 가리키는 메모리, `device_type = "memory"`인 노드, 파티션 하나하나, 부모의 바인딩이 표의 줄(`children`)로 읽는 자식
- 바인딩 없이 되는 `compatible`: `simple-bus`, `fixed-clock`, `fixed-partitions`, `mmc-card`, CPU의 인터럽트 컨트롤러, `/cpus` 아래의 코어

### 표준 속성

| 속성 | 값 | 뜻과 규칙 |
|------|------|------|
| `compatible` | 문자열 목록 | 구체적인 것부터 쓴다. 바인딩이 있는 첫 문자열이 드라이버를 고른다. 소문자, 숫자, `-`와 회사 이름 뒤의 `,` |
| `status` | 문자열 | 위의 "켜짐과 꺼짐" |
| `reg` | `<주소 크기>` 목록 | 셀 수는 부모의 `#address-cells`(1~2)와 `#size-cells`(0~2)가 정한다. 노드 이름의 `@주소`는 첫 주소와 같은 소문자 16진수여야 한다 |
| `reg-names` | 문자열 목록 | `reg` 항목마다 이름 하나. 바인딩이 이름으로 고를 수 있다 |
| `ranges;` | 빈 값 | 자식의 주소가 곧 CPU 주소라는 뜻. 메모리에 놓인 버스마다 쓴다. 값이 있는 `ranges`는 지원하지 않는다. `ranges;`가 없는 버스(I2C, SPI, SPMI) 아래의 `reg`는 그 버스의 주소다 |
| `#address-cells`, `#size-cells` | 셀 하나 | 자식이 `reg`를 쓰는 노드에 필요하다 |
| `interrupts`, `interrupt-names`, `interrupt-parent` | | [인터럽트](#인터럽트) |
| `clocks` | `<&클록 번호>` 목록 | 제공자의 `#clock-cells`만큼 숫자가 붙는다 (0 또는 1개) |
| `clock-names` | 문자열 목록 | `clocks` 항목마다 이름 하나. 바인딩의 어느 필드도 쓰지 않는 이름은 오류다: 잘못 쓴 이름 때문에 클록 없이 도는 일을 막는다 |
| `dmas`, `dma-names` | `<&dma 채널 요청선>` 목록 | 셀은 두 개다: DMA 채널, 요청선 번호. 켜진 노드의 두 항목이 같은 컨트롤러의 같은 채널을 쓰면 오류다 |
| `#clock-cells`, `#dma-cells`, `#...-cells` | 셀 하나 | 제공자 노드에 쓴다. 바인딩이 수를 정했으면(`"cells"`) 그 수여야 한다 |
| `kw,always-on;` | 빈 값 | `kw_pm_suspend()`가 이 장치를 끄지 않는다. 이 장치가 필요로 하는 장치(클록 등)도 함께 켜져 있다 |

`reg`, `interrupts`, `clocks`, `dmas`와 그 이름 목록은 드라이버가 쓰지 않아도 형식을 검사한다. 그 밖의 속성은 바인딩이 아는 것만 쓸 수 있고, 모르는 속성은 비슷한 이름을 알려 주는 오류가 된다.

### 클록

고정 클록은 노드 하나다. 장치가 되지 않고, 주파수가 쓰는 쪽의 설정에 숫자로 들어간다.

```dts
osc: clock-24000000 {
	compatible = "fixed-clock";
	#clock-cells = <0>;
	clock-frequency = <24000000>;
};
```

클록 컨트롤러는 클래스 `clock`의 장치다. `clocks = <&clkc 5>;`는 그 장치의 5번 출력이다.

게이트, 분주기, 먹스가 평범한 레지스터 필드인 컨트롤러는 드라이버를 새로 쓰지 않고 `kw,reg-clocks`로 적는다. 자식 노드 하나가 클록 하나이고, 자식의 `@번호`가 그 클록의 번호다.

```dts
clkc: clock-controller@40000000 {
	compatible = "kw,reg-clocks";
	reg = <0x40000000 0x100>;
	clocks = <&osc>;		/* 입력 0. 둘째 항목이 있으면 입력 1 */
	#clock-cells = <1>;
	#address-cells = <1>;
	#size-cells = <0>;

	clock@0 {			/* 버스 클록: 입력을 나눈다. 끄지 않는다 */
		reg = <0>;
		kw,div-reg = <0x04>;
		kw,div-width = <4>;
		kw,critical;
	};
	clock@4 {			/* SPI: 버스 클록이나 입력을 고르고, 나누고, 켜고 끈다 */
		reg = <4>;
		kw,parent = <0>;
		kw,parent1 = <255>;
		kw,mux-reg = <0x08>;
		kw,mux-shift = <4>;
		kw,mux-width = <1>;
		kw,div-reg = <0x08>;
		kw,div-width = <3>;
		kw,div-power-of-two;
		kw,gate-reg = <0x10>;
		kw,gate-bit = <4>;
	};
};
```

신호는 먹스, 분주기, 게이트 순으로 지나간다. 없는 부분은 적지 않는다. 레지스터는 32비트이고 `reg`의 시작부터 센 바이트 오프셋이다.

| 속성 | 뜻 | 기본 |
|------|------|------|
| `kw,parent` | 부모 클록의 번호. `255`는 컨트롤러의 `clocks` 0번 항목, `254`는 1번 항목 | 255 |
| `kw,parent1` ~ `kw,parent3` | 먹스 필드 값이 1, 2, 3일 때의 부모 | 255 |
| `kw,mux-reg`, `kw,mux-shift`, `kw,mux-width` | 부모를 고르는 필드 (폭 최대 2) | 없음 |
| `kw,mux-select` | 시작할 때 먹스에 쓸 값. 없으면 있는 그대로 둔다 | 없음 |
| `kw,div-reg`, `kw,div-shift`, `kw,div-width` | 분주 필드 (폭 최대 16). 부모 / (값 + 1) | 없음 |
| `kw,div-power-of-two;` | 부모 / 2^값 (폭 최대 5) | |
| `kw,div-one-based;` | 부모 / 값 (0도 1로 나눈 것) | |
| `kw,gate-reg`, `kw,gate-bit` | 게이트 비트. 1이 켜짐 | 없음 |
| `kw,gate-active-low;` | 0이 켜짐 | |
| `kw,critical;` | 칩이 이 클록 없이는 돌지 못한다. 이 클록과 입력까지의 모든 게이트를 시작할 때 열고 다시 닫지 않는다 | |

- 부모를 따라 올라가는 길은 8개까지다. 없는 클록을 부모로 적으면 컨트롤러가 켜질 때 `KW_EINVAL`로 실패하고, 그 클록을 쓰는 장치도 켜지지 않는다.
- 파생 칩은 다른 것만 적는다. 없는 클록은 `&clkc { /delete-node/ clock@5; };`로 지운다. 나머지 클록의 번호는 그대로이고, 지운 번호를 켜면 `KW_EINVAL`이다.
- 갱신 비트, 표로 된 분주 값, PLL이 있는 컨트롤러는 자기 드라이버가 있어야 한다. 쓰는 쪽은 `<&clkc 번호>` 그대로다.
- PLL과 발진기는 보드의 `kw_board_clock_init()`(`kw/board_clock.h`)이 맞춘다. 디바이스트리에는 **그 함수가 끝난 뒤의** 클록을 적는다. PLL 출력은 그 주파수의 `fixed-clock`이다. 함수가 쓰는 배수와 이 값을 함께 고친다. 예제는 `tests/drivers/clock/test_clock_hook.c`와 `hook.overlay.dts`다.

### 타이머와 워치독

실제 IP를 아직 모르므로 두 드라이버 `xtimer`, `xwdt`는 지어낸 레지스터의 견본이다. 진짜 드라이버도 같은 속성을 쓰면 된다.

| 바인딩 | 속성 | 뜻 | 기본값 |
|------|------|------|------|
| `kw,placeholder-timer` | `kw,prescale` | 1초의 카운트 수 = 입력 클록 / 이 값. 1~65536 | 1 |
| `kw,placeholder-wdt` | `timeout-sec` | 먹이를 주지 않으면 리셋되기까지의 시간. 1~32초 | 10 |

**시스템 타이머.** `/chosen`의 `kw,system-timer`가 가리키는 장치는 커널의 시계가 된다: 틱리스의 시계와 알람(`KW_CFG_TICKLESS=1`), 또는 SysTick 대신 틱(`KW_CFG_TICK_FROM_SYSTIMER=1`). 칩의 `kw_soc.h`가 할 일은 `kw/systimer.h`에 있다.

```dts
/ { chosen { kw,system-timer = &timer0; }; };

&timer0 {
	status = "okay";
	interrupts = <10 7>;	/* 그 칩에서 가장 덜 급한 단계 */
	kw,prescale = <24>;	/* 24 MHz -> 1 MHz. 틱 주파수의 배수여야 한다 */
	kw,always-on;
};
```

선의 우선순위는 **가장 덜 급한 단계**로 한다. 커널의 시간 처리가 이 장치의 처리기 안에서 돌기 때문에, 더 급하면 문맥 전환을 끊는다. 틱 하나의 카운트 수가 2의 거듭제곱이면 시계를 읽을 때 나눗셈 대신 시프트를 쓴다(Cortex-M0에서 100사이클 남짓 줄어든다).

**워치독.** 클래스 `watchdog`의 장치는 스케줄러보다 먼저 켜진다. 드라이버는 이미 돌고 있는 워치독에 먹이를 주고 `timeout-sec`을 적용할 뿐, 스스로 켜거나 끄지 않는다. 켜는 것은 `kw_wdt_start()`나 먹이 스레드 `kw_wdt_service_start()`(`KW_CFG_WDT_SERVICE=1`)다. 앞 단계가 워치독을 켜 둘 수 있는 펌웨어는 `kw_dev_init(0)`과 `kw_kernel_start()` 사이에서 이 스레드를 시작한다. 멈출 수 없는 워치독이 도는 동안에는 `kw_pm_suspend()`가 `KW_EBUSY`이므로 노드에 `kw,always-on;`을 적고, 자는 동안 누군가 깨어나 먹이를 준다.

### C에서 쓰는 이름

장치의 C 이름은 첫 라벨이고, 라벨이 없으면 노드 이름에서 글자, 숫자가 아닌 것을 `_`로 바꾼 것이다. `uart0:`은 `kw_dev_uart0`과 `KW_DT_UART0_...`가 된다. 매크로는 대문자이므로 대소문자만 다른 라벨 둘은 오류다. 켜는 장치에는 라벨을 붙인다.

### 멀티코어

`/cpus`는 칩의 파일에 쓴다. 켜진 자식의 수가 `KW_DT_NUM_CPUS`가 되고, 이미지는 `KW_CFG_NUM_CORES`를 그보다 크게 정할 수 없다. `compatible`은 FPU를 뺀 코어 이름이다(`arm,cortex-m4`, FPU가 있어도 같다). 보드가 고른 CPU 종류와 다르면 구성이 멈춘다.

## 인터럽트

```dts
uart0: serial@40001000 {
	interrupts = <1 2>;	/* 1번 선, 우선순위 2 */
};
```

첫 셀은 인터럽트 선, 둘째 셀은 우선순위다. **0이 가장 급하고** 숫자가 클수록 덜 급하다. 모든 아키텍처에서 같다. 컨트롤러의 `#interrupt-cells`가 1이면 우선순위를 쓰지 않고, 가장 덜 급한 우선순위를 받는다.

`interrupts`를 받는 컨트롤러는 `interrupt-parent`, 없으면 가장 가까운 부모의 것이다. 그것은 **CPU의 인터럽트 컨트롤러**여야 한다. GPIO 블록이나 PMIC를 거치는 인터럽트는 지원하지 않는다. `interrupts-extended`도 받지 않는다.

**장치의 선에는 모두 같은 우선순위를 준다.** 우선순위가 다른 선은 처리기 위에 또 처리기를 쌓는다. Arm에서는 단계가 하나 늘 때마다 핸들러 스택이 216바이트(FPU가 있으면 288바이트) 더 필요하고, `KW_CFG_HANDLER_STACK_SIZE`가 모자라면 컴파일이 멈춘다. 512바이트(`kw,system-timer`가 있으면 640바이트)로 한 단계가 된다. 두 단계가 정말 필요한 보드는 이 옵션을 키운다.

시뮬레이터에서 잰 핸들러 스택 사용량(바이트, 두 코어, `-Os`)이다. 테스트 `emu.kern_hstack_*`가 지킨다. "선 하나"는 세마포어, 메시지 큐, 작업 큐, 타이머를 부르는 처리기 하나이고, "모두"는 커널의 처리기와 장치 우선순위 한 단계가 겹친 가장 나쁜 경우다.

| CPU | `PendSV` | `SysTick` | 코어 간 인터럽트 | 선 하나 | 모두 | 한도 |
|---|---|---|---|---|---|---|
| Cortex-M3 | 136 | 192 | 32 | 128 | 424 | 512 |
| Cortex-M0 | 160 | 248 | 40 | 176 | 460 | 512 |

우선순위의 수는 칩의 사실이고 컨트롤러 노드에 적는다.

| 컨트롤러의 `compatible` | 우선순위의 수 | 적을 속성 |
|------|------|------|
| `arm,v6m-nvic` | 4 | 없음 (2비트로 정해져 있다. 쓰려면 2) |
| `arm,v7m-nvic` | 2^비트 수 | `arm,num-irq-priority-bits = <3..8>;` 필수. `dts/common`에는 없으므로 `soc.dtsi`가 정한다 |
| `riscv,plic0`, `sifive,plic-1.0.0` | 값 그대로 | `riscv,max-priority = <n>;` 필수. PLIC은 큰 수가 급하지만 디바이스트리에서는 여기서도 0이 가장 급하다. 아키텍처 코드가 바꾼다 |
| `kw,sim-intc` | 2^비트 수 | `arm,num-irq-priority-bits`. 호스트 시뮬레이션 |

컨트롤러 노드에 쓸 수 있는 다른 속성은 `reg`, `interrupt-controller`, `#interrupt-cells`, `riscv,ndev`, `status`다.

검사하는 것: 한 선은 노드 하나만 쓴다. 선 번호는 `/chosen`의 `kw,irq-lines`보다 작고, 그 종류의 컨트롤러가 가질 수 있는 수보다 작다 (ARMv6-M 32, ARMv7-M 240, PLIC은 0번을 더한 `riscv,ndev` + 1). `kw,irq-lines`도 그 수를 넘지 못한다. 우선순위는 수보다 작다. 드라이버에 인터럽트 처리기가 있으면 노드에 `interrupts`가 있다.

**코어 사이 인터럽트.** 멀티코어 칩은 그 레지스터와 선을 라벨 `ipi`의 노드로 기술한다. 드라이버는 없고 아키텍처와 칩 코드가 숫자를 쓴다. 이 선이 보드에서 가장 덜 급해야 한다. 다른 선이 이보다 덜 급하면 오류다 (같은 것은 된다).

**드라이버가 없는 하드웨어의 인터럽트 선**은 바인딩이 `"driver": null`인 노드로 적는다. 선과 주소가 `devicetree_facts.h`에 이름으로 나오고, 인터럽트 표에 자리가 생기며, `kw_soc_irq()`가 처리한다.

**트리거의 soft 단계.** `KW_CFG_TRIG_SOFT=1`([trigger.md](trigger.md#켜기))은 어떤 하드웨어도 쓰지 않는 남는 선 하나를 쓴다. 라벨 `trig_soft`, 바인딩 `kw,trig-soft`인 노드가 선과 우선순위를 준다. `reg`는 없다. `kw_irq_dispatch()`가 직접 처리하므로 `kw_soc_irq()`는 필요 없다. 우선순위는 `kw_trig_fire()`를 부르는 선보다 덜 급해야 하고, 칩에서 가장 덜 급한 단계가 좋다. 멀티코어에서는 코어 사이 인터럽트보다 덜 급할 수 없으므로 그것과 같게 한다.

```dts
/ {
	soc {
		trig_soft: trig-soft {
			compatible = "kw,trig-soft";
			interrupts = <11 7>;
		};
	};
};
```

## chosen, aliases, 루트 노드

### `/chosen`

| 속성 | 값 | 결과 |
|------|------|------|
| `stdout-path` | `&라벨` 또는 `"경로"` | 콘솔. `KW_DT_CONSOLE`. 클래스 `serial`이어야 하고, 스케줄러보다 먼저 켜진다 |
| `kw,system-timer` | `&라벨` | `KW_DT_SYSTEM_TIMER`. 클래스 `timer`이고 `kw,always-on;`이 있어야 한다. 스케줄러보다 먼저 켜진다 |
| `kw,rom`, `kw,code-ram`, `kw,data-ram` | `&라벨` | `KW_DT_ROM_BASE`, `KW_DT_ROM_SIZE` ... 링커 스크립트가 쓴다. 이미지를 만드는 보드는 코드 RAM과 데이터 RAM이 필요하다 |
| `kw,shared-ram` | `&라벨` | `KW_DT_SHARED_RAM_BASE`, `_SIZE`. 코어들이 함께 쓰는, 캐시하지 않는 RAM이 따로 있을 때 |
| `kw,loader-ram-size` | 셀 하나 | `KW_DT_LOADER_RAM_SIZE`: 코드 RAM의 끝에서 로더에게 남겨 둘 크기. 이미지를 만드는 보드에 필요하고, 코드 RAM보다 작은 1024의 배수다 |
| `kw,irq-lines` | 셀 하나 | `KW_DT_IRQ_LINES`: 인터럽트 컨트롤러가 가진 선의 수 |

메모리 노드는 `reg`가 한 항목이어야 하고, 서로 겹치면 안 되고, 켜져 있어야 한다. 장치의 `reg`는 (드라이버가 없는 하드웨어와 인터럽트 컨트롤러도) 서로 겹치지 않고, 어느 것도 `kw,code-ram`, `kw,data-ram`, `kw,shared-ram`의 메모리나 아래의 다른 RAM과 겹칠 수 없다. 이미지의 데이터를 장치가 덮어쓰게 되기 때문이다. DMA 컨트롤러가 RAM의 일부를 쓰면 메모리 노드의 `reg`를 그만큼 줄인다. 이 표에 없는 속성은 오류다.

### 메모리 노드

`device_type = "memory"`인 노드는 칩의 RAM이다. `/chosen`이 가리키지 않는 RAM도 이렇게 적는다. 이미지는 그런 RAM에 아무것도 두지 않고, 시스템 힙(`KW_CFG_SYS_HEAP`, [heap.md](heap.md))이 전체를 쓴다. RAM이 여러 조각이면 조각마다 노드 하나를 쓴다. 읽기만 되는 메모리는 이렇게 적지 않는다.

```dts
sram2: memory@20020000 {
	device_type = "memory";
	reg = <0x20020000 0x4000>;
	kw,heap-keep-out = <0x3c00 0x400>;	/* 끝의 1 KB는 다른 곳에 쓴다 */
};
```

`/chosen`이 가리키는 RAM에도, 그 밖의 RAM에도 쓸 수 있는 속성:

| 속성 | 뜻 |
|------|------|
| `kw,heap = "off"` | 시스템 힙에 넣지 않는다 |
| `kw,heap = "on"` | 아래의 제한이 있어도 넣는다 |
| `kw,heap-keep-out = <시작 크기 ...>` | 이 부분들만 뺀다. 시작은 노드의 처음부터 센 바이트. 이미지가 그 부분까지 커지면 빌드가 멈춘다 |
| `kw,no-dma` | DMA가 닿지 않는다. `kw_dma_map()`도 이 메모리의 버퍼를 받지 않는다 |
| `kw,one-core = <n>` | 코어 n만 닿는다 |
| `kw,lost-in-sleep` | 절전 때 내용이 사라진다 |

아래 세 줄은 제한이다. `kw_malloc()`이 준 메모리는 모든 코어, DMA, 절전에서 쓸 수 있어야 하므로 제한이 있는 RAM은 시스템 힙에 들어가지 않는다. 그런 조각은 `kw_heap_pieces[]`에 이유와 함께 남아서 애플리케이션이 따로 힙을 만들 수 있다.

파생 보드는 노드를 더하거나(`/ { ... };`), 지우거나(`/delete-node/ &sram2;`), 속성만 바꾼다. 코드는 바꾸지 않는다.

### `/aliases`

`이름 = &라벨;`이 `kw_dev_find("이름")`이 찾는 이름을 만든다. 모듈과 셸은 이 이름으로 장치를 찾는다. 꺾쇠를 쓰지 않는다. 활성 장치의 이름은 15자 이하의 소문자, 숫자, `-`다. 별명이 없는 장치는 이름으로 찾을 수 없을 뿐 그대로 동작한다. 파생 보드는 이름을 그대로 두고 그 뒤의 장치를 바꾸므로, 모듈 파일 하나가 여러 보드에서 돈다. 꺼진 장치를 가리키는 별명은 말없이 빠지고 보고서에 남는다. C 코드에는 `KW_DT_ALIAS_<이름>`이 생긴다. `<kw/typed.h>`를 포함한 앱에서는 [클래스별 핸들](drivers.md#클래스를-쓰는-법) `KW_HANDLE(NOR0)`처럼 쓴다.

생성기는 별칭 이름을 정렬한 `kw_devnames[]`와 각 이름에 대응하는 장치 인덱스 `kw_devname_index[]`를 ROM에 둔다. 인덱스는 0부터 세며 `kw_devices[]`와 `kw_dev_class[]`가 공유한다. 같은 장치에 붙인 별칭 두 개로 찾으면 같은 핸들을 얻는다. 핸들은 인덱스에 1을 더해 0을 검색 실패 값으로 남긴다.

### 루트 노드

루트에는 `#address-cells`, `#size-cells`, `model`, `compatible`, `interrupt-parent`, `kw,placeholder`만 쓸 수 있다.

`kw,placeholder;`는 숫자가 지어낸 것이라는 표시다. 이 보드의 이미지에는 경고가 붙고 `-DKW_ALLOW_PLACEHOLDER=OFF`가 거부한다. `compatible`이 `kw,placeholder-`로 시작하는 장치는 이 표시가 있는 보드에서만 쓸 수 있다.

## 파티션

저장 장치 아래에 `compatible = "fixed-partitions"`인 노드를 두고 그 자식으로 나눈다.

```dts
nor0: flash@0 {
	compatible = "jedec,spi-nor";
	reg = <0>;
	size = <0x100000>;			/* 용량, 바이트 */
	spi-max-frequency = <50000000>;

	partitions {
		compatible = "fixed-partitions";
		#address-cells = <1>;
		#size-cells = <1>;

		partition@0 {
			label = "config";
			kw,index = <0>;
			reg = <0x0 0x10000>;
			read-only;
		};
	};
};
```

| 속성 | 규칙 |
|------|------|
| `label` | 필수로 여긴다. 없으면 노드 이름을 쓴다. 31자 이하 `A-Za-z0-9 ._+-`, 보드에서 하나뿐. C 이름은 `KW_DT_PART_<라벨>_...` |
| `kw,index` | 필수, 0~254, 보드에서 하나뿐. **다른 이미지와 다음 버전이 이 파티션을 아는 번호**다. 파티션을 옮겨도 번호는 그대로 두고, 한 번 쓴 번호를 다른 파티션에 주지 않는다 |
| `reg` | `<시작 크기>`, **바이트**. 장치의 단위(NOR 1바이트, eMMC와 RAM 디스크 512바이트)의 배수 |
| `read-only;` | 쓰기와 지우기를 거부한다. 파티션 함수만이 아니라 장치를 물리 주소로 부르는 함수도 그렇다 |
| `kw,guarded;` | 쓰기와 지우기를 `kw_guard_open()`으로 열 때까지 거부한다. `kw,index` 1~4는 적지 않아도 그렇다 ([설명](storage.md#쓰기가-닫혀-있는-자리)) |

파티션을 쓰는 코드는 [storage.md](storage.md)에 있다. 파티션은 시작 주소 순서로 쓰고 겹치지 않아야 한다. SPI NOR 플래시 노드의 다른 속성은 [spi-flash.md](spi-flash.md)에 있다. 장치 노드에 `size`가 있으면 끝이 그 안에 있는지 검사한다. 여기서 `size`는 바이트다.

eMMC는 `card@0`(`compatible = "mmc-card"`) 안에 쓴다. 노드 이름이 하드웨어 영역을 고른다: `partitions`는 사용자 영역, `partitions-boot1`과 `partitions-boot2`는 부트 영역이다. 4 GiB가 넘는 영역은 두 셀을 쓴다 (`boards/ref_m7f/board.dts`의 `fs`). 호스트가 다른 파생 보드가 같은 표를 쓰면 표를 파일 하나로 떼어 두 보드의 `card@0` 안에서 `#include`한다: `boards/ref_m3/emmc_partitions.dtsi`.

파티션이 있는 저장 장치, SPI 버스 위의 플래시, eMMC 호스트의 드라이버는 이미지에 들어 있어야 한다. 파티션을 읽는 코드와 마운트한 파일 시스템은 장치의 참조를 잡지 않으므로, 그 드라이버를 `DT_MODULES`로 돌리면 구성이 멈춘다.

C에서는 `KW_DT_PART_CONFIG_START`, `_SIZE`(장치의 단위), `_AREA`, `_INDEX`, `_DEVICE`, `_CLASS`를 쓰거나, 같은 값이 든 표 `kw_partitions[]`를 쓴다. `kw,index`가 1~4인 파티션은 BL1(1, 2)과 펌웨어(3, 4)의 자리다. 이름과 상관없이 `KW_DT_SLOT<번호>_START`, `_COUNT`, `_HWPART`와 단위 `KW_DT_SLOT_UNIT`(NOR 1, eMMC 512)도 나온다. 쓰기가 닫혀 있는 자리의 표는 `kw_guards[]`, 그 번호는 `KW_GUARD_ID_<라벨>`이다.

### eMMC 호스트

클래스가 `mmc`인 노드 뒤에는 eMMC가 있다고 본다. 명령은 `subsys/emmc`만 보낸다 ([설명](drivers/mmc.md#명령을-보내는-길은-하나다)).

- 호스트의 드라이버는 `DT_MODULES`로 돌릴 수 없다. 명령의 마지막 검사가 펌웨어 안에 있어야 한다.
- 켜진 자식 노드의 `compatible`은 `mmc-card`나 `fixed-partitions`뿐이다.
- 클래스가 `mmc`인 **모든** 노드의 레지스터가 [DMA에 닫힌다](#dma에-닫힌-레지스터).

`devicetree_report.txt`의 "eMMC hosts: raw commands refused"에 호스트가 나온다.

### DMA에 닫힌 레지스터

켜진 DMA 컨트롤러가 있는 보드에서는 다음 노드의 `reg`에 어떤 DMA 전송도 닿지 못한다 ([설명](drivers.md#dma에-닫힌-레지스터)): 클래스 `mmc`의 노드, 클래스 `flash`의 자식이 있는 SPI 컨트롤러, 클래스 `dma`의 노드. eMMC도 SPI 플래시도 없는 보드에서는 아무것도 닫히지 않는다.

- **꺼 둔 노드도 닫는다.** 꺼 둔 컨트롤러도 같은 칩에 이어져 있을 수 있기 때문이다. 그 자리에 다른 장치를 켜면 구성이 멈추므로, 칩에 없는 컨트롤러의 노드는 `/delete-node/`로 지운다.
- DMA 컨트롤러의 드라이버는 이런 보드에서 `DT_MODULES`로 돌릴 수 없다.
- 플래시가 달린 SPI 컨트롤러에 `dmas`가 있으면 데이터 레지스터만 그 채널에 열린다. 자리는 바인딩의 `"dma-data"`가 말한다.

`devicetree_report.txt`의 "register blocks closed to DMA"에 닫힌 자리와 열린 레지스터가 나온다.

### 플래시의 칩 선택

SPI 컨트롤러 아래에 있는 클래스 `flash`의 노드는 자기 칩 선택을 닫는다. 버스 함수는 그 선을 `KW_EPERM`으로 거절하고, 플래시는 그 드라이버로만 다룬다 ([설명](spi-flash.md#용량과-주소를-지키는-검사)).

- **꺼 둔 노드(`status = "disabled"`)도 닫는다.** 칩은 보드에 있고 이 이미지에 드라이버가 없을 뿐이다. 칩을 달지 않은 보드는 `/delete-node/ &nor0;`로 노드를 지운다. 꺼 둔 플래시와 같은 칩 선택에 다른 장치를 켜면 구성이 멈춘다. 같은 자리의 플래시를 두 가지로 적고 하나만 켜는 것은 된다.
- **적지 않은 플래시는 닫히지 않는다.** 클래스 `flash`의 바인딩이 있는 노드만 닫는다. 노드가 없거나 다른 클래스의 `compatible`로 적은 플래시는 버스 함수가 그대로 쓰고 지울 수 있다. 보드에 달린 플래시는 쓰지 않더라도 노드를 적고 끈다.
- 플래시의 드라이버도, 플래시가 달린 컨트롤러의 드라이버도 `DT_MODULES`로 돌릴 수 없다. 칩 선택의 마지막 검사가 펌웨어 안에 있어야 한다.
- 노드가 없으면 닫히지 않는다. 콜백으로 쓰는 칩(`kw/spinor.h`)이나 `flash`가 아닌 바인딩의 칩은 빌드가 알 수 없다. 지키려면 노드로 적는다.
- 핀 기능을 바꾸면 다른 컨트롤러의 칩 선택도 같은 칩에 닿는 보드에서는, 그 컨트롤러의 그 선에도 꺼 둔 플래시 노드를 적는다. 주인 없이 닫힌다.

`devicetree_report.txt`의 "chip selects closed to the bus API"에 닫힌 선과 주인이 나온다.

## 파생 칩과 보드

파생은 **차이만** 적는다. `soc.cmake`와 `board.cmake`에서 바탕을 정하는 방법은 [빌드 설명서](BUILD.md#파생-칩과-보드)에 있다. 디바이스트리에서는 바탕의 파일을 읽고 고친다. 고칠 것이 없으면 파일을 만들지 않는다.

```sh
mkdir -p ../my-hw/soc/demo_s ../my-hw/boards/demo_s_board
echo 'set(KW_SOC_BASE demo)' > ../my-hw/soc/demo_s/soc.cmake
cat > ../my-hw/soc/demo_s/soc.dtsi <<'EOF'
#include <demo/soc.dtsi>

/* 데이터 RAM이 절반이다. */
&data_ram {
	reg = <0x20000000 0x8000>;
};

/* UART가 다른 주소에 있다: 지우고 같은 라벨로 다시 쓴다. */
/delete-node/ &com0;

&{/soc} {
	com0: serial@40010000 {
		compatible = "acme,uart";
		reg = <0x40010000 0x100>;
		interrupts = <5 3>;
		clocks = <&osc>;
		status = "disabled";
	};
};
EOF
printf 'set(KW_BOARD_BASE demo_board)\nset(KW_SOC demo_s)\n' > ../my-hw/boards/demo_s_board/board.cmake
cmake -S . -B build/demo_s -G "Unix Makefiles" -DKW_BOARD=demo_s_board "-DKW_EXTRA_ROOTS=$(cd ../my-hw && pwd)"
```

보드 `demo_s_board`에는 `board.dts`가 없다. `demo_board`의 파일을 쓰고, 그 안의 `#include "soc.dtsi"`는 `demo_s`의 파일이 된다.

```console
$ grep -E 'DATA_RAM|COM0_REG_BASE' build/demo_s/images/smp_demo/gen/devicetree_facts.h build/demo_s/images/smp_demo/gen/devicetree_generated.h | sed 's/.*#define/#define/'
#define KW_DT_DATA_RAM_BASE   0x20000000   /* /memory@20000000 */
#define KW_DT_DATA_RAM_SIZE   0x00008000
#define KW_DT_COM0_REG_BASE 0x40010000u
```

| 차이 | 쓰는 법 |
|------|------|
| RAM 크기 | 주소가 같으면 `reg`만 다시 쓴다. 주소가 바뀌면 노드를 지우고 다시 쓴다 |
| 코어 수 | `/delete-node/ &cpu3;` |
| 같은 아키텍처의 다른 코어 | `&cpu0 { compatible = "arm,cortex-m4"; };`를 코어마다. 보드의 `KW_CPU_DEFAULT`도 바꾼다 |
| 같은 IP, 다른 인터럽트, 클록, 값 | 속성을 다시 쓴다 |
| 같은 IP, 다른 주소 | 노드를 지우고 **같은 라벨**로 다시 쓴다. 노드는 주소로 이름이 붙기 때문이다 |
| 더해진 IP | 새 노드 |
| 없어진 IP | 어느 보드도 쓰지 않으면 파생 칩에서 `/delete-node/`. 바탕 보드가 쓰면 파생 **보드**가 `status = "disabled"`로 끄고 가리키던 속성과 별명을 지운다 |
| 다른 IP로 바뀜 | 둘 다 기술하고 보드가 하나를 켠다. 두 드라이버의 바인딩이 같은 `exclusive` 그룹이면 둘을 함께 켤 수 없다 |
| 한 드라이버가 다루는 변형 | 같은 바인딩에 `compatible` 문자열을 더하고, 다른 값은 `by-compatible`로 준다 |
| 결함이 있는 실리콘 개정판 | `<회사>,erratum-<이름>;` 속성을 그 개정판의 `soc.dtsi`가 붙인다. 바인딩의 `flags` 필드가 받아 드라이버가 `cfg->flags`로 본다 (`soc/kwref_arm_r1`) |
| 다른 저장 장치, 다른 파티션 | 파티션을 옮겨도 `kw,index`는 그대로 둔다 |

드라이버는 칩이나 보드의 이름을 쓰지 않는다. 차이는 항상 속성, `by-compatible` 값, 결함 표시로 드라이버에 전해진다. 트리의 예: `soc/kwref_arm_s`, `boards/ref_m3_s`, `soc/kwref_arm_r1`.

## 바인딩

`dts/bindings/<클래스>/<드라이버>.json` 하나가 드라이버 하나다. 파일 이름은 드라이버 이름과 같고, 디렉터리는 클래스와 같다.

| 키 | 뜻 |
|------|------|
| `compatible` | 필수. 문자열 또는 목록. 첫 문자열이 대표이고 드라이버의 식별 번호에 들어간다 |
| `driver` | 필수. 소문자 C 식별자. 드라이버 객체 `kw_drv_<이름>`, 연산 표 `<이름>_api`(클래스 `none`에는 없다), `struct <이름>_cfg`, `kw/dtcfg/<이름>.h`가 된다. `null`이면 드라이버 없이 알려진 하드웨어이고 `compatible`과 `doc`만 쓰며, 파일은 `none/`에 자유로운 이름으로 둔다 |
| `class` | 기본값 `none`. 디렉터리와 같아야 한다 |
| `sources`, `header` | 그 바인딩이 있는 루트의 `drivers/`에 상대적인 이름. `<루트>/dts/bindings`의 바인딩은 `<루트>/drivers`다. 파일이 있어야 한다 |
| `data` | 장치마다 하나씩 0으로 채워 두는 RAM의 C 타입. `header`에 선언한다 |
| `data-words` | 모듈로 싣는 드라이버를 위해 펌웨어가 장치마다 남겨 두는 RAM. 포인터 크기의 워드 수, 4096 이하. `probe`마다 0으로 지운다 |
| `isr` | `true`: 인터럽트 처리기가 있다. 노드에 `interrupts`가 있어야 한다 |
| `early` | `true`: 스케줄러가 돌기 전에, 필요한 장치와 함께 켜진다 |
| `exclusive` | 그룹 이름. 한 보드에서 같은 그룹의 드라이버는 하나만 켤 수 있다. 같은 드라이버의 장치 여러 개는 된다 |
| `bus` / `on-bus` | 이 노드가 제공하는 버스의 종류 / 이 노드가 달려야 하는 버스의 종류 |
| `spi-mem-only` / `spi-mem` | SPI 컨트롤러가 메모리 칩의 명령만 실행한다 / SPI 장치의 드라이버가 메모리 명령만 쓴다. 앞의 것의 버스에는 뒤의 것이 있는 장치만 달 수 있다 |
| `partition-unit` | 저장 장치: 파티션 단위의 바이트 수 (NOR 1, eMMC 512). 없으면 파티션을 둘 수 없다 |
| `cells` | 제공자: `{"dma": 2}`이면 노드의 `#dma-cells`는 2여야 한다 |
| `dma-data` | SPI 컨트롤러: `dmas`의 항목마다 데이터 레지스터가 첫 `reg`의 어디에 있는지. `{"rx": 8, "tx": 8}`이나 `{"rx-tx": 20}`. 이름이 방향이다. 플래시가 달리고 `dmas`가 있으면 꼭 있어야 한다 ([이유](#dma에-닫힌-레지스터)) |
| `fields` | 설정 구조체의 멤버. 아래 |
| `ignore` | 노드에 있어도 되지만 드라이버가 쓰지 않는 속성. `clock-names`를 넣으면 쓰지 않는 클록 이름도 허용한다 |
| `doc` | 설명 |

다른 키는 오류다. 값의 JSON 타입도 검사한다.

### 필드

모든 필드에 `name`(소문자 C 식별자)과 `type`이 있다. `doc`은 자유다.

| `type` | C 멤버 | 값이 오는 곳 |
|------|------|------|
| `res` | `struct kw_res` | 레지스터 주소와 클록. `reg`: 항목의 번호나 이름(기본 0), `clock`: 항목의 번호나 이름(기본 0) 또는 `null`(클록 없음), `optional`: 클록이 없어도 된다 |
| `clk` | `struct kw_clk_ref` | 또 다른 클록. `clock`(필수), `optional`. 고정 클록은 `{ NULL, 주파수 }`, 나머지는 `{ &장치, 번호 }` |
| `dev` | `const struct kw_device *` | 다른 장치. 셋 중 하나: `phandles`와 `entry`(`dmas` 같은 목록의 항목), `phandle`(`<&노드>` 하나가 든 속성), `"parent": true`(부모 버스). `class`(필수), `optional`이면 없을 때 `NULL`. `optional`인 `dmas`의 컨트롤러가 꺼져 있으면 오류가 아니다: `NULL`, 셀의 기본값, 보고서의 note 한 줄이 되고 이미지의 `kw/dtcfg/<driver>.h`에 `<DRIVER>_ANY_DMA 0`이 적힌다 |
| `addr` | `uintptr_t` | 또 다른 레지스터 블록. `reg`: 번호나 이름, `optional`이면 없을 때 0 |
| `u8 u16 u32 i8 i16 i32` | `uint8_t` ... | 아래 "숫자" |
| `flags` | `uint8_t`, `uint16_t`, `uint32_t` | `bits`: `[["속성", "이름"], ...]`. 속성이 있으면 그 비트가 1이다. 상수 `<드라이버>_F_<이름>`이 생긴다 (필드 이름이 `flags`가 아니면 `<드라이버>_<필드>_<이름>`). `width`: `u8`, `u16`, `u32`(기본) |
| `u8-array u16-array u32-array` | `const uint8_t *` ... | `prop`의 셀 전부가 `static const` 배열이 된다. 비었으면 `NULL`. `optional` |
| `children` | `const struct <드라이버>_<이름>_row *` | 자식 노드마다 한 줄인 표. `fields`: 한 줄의 멤버 (`res`, 배열, `count`, `children`, `flash-cs`는 안 된다) |
| `count` | `uint16_t` | `of`에 적은 배열이나 표의 원소 수 |
| `flash-cs` | `uint8_t` | 이 컨트롤러의 칩 선택 가운데 [플래시의 것](#플래시의-칩-선택): 비트 n이 n번 선. 다른 키는 없다. `"bus": "spi"`인 바인딩에 꼭 하나 있어야 하고 다른 바인딩에는 쓸 수 없다. 드라이버는 `KW_SPI_ISSUE()`에 넘긴다. 이미지의 `kw/dtcfg/<driver>.h`에 `<DRIVER>_ANY_FLASH_CS`가 0이나 1로 적힌다 |

**숫자**의 출처는 다음 중 하나다.

| 키 | 값 |
|------|------|
| `prop` | 셀이 하나인 속성. `default`가 없으면 노드에 꼭 있어야 한다. `min`, `max`, `enum`(허용 값 목록), `scale`(곱할 수)로 검사하고 바꾼다. `map`: `[["문자열", "이름"], ...]`이면 속성은 문자열이고 값은 순서 번호이며 상수 `<드라이버>_<필드>_<이름>`이 생긴다 |
| `phandles`, `entry`, `cell` | 목록의 항목에서 참조 뒤 `cell`번째 숫자. `default`는 항목이 없을 때의 값 |
| `reg` | 레지스터 블록의 주소. `"part": "size"`면 크기, `"local": true`면 메모리에 놓이지 않은 버스(I2C, SPI, SPMI)의 주소. 주소가 두 셀이고 유닛 주소가 첫 셀뿐이면(SPMI의 슬레이브 번호) 첫 셀만 |
| `const` | 항상 이 값 |
| `by-compatible` | `{"문자열": 값, ...}`: 노드가 바인딩을 고른 문자열의 값. 바인딩의 모든 `compatible` 문자열이 있어야 한다 |

`"hex": true`는 16진수로 찍는다. 값이 멤버의 타입에 들어가지 않으면 오류다.

**표 (`children`).** 자식에 `@번호`가 있으면 그 번호가 줄 번호다. 그래서 `<&clkc 3>`의 3은 `@3`의 줄이다. 중간 번호가 없거나 꺼져 있으면 0으로 채운 줄이 되는데, 드라이버가 빈 줄을 알아볼 수 있도록 줄에 0이 아닌 `const` 멤버가 있을 때만 된다. 번호가 없는 자식은 쓴 순서대로 줄이 된다.

**구조체의 순서.** 멤버는 포인터와 구조체, 32비트, 16비트, 8비트 순으로 놓인다. 그래서 빈틈이 없다. 같은 폭에서는 바인딩에 쓴 순서다. `compatible`의 첫 문자열, 클래스, 멤버의 타입과 이름과 순서, 상수에서 32비트 식별 번호 `KW_DT_COMPAT_<드라이버>`가 나온다. 하나라도 바꾸면 번호가 바뀌고, 옛 구조체로 만든 드라이버 모듈은 새 펌웨어에 붙지 않는다.

**가장 긴 표.** `children` 멤버가 있는 드라이버의 헤더는 이미지마다 따로 생기고, `<드라이버>_<멤버>_MAX`가 들어 있다. 그 이미지에서 켜진 장치들의 표 가운데 가장 긴 것의 줄 수이고, 적어도 1이다. 드라이버는 이 수로 데이터의 배열 크기를 정한다. 모듈로 올리는 드라이버에는 없다. 모듈은 표가 다른 이미지에서도 돌기 때문이다.

바인딩에서 만들어진 헤더는 `<빌드 트리>/gen/include/kw/dtcfg/<드라이버>.h`다. 드라이버는 이것 하나를 읽으면 된다. 설정 구조체와 함께 드라이버 객체와 연산 표의 선언이 들어 있어, 드라이버가 다른 타입으로 정의하면 컴파일 오류가 난다.

## 장치 클래스

`dts/bindings/classes.json`은 이 트리에만 있고, 밖의 디렉터리는 클래스를 더할 수 없다. 번호가 이미지와 모듈 사이의 약속이기 때문이다. 밖의 드라이버는 있는 클래스 중 하나나 `none`을 쓴다.

| 키 | 뜻 |
|------|------|
| 이름 | 소문자로 시작하는 12자 이하. `drivers/`, `dts/bindings/`의 디렉터리 이름이고 `KW_CLASS_<이름>`이 된다 |
| `id` | 1~254. 한 번 정하면 바꾸지 않는다. 0은 `none`뿐이다 |
| `mandatory-ops` | 클래스 함수 표에서 반드시 채워야 하는 앞쪽 함수의 수. 1~16이고, `none`은 쓰지 않는다 |
| `sources` | 클래스의 공통 코드. 그 클래스의 장치가 있는 이미지에 들어간다 |
| `doc` | 설명 |

UART의 클래스는 `serial`이다. 클래스 `test`는 호스트 테스트의 가짜 장치를 위한 것이고, 클래스를 검사하는 `/chosen` 속성에 써도 된다.

## 생성되는 파일

이미지마다 `<빌드 트리>/images/<이미지>/gen/`에 생긴다. 내용이 같으면 파일을 건드리지 않으므로, 속성 하나를 고치면 그 이미지에서 파일 하나만 다시 컴파일된다.

| 파일 | 내용 |
|------|------|
| `devicetree_facts.h` | 접미사 없는 숫자. C, 어셈블리, 링커 스크립트가 읽는다. 아래 표 |
| `devicetree_generated.h` | 장치 선언, `KW_DT_NUM_DEVICES`, 클래스마다 장치 수 `KW_DT_CLASS_<클래스>`, 쓰인 DMA 채널의 가장 큰 번호 + 1인 `KW_DT_DMA_SLOTS`, 파티션과 저장 장치의 수 `KW_DT_NUM_PARTITIONS`와 `KW_DT_NUM_STORAGE`, 플래시의 것인 칩 선택의 수 `KW_DT_SPI_FLASH_CS`, eMMC 호스트가 있으면 그 수 `KW_DT_MMC_HOSTS`, DMA에 닫힌 레지스터 블록과 열린 데이터 레지스터의 수 `KW_DT_DMA_CLOSED`, `KW_DT_DMA_GRANTS`와 닫힌 자리인지 묻는 `kw_dt_dma_closed()`, 레지스터 주소와 인터럽트 번호, `/chosen`과 별명, 파티션 |
| `devicetree_generated.c` | 장치마다 설정, 데이터, 상태, 장치 객체. 그 뒤에 켜는 순서, 의존 관계, 인터럽트 선마다 장치, 별명, 장치와 저장 장치의 클래스, 모듈을 기다리는 장치, 버스 마스터가 닿는 RAM(`kw_dt_ram[]`), 파티션의 표, 플래시의 칩 선택(`kw_spi_flash_cs[]`), eMMC 호스트(`kw_mmc_hosts[]`) |
| `devicetree_generated.cmake` | 드라이버와 클래스의 소스 목록, 메모리 크기 |
| `devicetree_generated.json` | 같은 내용. 도구와 테스트가 읽는다. `origin`에는 켜진 노드의 속성마다 그 값을 적은 파일과 줄이 있다 (`kw show board`) |
| `kw/dtcfg/<드라이버>.h` | `children`, `optional`인 `dmas`, `flash-cs` 멤버가 있는 드라이버와 클래스 `dma`의 드라이버만: 공통 헤더의 내용과 `<드라이버>_<멤버>_MAX`, `<드라이버>_ANY_DMA`, `<드라이버>_ANY_FLASH_CS`, `<드라이버>_ANY_CLOSED`와 `_CLOSED_LO`, `_CLOSED_HI` |
| `devicetree_report.txt` | 사람이 읽을 요약: 켜는 순서, 빠진 노드와 이유, 파티션, 버스 함수에 닫힌 칩 선택, eMMC 호스트와 DMA에 닫힌 그 레지스터, 쓰이지 않은 속성 |

| 사실 (`devicetree_facts.h`) | 뜻 |
|------|------|
| `KW_DT_PLACEHOLDER` | 지어낸 숫자의 보드 |
| `KW_DT_ROM_BASE`, `_SIZE`, `CODE_RAM`, `DATA_RAM`, `SHARED_RAM`도 같다 | `/chosen`의 메모리 |
| `KW_DT_LOADER_RAM_SIZE`, `KW_DT_IRQ_LINES` | `/chosen`의 숫자 |
| `KW_DT_NUM_CPUS` | `/cpus`의 켜진 코어 수 |
| `KW_DT_NUM_IRQS` | 이미지가 쓰는 가장 높은 선 + 1. 코어 사이 인터럽트는 세지 않는다. 항상 있다 |
| `KW_DT_NUM_HW_IRQS` | 드라이버가 없는 하드웨어의 선의 수 (코어 사이 인터럽트와 `trig_soft` 제외). 항상 있다 |
| `KW_DT_IRQ_PRIO_BITS`, `KW_DT_IRQ_PRIO_LEVELS` | 우선순위의 비트 수(Arm만)와 수 |
| `KW_DT_IRQ_PRIO_MIN` | 이미지에서 가장 급한 선의 우선순위. 선이 없으면 255 |
| `KW_DT_IRQ_DEV_LEVELS` | 장치와 드라이버 없는 하드웨어의 선이 쓰는 서로 다른 우선순위의 수. 코어 사이 인터럽트와 시스템 타이머의 선은 세지 않는다. 항상 있다 |
| `KW_DT_<라벨>_REG_BASE`, `_REG_SIZE`, `_IRQ`, `_IRQ_PRIO` | 드라이버가 없는 하드웨어(`"driver": null`) |

보드가 적지 않은 사실은 정의되지 않는다. 디바이스트리가 없는 묶음(`DTS none`)에는 `KW_DT_NUM_IRQS`, `KW_DT_NUM_HW_IRQS`, `KW_DT_IRQ_DEV_LEVELS`만 있고 모두 0이다.

**켜는 순서.** 필요한 장치가 항상 먼저다. 콘솔, 시스템 타이머, 와치독, `early` 드라이버와 그것들이 필요로 하는 장치가 앞에 오고, 모듈을 기다리는 장치가 끝에 온다. 나머지는 파일에 쓴 순서다. 내장 드라이버의 장치가 모듈로 싣는 드라이버의 장치를 필요로 하면 오류다. 와치독은 부트로더가 이미 켜 두었을 수 있고, 나머지 장치를 켜는 일이 그 제한 시간보다 길 수 있어서 먼저 켠다. 먼저 켜지는 장치는 부트 코어에서 켜지므로, 그런 장치가 있는 보드에서 `KW_CFG_IRQ_CORE`는 0이어야 한다. 아니면 컴파일이 멈춘다.

**드라이버 모델이 없는 펌웨어** (`KW_CFG_DRIVER_MODEL=0`): 드라이버를 하나도 컴파일하지 않고 장치 객체와 표도 없다. 숫자, 곧 `devicetree_facts.h` 전체와 `devicetree_generated.h`의 레지스터 주소와 인터럽트 번호는 그대로 쓸 수 있다.

## 빌드에서 쓰기

이미지는 보드의 디바이스트리를 저절로 쓴다. 한 이미지에서만 다른 것은 인자로 준다. 다음은 콘솔의 속도를 바꾸고 UART 드라이버를 모듈로 돌리는 이미지다.

```cmake
kw_add_image(myapp COMPONENTS kernel arch arch_kernel arch_common soc board boot libc crc
  SOURCES main.c
  DT_OVERLAYS ${CMAKE_CURRENT_SOURCE_DIR}/slow.dts   # &uart0 { current-speed = <9600>; };
  DT_MODULES xuart
  CONFIG KW_CFG_MODULES=1 KW_CFG_DRIVER_MODULES=1)
```

`DT_MODULES`에 적은 드라이버는 이미지에 들어가지 않는다. 그 장치는 설정과 자리만 있고, 드라이버 모듈이 실리면 붙는다. `KW_CFG_DRIVER_MODULES`의 기본값은 0이므로 `DT_MODULES`를 쓰는 이미지는 1로 정한다. 빠뜨리면 컴파일이 멈춘다.

`DT_DEVICES early`는 `kw_dev_init(0)`만 부르고 `kw_dev_init(1)`은 부르지 않는 이미지를 위한 것이다. 콘솔, 시스템 타이머, 와치독, `early` 드라이버와 그것들이 필요로 하는 장치만 남고, 보드의 나머지 장치는 꺼진 것으로 친다. 켜지 않을 장치의 드라이버가 링크되지 않으므로 이미지가 작아진다. `samples/smp_demo`가 그 예다. 보드 `ref_m3`에서 코드가 38,076바이트에서 약 15,600바이트로 줄었다. 빠진 장치는 `devicetree_report.txt`의 `nodes that were left out`에 나온다. 기본값은 `all`이다.

호스트 테스트의 기본값은 디바이스트리 없음이다. 드라이버 테스트는 `DTS full`과 오버레이를 준다. 보드 `sim`에는 빈 버스 `bus`와 선 64개의 인터럽트 컨트롤러가 있고, 테스트가 `&bus { ... };`로 장치를 올린다. 테스트만의 바인딩은 `tests/drivers/<영역>/bindings/`에 둔다.

`.dts`, `.dtsi`, 바인딩, 생성기 가운데 하나라도 바뀌면 다음 빌드가 스스로 다시 구성한다. 트리의 모든 보드는 `ctest -R '^dt\.'`이 검사한다: `dt.check.<보드>`, `dt.compile.<보드>.<이미지>`, `dt.derived`, `dt.doc`.

## 도구를 직접 부르기

도구는 전처리된 파일을 받는다. 다음은 위 예제의 보드를 검사만 한다.

```sh
cc -E -x assembler-with-cpp -nostdinc -undef -D__DTS__ -I dts/common -I ../my-hw/soc/demo -I soc -I boards -o build/demo.pre ../my-hw/boards/demo_board/board.dts
python3 scripts/kwdtgen.py check build/demo.pre -b dts/bindings -b ../my-hw/dts/bindings --source-dir .
```

속성 이름이 틀리면 원래 파일의 자리를 알려 준다.

```console
$ sed 's/current-speed/curent-speed/' ../my-hw/boards/demo_board/board.dts > build/typo.dts
$ cc -E -x assembler-with-cpp -nostdinc -undef -D__DTS__ -I dts/common -I ../my-hw/soc/demo -o build/typo.pre build/typo.dts
$ python3 scripts/kwdtgen.py check build/typo.pre -b dts/bindings -b ../my-hw/dts/bindings || echo "status $?"
build/typo.dts:18: error: property 'curent-speed' of /soc/serial@40001000 is not known to the binding of "acme,uart" (did you mean 'current-speed'?) (binding: ../my-hw/dts/bindings/serial/acme_uart.json)
status 1
```

| 명령 | 하는 일 |
|------|------|
| `board [<파일> ...] -b <디렉터리> ... -o <디렉터리>` | 한 이미지의 파일 여섯과, 표가 있는 드라이버의 `kw/dtcfg/<드라이버>.h`를 만든다. 파일이 없으면 장치가 없는 이미지 |
| `bindings -b <디렉터리> ... -o <디렉터리>` | `kw/class.h`와 `kw/dtcfg/<드라이버>.h` |
| `check <파일> ... -b <디렉터리> ...` | 오류만 찾고 아무것도 쓰지 않는다 |
| `lint -b <디렉터리> ... --source-dir <kw-rtos> [<파일> ...]` | 드라이버 소스의 규칙을 검사한다 ([드라이버 작성 안내서](drivers.md)) |

| 옵션 | 뜻 |
|------|------|
| `-b <디렉터리>` | 바인딩 디렉터리. 여러 번 쓴다. 그중 하나에만 `classes.json`이 있다 |
| `--source-dir <디렉터리>` | `kw-rtos` 디렉터리. 주석의 경로가 짧아지고, 바인딩이 말하는 파일이 있는지 확인한다 |
| `-I <디렉터리>` | `/include/`가 찾을 곳 |
| `--files <파일>` | 읽은 디바이스트리 파일의 경로를 한 줄에 하나씩 적는다. 빌드 시스템이 `/include/`로 읽은 파일의 변경도 알아차리는 데 쓴다 |
| `--image <이름>`, `--name <이름>` | 주석과 메시지에 쓸 이미지 이름과 보드 파일 이름 |
| `--modules <드라이버>,...` | 모듈로 싣는 드라이버 |
| `--irq-prio-default <n>` | 우선순위를 쓰지 않은 선의 우선순위 |

끝내는 값은 0(성공), 1(입력의 오류, 한 줄), 2(잘못된 명령)다. 첫 오류에서 멈추고 아무 파일도 쓰지 않는다. Python의 Traceback이 나오면 도구의 버그다. 같은 입력은 어느 디렉터리에서 돌려도 같은 바이트를 만든다.

## 메시지

메시지는 `파일:줄: error: 설명`이고, 줄은 전처리하기 전의 파일에 있는 자리다. 바인딩의 메시지는 줄 대신 파일 이름으로 시작한다. 아래 표에서 `…`는 노드, 이름, 숫자가 들어가는 자리다. `(did you mean '…'?)`가 붙으면 가장 비슷한 이름이다.

### 문법

| 메시지 | 원인과 해결 |
|------|------|
| `the file must start with '/dts-v1/;' (found …)` | 보드 파일의 첫 줄에 쓴다. 바탕 보드를 `#include`하면 그 파일의 것이 쓰인다 |
| `'/dts-v1/;' is only allowed before the first node` | 오버레이와 파생 보드에서는 지운다 |
| `C preprocessor directive '…' found: run this file through the C preprocessor first …` | 도구를 직접 부를 때 전처리를 건너뛰었다 |
| `… is not supported (…)` | 받지 않는 문법. 괄호 안에 대신 할 일이 있다 |
| `property '…' comes after a child node: …` | 노드 안에서는 속성을 먼저, 자식을 나중에 쓴다 |
| `/delete-property/ must come before the child nodes of …` | 위와 같다 |
| `labels on properties are not supported` | 속성의 라벨을 지운다 |
| `labels inside property values are not supported` | 값 안의 라벨을 지운다 |
| `character literals are not supported: write the number` | `'A'` 대신 숫자로 쓴다 |
| `number '…' has a leading zero …` | 앞의 0을 지우거나 `0x`로 쓴다 |
| `malformed number, found …` | 숫자에 다른 글자가 붙었다 |
| `number does not fit in 64 bits` | 숫자가 너무 크다 |
| `value … does not fit in … bits` | 셀은 32비트다. 큰 값은 두 셀로 나눈다 |
| `a negative number or an operator must be inside parentheses: …` | `<(-1)>`, `<(4 * 1024)>`처럼 쓴다 |
| `unexpected '…' in a cell list …` | 정의되지 않은 매크로다. `#include`가 빠졌거나 이름이 틀렸다 |
| `unexpected '…' in an expression …` | 위와 같다 |
| `unexpected '…' in a property value …` | 위와 같거나, 셀을 `< >`로 싸지 않았다 |
| `expected …, found …` | 그 자리에 다른 것이 있다. 앞줄 끝의 `;`나 `>`가 빠졌을 때가 많다 |
| `missing '>'` | 셀 목록을 닫는다 |
| `missing '}' for node … opened at …` | 그 줄에서 연 노드를 닫는다 |
| `… is not allowed here` | 다른 자리에서 쓰는 지시다 |
| `/delete-property/ is only allowed inside a node` | 노드 안으로 옮긴다: `&라벨 { /delete-property/ 이름; };` |
| `at file level /delete-node/ takes a reference: …` | `/delete-node/ &라벨;` |
| `the root node cannot be deleted` | 루트는 지울 수 없다 |
| `the file defines no root node '/ { ... };'` | 빈 파일이거나 `soc.dtsi`를 읽지 않았다 |
| `division by zero in an expression` | 식을 고친다 |
| `a &reference is only allowed in a 32-bit cell list, …` | `/bits/`를 지운다 |
| `/bits/ must be 8, 16, 32 or 64` | 폭을 고친다 |
| `string is not closed on the same line` | 문자열은 한 줄에 쓴다 |
| `escape '…' in a string is not supported …` | `\"`와 `\\`만 된다 |
| `only printable ASCII characters are allowed in a string` | 문자열에는 한글을 쓸 수 없다. 주석에 쓴다 |
| `comment opened with /* is never closed` | 주석을 닫는다 |
| `'&{' without a closing '}'` | `&{/경로}` |
| `not UTF-8 text (byte … at offset …)` | 파일을 UTF-8로 저장한다 |
| `cannot read …: …` | 파일이 없거나 권한이 없다 |
| `/include/ must be followed by "file name"` | `/include/ "파일"` |
| `/include/ "…": file not found (looked in: …)` | 이름이나 `-I`를 고친다 |
| `/include/ "…": the file includes itself` | 서로 포함하는 고리를 끊는다 |
| `more than … nodes or parentheses inside each other` | 노드나 괄호를 그렇게 깊이 넣을 수 없다 |

### 이름과 참조

| 메시지 | 원인과 해결 |
|------|------|
| `bad node name '…': …` | 이름의 규칙은 [문법](#문법) |
| `bad unit address in node name '…'` | `@` 뒤가 비었거나 쓸 수 없는 글자다 |
| `bad property name '…': …` | 이름의 규칙은 [문법](#문법) |
| `'…' is not a valid label …` | 라벨은 C 식별자다. `-` 대신 `_`를 쓴다 |
| `label '…' is longer than 31 characters` | 줄인다 |
| `label '…' is already used by …` | 라벨은 하나뿐이다. 노드를 옮기는 것이면 먼저 `/delete-node/` |
| `label '…' is not defined…` | 이름이 틀렸거나, 지운 노드를 아직 가리킨다. 가리키는 속성이나 별명도 지운다 |
| `path reference '…' must start with '/'` | `&{/soc/...}` |
| `path '…' does not exist: … has no child '…'…` | 경로를 고친다 |
| `path "…" does not exist (no '…' in …)` | `/chosen`이나 별명의 문자열 경로를 고친다 |
| `node '…' is defined twice inside the same { } of …` | 하나로 합치거나 주소를 다르게 한다 |
| `property '…' is defined twice inside the same { } of …` | 하나를 지운다 |
| `/delete-property/ …: node … has no such property` | 이미 없는 속성이다. 이름이 틀렸거나 바탕이 바뀌었다 |
| `/delete-node/ …: node … has no such child` | 이미 없는 노드다 |
| `… and … would both be called '…' in C: give one of them a label` | 라벨을 붙인다 |
| `labels '…' (…) and '…' (…) give the same C names (…): rename one` | 대소문자만 다른 라벨이다 |

### 노드와 표준 속성

| 메시지 | 원인과 해결 |
|------|------|
| `… is enabled but has no 'compatible' property…` | `compatible`의 철자가 틀렸거나, `/chosen`이 가리키지 않는 메모리 노드다 |
| `compatible "…" in …: use lowercase letters, …` | 소문자로 쓴다 |
| `… is enabled, but none of its compatible strings (…) has a binding: …` | 문자열이 틀렸거나 바인딩이 없다. 바인딩을 쓰거나 `status = "disabled"`로 끈다 |
| `… says status = "okay", but …: enable the parent as well, …` | 부모 버스를 켠다 |
| `status = "…" in …: must be …` | `"ok"`가 아니라 `"okay"` |
| `… uses "…", a stand-in for hardware that is not known, …` | 실제 보드에 임시 장치를 켰다. 실제 IP를 기술하거나 보드 전체를 `kw,placeholder;`로 표시한다 |
| `property '…' is not known in the root node…` | 루트에 쓸 수 없는 속성이다 |
| `property '…' of … is not known in a "…"…` | `fixed-clock`, `simple-bus`, `fixed-partitions`, `mmc-card` 노드에 쓸 수 없는 속성이다. 괄호 안의 이름이 맞는지 본다 |
| `property '…' of … is not known in …` | `/cpus`에는 셀 수 속성만, 그 아래 노드에는 `compatible`, `reg`, `status`, `device_type`만 쓴다 |
| `property '…' of … is not known to the binding of "…"…` | 속성의 철자가 틀렸거나 드라이버가 모른다. 쓰지 않을 속성이면 바인딩의 `ignore`에 넣는다 |
| `property '…' of … must be …` | 값의 모양이 틀렸다: 셀 하나, 문자열 하나, 참조 하나, 빈 값 |
| `… has a 'reg' property, so its parent … must define …` | 부모에 `#address-cells`와 `#size-cells`를 쓴다 |
| `… = <…> in … is not supported (allowed: …)` | 주소는 1~2셀, 크기는 0~2셀이다 |
| `node … has a unit address but no 'reg' property` | `reg`를 쓰거나 이름에서 `@주소`를 뺀다 |
| `node … has 'reg' but no unit address: name it …` | 메시지가 말하는 이름으로 바꾼다 |
| `unit address '@…' of … must be lowercase hexadecimal …` | `@4000A000`이나 `@0x40`이 아니라 `@4000a000`, `@40` |
| `unit address of … is … but the first address in 'reg' is …` | 둘 중 하나가 틀렸다 |
| `'reg' of … has … cells; expected a multiple of …` | 부모의 셀 수와 맞지 않는다 |
| `non-empty 'ranges' in … is not supported: …` | 자식에 CPU 주소를 쓰고 `ranges;`로 둔다 |
| `… wants a memory-mapped address, but a bus above … has no 'ranges;'` | 버스 노드에 `ranges;`를 쓴다 |
| `…: address … does not fit in 32 bits` | 주소가 4 GiB를 넘는다 |
| `register ranges overlap: … and …` | 두 장치의 주소가 겹친다 |
| `'reg' of …: the register block at … has the size 0` | 켜진 장치의 레지스터 블록에는 크기가 있어야 한다 |
| `'reg' of …: the register block … leaves the 32-bit address space` | 주소나 크기가 틀렸다 |
| `… and … have the same address … on their bus: delete or disable one of them` | I2C 주소, SPI 칩 선택, SPMI 주소 하나에 장치가 둘이다. 바탕 보드의 장치를 지우거나 끈다 |
| `register range … of … lies in the memory … (…)` | 장치의 주소가 RAM 안에 있다. 주소를 고치거나 메모리 노드의 `reg`를 줄인다 |
| `register range … of … lies in the memory …, which /chosen gives to the images (…)` | 장치의 주소가 이미지의 RAM 안에 있다. 주소를 고치거나 메모리 노드의 `reg`를 줄인다 |
| `channel … of … is named by two 'dmas' entries, of … and of …: a channel has one user` | 한 항목에 다른 채널을 준다. 쓰지 않는 장치면 끈다 |
| `… has … 'dmas' and the names …: "…" takes the entries …, all of them or none` | 바인딩이 아는 채널을 모두 이름과 함께 적거나 하나도 적지 않는다 |
| `'dma-names' of …: no field of the binding of "…" uses the entry "…"` | 이름을 바인딩의 것으로 고친다 |
| `'dmas' of … name … and …: driver "…" uses one controller for all entries` | 한 노드의 채널은 모두 한 DMA 컨트롤러의 것이어야 한다 |
| `entry … of '…' in … must start with a &reference to the provider` | `clocks = <&clkc 1>;`처럼 참조로 시작한다. 앞 항목의 숫자가 너무 많을 때도 나온다 |
| `… is used in '…' of … but has no … property` | 제공자에 `#clock-cells`나 `#dma-cells`를 쓴다 |
| `entry … of '…' in …: … needs … number(s) after the reference (…)` | 제공자가 말하는 수만큼 숫자를 쓴다 |
| `'…' of … has … name(s) but '…' has …` | 이름의 수와 항목의 수를 맞춘다 |
| `'…' of … contains the same name twice` | 이름을 다르게 한다 |
| `'clock-names' of …: no field of the binding of "…" uses the clock "…"…` | 이름을 바인딩의 것으로 고친다. 드라이버가 쓰지 않는 클록이면 항목을 지우거나, 바인딩의 `ignore`에 `clock-names`를 넣는다 |
| `'#…-cells' of … is …, but the binding of driver "…" says …` | 바인딩이 정한 수로 쓴다 |
| `…: a "fixed-clock" needs 'clock-frequency' and #clock-cells = <0>` | 두 속성을 쓴다 |
| `…: clock-frequency must not be 0` | 실제 주파수를 쓴다 |
| `…: #clock-cells of … must be 0 or 1` | 클록 번호는 숫자 하나다 |

### 장치

| 메시지 | 원인과 해결 |
|------|------|
| `field '…' of … (binding …): value … is outside …` | 바인딩의 `min`, `max`를 벗어났다 |
| `field '…' of … (binding …): value … is not one of …` | 허용된 값이 목록에 나온다 |
| `field '…' of … (binding …): value … does not fit in …` | 멤버의 타입보다 크다 |
| `field '…' of … (binding …) needs …, and the binding gives no default` | 필수 속성이 없다 |
| `field '…' of … (binding …) needs property '…', and the field is not optional` | 필수 배열이 없다 |
| `… needs property '…' for …` | 필수 속성이 없다 |
| `… (compatible "…") needs … for …` | `reg`나 `clocks`의 항목, 또는 참조 속성이 없다. 이름으로 찾는 항목이면 `clock-names` 등을 확인한다 |
| `… needs 'reg' entry … for …` | 두 번째 레지스터 블록이 없다 |
| `property '…' of … is "…"; allowed: …` | 허용된 문자열 중에서 고른다 |
| `… wants number … of a '…' entry, but … gives only …` | 제공자의 셀 수가 바인딩의 생각보다 적다 |
| `… needs … (…), but that node is not a device: …` | 필요한 장치가 꺼져 있다. 켜거나, 참조를 지운다 |
| `… needs … ('clocks' entry …), but that node has …` | 고정 클록이 꺼져 있다 |
| `…: … must be a device of class '…', but … is of class '…'` | 다른 종류의 장치를 가리켰다 |
| `… must be a child of a… bus controller` | 부품을 맞는 버스 노드 아래로 옮긴다 |
| `… cannot be on the bus of … runs commands of memory chips only…` | 그 SPI 컨트롤러에는 메모리 칩만 달 수 있다. 부품을 다른 SPI 컨트롤러로 옮긴다. 드라이버가 정말 `kw_spi_mem()`만 부른다면 그 바인딩에 `"spi-mem": true`를 넣는다 |
| `… has the chip select …, but … has only 0..… (num-cs)` | 플래시의 `reg`나 컨트롤러의 `num-cs`를 고친다 |
| `… is a flash on an SPI bus and has no 'reg': …` | 꺼 둔 플래시에도 칩 선택을 적는다 |
| `… has … chip selects in 'reg': …` | 플래시 드라이버는 칩 선택 하나만 쓴다. 칩마다 노드를 하나씩 둔다. 드라이버가 없는 것은 꺼 둔다 |
| `… has the chip select … of …, which belongs to the disabled flash …: delete the flash node (/delete-node/) if the chip is not fitted` | [플래시의 칩 선택](#플래시의-칩-선택)은 꺼 둔 노드의 것도 닫혀 있다. 칩이 없는 보드라면 노드를 지운다 |
| `… is a flash on the bus of …, whose driver "…" is a loadable module: …` | 플래시가 달린 컨트롤러의 드라이버를 `DT_MODULES`에서 뺀다 |
| `the driver "…" of … is a loadable module: only a built-in driver can send commands to a flash on an SPI bus` | 플래시의 드라이버를 `DT_MODULES`에서 뺀다 |
| `'…' of …: a chip select of the flash … would be a pin that anybody can drive: …` | 플래시는 컨트롤러 자신의 칩 선택에 단다 |
| `board enables both '…' and '…' (exclusive group '…'): enable only one` | 둘 중 하나를 끈다 |
| `devices depend on each other in a loop: …` | 서로 필요로 하는 장치다. 참조 하나를 끊는다 |
| `… is built in but needs …, whose driver "…" is a loadable module` | 둘 다 모듈로 하거나 둘 다 내장한다 |
| `--modules …: no binding names a driver "…"…` | `DT_MODULES`의 이름을 고친다 |
| `… devices: at most … are supported` | 장치 번호는 한 바이트다 |
| `more than 255 dependencies between devices` | 의존 관계의 수가 한 바이트를 넘었다 |
| `… and … are both row … of a table: …` | 줄 번호를 다르게 한다 |
| `…: the unit address is the number of a row, at most …` | `@` 뒤는 주소가 아니라 줄 번호다 |
| `the child nodes of … are rows of a table: …` | 자식 모두에 번호를 쓰거나 모두 쓰지 않는다 |
| `rows of … (member '…'): unit address … is missing or disabled, …` | 번호를 이어서 쓰거나, 바인딩의 줄에 0이 아닌 `const`를 둔다 |

### 인터럽트

| 메시지 | 원인과 해결 |
|------|------|
| `… has 'interrupts' but no interrupt controller: …` | 버스에 `interrupt-parent`를 쓴다. 코어 파일(`armv7-m.dtsi`)을 읽었는지 확인한다 |
| `interrupt parent … of … needs 'interrupt-controller;' and '#interrupt-cells'` | 가리킨 노드가 컨트롤러가 아니다 |
| `'interrupts' of … has … cells; expected a multiple of …` | 보통 두 셀이다: 선, 우선순위 |
| `'interrupts-extended' is not supported: …` | `interrupts`와 `interrupt-parent`를 쓴다 |
| `interrupt … of …: its interrupt parent … is not the interrupt controller of the CPU (…): …` | 다른 장치를 거치는 인터럽트는 지원하지 않는다 |
| `interrupt … of …: its interrupt parent … is not an enabled interrupt controller of a CPU …` | 컨트롤러가 꺼져 있거나 `compatible`이 목록에 없다 |
| `… and … are both an interrupt controller of the CPU: …` | 하나만 켠다 |
| `property '…' is not known in the interrupt controller "…"…` | 철자를 고친다 |
| `… ("…") needs '…' (…): it is a fact of the chip, set it in soc.dtsi` | 칩 문서의 우선순위 비트 수를 `&nvic { ... };`에 쓴다 |
| `'…' of an "…" is …, not …` | 그 컨트롤러가 가질 수 없는 수다 |
| `… ("…") needs 'interrupt-controller;' and '#interrupt-cells = <2>' …` | 두 속성을 쓴다 |
| `--irq-prio-default … is outside …` | 옵션의 값을 고친다 |
| `interrupt … of …: priority … is outside …` | 우선순위는 0부터 수 - 1까지다 |
| `interrupt … of … does not exist: the controller has lines …` | 선 번호나 `kw,irq-lines`가 틀렸다 |
| `interrupt … of … does not exist: … has lines … (…)` | 그 종류의 컨트롤러에 있을 수 없는 선이다 |
| `chosen 'kw,irq-lines' = …, but … has at most … lines (…)` | 컨트롤러의 종류나 `riscv,ndev`가 허락하는 수를 넘었다 |
| `'riscv,ndev' of an "…" is 1 to …, not …` | 0번을 뺀 선의 수를 쓴다 |
| `interrupt … is used by both … and …: …` | 한 선은 장치 하나만 쓴다 |
| `…: driver "…" has an interrupt handler, but the node has no 'interrupts' property` | `interrupts`를 쓴다 |
| `… is labelled 'ipi': it needs a binding with "driver": null and an 'interrupts' property` | 라벨 `ipi`는 코어 사이 인터럽트에만 쓴다 |
| `interrupt … of …: priority … is less urgent than the inter-processor interrupt …` | 코어 사이 인터럽트의 우선순위 숫자를 가장 크게 한다 |

### `/chosen`, `/aliases`, 파티션

| 메시지 | 원인과 해결 |
|------|------|
| `unknown property '…' in /chosen…` | 쓸 수 있는 속성은 [위의 표](#chosen-aliases-루트-노드) |
| `chosen '…' points to …, which is not a device: …` | 그 장치를 켠다 |
| `chosen '…' must name a device of class '…', but …` | 콘솔은 `serial`, 시스템 타이머는 `timer` 장치다 |
| `chosen 'kw,system-timer' names …, which has no 'kw,always-on;': …` | 타이머 노드에 `kw,always-on;`을 쓴다. 없으면 절전 때 커널의 시간이 멈춘다 |
| `chosen '…' must not be 0` | 실제 값을 쓴다 |
| `/chosen: '…' names …, which has …` | 메모리 노드가 꺼져 있다 |
| `chosen '…' must point to a node with exactly one memory-mapped 'reg' entry` | 크기가 0이거나 항목이 여럿이다 |
| `memory regions … and … overlap` | `reg`를 고친다 |
| `the memory … must have exactly one memory-mapped 'reg' entry` | 조각마다 노드 하나를 쓴다 |
| `property '…' of the memory … is not known…` | 쓸 수 있는 속성은 [위의 표](#메모리-노드) |
| `'kw,heap' of … must be "on" or "off", not "…"` | 둘 중 하나를 쓴다. 속성이 없으면 제한이 없는 RAM은 들어간다 |
| `'kw,one-core' = … in …: there is no such core` | `/cpus`에 있는 코어의 번호를 쓴다 |
| `'kw,heap-keep-out' of … has … cells: expected pairs of offset and size` | 시작과 크기를 짝으로 쓴다 |
| `'kw,heap-keep-out' of …: the part at … with … bytes is empty, overlaps the next one or leaves the memory` | 시작은 노드의 처음부터 센다. 부분끼리 겹치면 안 된다 |
| `chosen 'kw,loader-ram-size' = … does not fit into the code RAM (kw,code-ram)` | 코드 RAM보다 작아야 한다 |
| `alias name '…': 1 to 31 characters from [0-9a-z-]` | 소문자로 쓴다 |
| `alias '…' must be a node path: …` | `<&uart0>`이 아니라 `&uart0` |
| `alias '…' points to …, which is enabled but has no driver: …` | 드라이버가 있는 장치만 `kw_dev_find()`로 찾을 수 있다 |
| `alias '…' is longer than 15 characters: …` | 줄인다 |
| `alias '…' names itself: …` | 별명이 별명을 거쳐 자신으로 돌아온다. 하나는 `&라벨`이어야 한다 |
| `… holds partitions, but no node above it is a storage device with a driver` | 저장 장치 노드 안에 둔다 |
| `… holds partitions, but the binding of driver "…" has no "partition-unit"` | 저장 장치가 아니다 |
| `… holds partitions, but its driver "…" is a loadable module: …` | 그 드라이버를 `DT_MODULES`에서 뺀다 |
| `a fixed-partitions node must be named …` | 세 이름 중 하나를 쓴다 |
| `'size' of … must be one or two cells: the capacity in bytes` | 용량을 바이트로 쓴다 |
| `partition … needs exactly one 'reg' entry <offset size>` | 시작과 크기 하나씩 |
| `property '…' is not supported in a partition…` | 파티션의 속성은 다섯뿐이다 |
| `partition label "…": 1 to 31 characters …` | 쓸 수 있는 글자로 바꾼다 |
| `partition label "…" is reserved (KW_PART_… is a flag)` | 다른 이름을 쓴다 |
| `the driver "…" of the eMMC host … is a loadable module: …` | 그 드라이버를 `DT_MODULES`에서 뺀다 ([eMMC 호스트](#emmc-호스트)) |
| `… is a child of the eMMC host …: only an eMMC, compatible = "mmc-card", can be behind it` | eMMC 호스트에는 다른 장치를 달 수 없다 |
| `the registers of … lie in those of the disabled node …, which are closed to DMA: delete that node (/delete-node/)` | 꺼 둔 컨트롤러가 이 칩에 없다면 노드를 지운다. 있다면 두 노드 가운데 하나의 `reg`가 틀렸다 |
| `the registers … of …, which are closed to DMA, lie in the memory …` | 컨트롤러나 메모리의 `reg`를 고친다 |
| `the driver "…" of the DMA controller … is a loadable module: …` | 그 드라이버를 `DT_MODULES`에서 뺀다 ([DMA에 닫힌 레지스터](#dma에-닫힌-레지스터)) |
| `… has a flash and moves its data by DMA (entry … of 'dmas'), but the binding of driver "…" does not say through which register: …` | 바인딩에 `"dma-data"`를 넣는다 |
| `the data register at offset … ("dma-data" of …) lies outside of the first register block of …` | 바인딩의 자리나 노드의 `reg` 크기를 고친다 |
| `the partition "…" has the name of a whole boot area: …` | eMMC의 부트 영역과 이름이 겹친다. 다른 라벨을 쓴다 |
| `… areas are closed for writing, at most 16 can be: …` | `kw,guarded`나 `read-only`를 줄이거나 이웃한 파티션을 합친다 |
| `partition "…" needs 'kw,index = <n>' (0 to 254): …` | 보드에서 쓰지 않은 번호를 준다 |
| `partitions "…" (…) and "…" both have kw,index …` | 새 파티션에 새 번호를 준다. 있던 번호를 바꾸지 않는다 |
| `boot slots (kw,index 1 to 4) lie on two devices: …` | 번호 1~4는 BL1과 펌웨어의 자리다. 네 자리를 한 저장 장치에 둔다 |
| `two partitions are called "…"` | 이름을 다르게 한다 |
| `partition "…": offset … and size … must be non-zero multiples of … bytes …` | 장치의 단위에 맞춘다 |
| `partition "…" overlaps the previous partition (or is out of order)` | 시작 주소 순서로 쓴다 |
| `partition "…" ends at …, but … has only … bytes (property 'size')` | 파티션이나 `size`가 틀렸다. `size`는 바이트다 |
| `partition "…" does not fit in 32-bit unit numbers` | eMMC에서 2 TiB를 넘었다 |

### 바인딩과 클래스

앞에 파일 이름이 붙는다.

| 메시지 | 원인과 해결 |
|------|------|
| `unknown key '…' in …` | 키의 철자를 고친다 |
| `…"…" must be …` | 값의 JSON 타입이나 범위가 틀렸다 |
| `key '…' is written twice` | 하나를 지운다 |
| `not valid JSON: …` | 쉼표, 괄호, 따옴표를 확인한다. 주석은 쓸 수 없다 |
| `a binding is a JSON object` | 전체를 `{ }`로 싼다 |
| `a binding file belongs into the directory of its class` | `dts/bindings/<클래스>/`로 옮긴다 |
| `binding has no '…' entry` | `compatible`과 `driver`는 필수다 |
| `"compatible" is empty` | 문자열을 하나 이상 쓴다 |
| `"driver" must be a lower-case C identifier or null` | 이름을 고친다 |
| `the binding of driver "…" must be called ….json` | 파일 이름을 드라이버 이름과 같게 한다 |
| `class '…' does not match the directory '…': …` | 메시지가 말하는 디렉터리로 옮긴다 |
| `unknown class '…'…` | `classes.json`에 있는 이름을 쓴다 |
| `driver "…" is defined by … and by …` | 두 루트에 같은 드라이버가 있다. 하나의 이름을 바꾼다 |
| `compatible "…" has two bindings: … and …` | 한 문자열은 한 바인딩에만 있다 |
| `"compatible" has "…" twice` | 한 번만 쓴다 |
| `"…": file names are relative to the drivers directory` | 절대 경로를 쓰지 않는다 |
| `file … does not exist below the drivers directory` | `sources`나 `header`의 파일을 만든다 |
| `"data" needs "header": …` | 타입을 선언한 헤더를 적는다 |
| `"exclusive" is the name of a group: …` | 소문자, 숫자, `-` |
| `two generated constants have the same name` | `bits`나 `map`의 이름을 다르게 한다 |
| `compatible ids collide: …` | 식별 번호가 우연히 같다. 필드 하나의 이름을 바꾼다 |
| `the id of driver "…" is 0: …` | 위와 같다 |
| `every entry of "fields" needs "name" and "type"` | 두 키를 쓴다 |
| `field name '…' must be a lower-case C identifier` | 이름을 고친다 |
| `field '…' is listed twice` | 이름을 다르게 한다 |
| `field name '…' is a word of the C language` | 구조체 멤버의 이름이 된다. 다른 이름을 쓴다 |
| `field '…': "…" has "…" twice` | `map`의 문자열이나 `bits`의 속성은 한 번만 쓴다 |
| `field '…': "…" … does not fit in …` | `min`, `max`, `enum`의 수가 `type`의 범위 밖이다 |
| `field '…': "min" … is larger than "max" …` | 둘을 고친다 |
| `field '…': "…" … is not a value that the field can have (…)` | `const`, `default`, `by-compatible`의 수도 `type`, `min`, `max`, `enum`에 맞아야 한다 |
| `field '…' has unknown type '…' …` | 허용된 타입이 목록에 나온다 |
| `field '…': type '…' is not possible in a row of a "children" table` | 줄에는 숫자, 표시, 클록, 장치, 주소만 쓴다 |
| `field '…': "…" is no property name: '…'` | 속성 이름의 규칙은 [문법](#문법) |
| `field '…': "width" must be u8, u16 or u32` | |
| `field '…': "bits" must be a list of …` | 폭보다 비트가 많으면 `width`를 늘린다 |
| `field '…': each entry of "bits" is …` | 상수는 대문자다 |
| `field '…': each entry of "map" is …` | 상수는 대문자다 |
| `field '…': "map" is a list of … for a "prop"` | `map`은 `prop`과 함께 쓴다 |
| `field '…': "default" is a number, …` | `map`이 있으면 문자열, 없으면 숫자 |
| `field '…' needs exactly one source: …` | [숫자](#필드)의 출처 하나를 고른다 |
| `field '…' needs exactly one of "phandles", "phandle" or "parent": true` | 장치를 찾는 방법 하나를 고른다 |
| `field '…': a number taken from "phandles" needs "cell"` | 몇 번째 숫자인지 쓴다 |
| `field '…': "part" can only be "size"` | |
| `field '…' needs "…": …` | 그 타입에 필요한 키가 없다 |
| `field '…': "of" must name an array or children field of this binding` | 셀 배열이나 표의 이름을 쓴다 |
| `field '…': unknown class '…'…` | 가리키는 장치의 클래스 이름을 고친다 |
| `field '…' of …: "by-compatible" has no entry for "…"` | 새 `compatible` 문자열에도 값을 준다 |
| `field '…' of …: "by-compatible" has an entry for "…", …` | 문자열의 철자를 고친다 |
| `a table cannot be called '…': …` | 다른 이름을 쓴다 |
| `a controller with "bus": "spi" needs exactly one field of type "flash-cs", this one has …: …` | `{"name": "flash_cs", "type": "flash-cs"}`를 넣고, 드라이버의 모든 연산에서 `KW_SPI_ISSUE()`를 부른다 ([드라이버](drivers.md#버스-위의-장치)) |
| `a field of type "flash-cs" is for a controller with "bus": "spi"` | 그 필드를 뺀다 |
| `"dma-data": "…": the key is for a controller with "bus": "spi" and names entries of 'dmas' that a field takes, one of …` | 필드가 `"entry"`로 받는 이름을 쓴다 |
| `"dma-data": "…": … is no offset of a register of 32 bits` | 4의 배수로 쓴다 |
| `binding directory … does not exist` | `-b`의 디렉터리를 고친다 |
| `expected exactly one classes.json in …, found …` | 밖의 루트에는 `classes.json`을 두지 않는다 |
| `the classes are a JSON object: …` | 전체를 `{ }`로 싼다 |
| `class name '…': …` | 소문자로 시작하는 12자 이하 |
| `class '…' must be a JSON object` | |
| `class '…' needs "id": …` | 1~254의 새 번호를 준다 |
| `classes '…' and '…' have the same id …` | 새 클래스에 새 번호를 준다 |
| `class '…': "mandatory-ops" must be …` | 1~16. 필수 함수가 없는 클래스는 표가 없는 드라이버를 받게 된다. `none`에는 쓰지 않는다 |
| `class "none" (id 0) is missing` | `none`은 항상 있다 |
