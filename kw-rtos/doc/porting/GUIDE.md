# 포팅 안내서

kw-rtos를 새 칩, 파생 칩, 새 보드, 파생 보드, 새 CPU 아키텍처로 옮기고, 드라이버를 더하는 순서다. 무엇을 만들어야 하는지의 전체 표는 [CONTRACT.md](CONTRACT.md)이고, 보드마다 어디까지 됐는지는 [STATUS.md](STATUS.md)에 있다. 둘 다 도구가 만든다. 칩의 ROM 코드와 BL1은 이 트리와 별개의 프로젝트이며 여기서 다루지 않는다.

- [내 경우는 어느 것인가](#내-경우는-어느-것인가)
- [수준](#수준)
- [따라 하기: 파생 보드 하나를 끝까지](#따라-하기-파생-보드-하나를-끝까지)
- [파생 칩과 개정판](#파생-칩과-개정판)
- [새 보드](#새-보드)
- [새 칩](#새-칩)
- [드라이버](#드라이버)
- [새 아키텍처](#새-아키텍처)
- [실제 보드에서 시험하기](#실제-보드에서-시험하기)
- [증거 남기기](#증거-남기기)
- [막혔을 때](#막혔을-때)

## 내 경우는 어느 것인가

| 가진 것 | 만들 것 | 시작하는 명령 |
|---|---|---|
| 있는 보드와 부품, 핀, 저장 장치가 조금 다른 보드 | 다른 점만 적은 보드 | `kw new board <이름> --from <바탕>` |
| 있는 칩과 RAM, 코어 수, 장치가 조금 다른 칩 | 다른 점만 적은 칩, 그 칩을 쓰는 보드 | `kw new soc <이름> --from <바탕>` |
| 같은 칩의 새 개정판 | 결함 표시만 다른 칩, 번호는 그대로 | `kw new soc <이름> --from <바탕> --same-identity` |
| 있는 칩을 얹은 전혀 다른 보드 | 보드 | `kw new board <이름> --soc <칩> --cpu <종류>` |
| 새 칩 | 칩, 보드, 대개 UART 드라이버 | `kw new soc <이름> --cpu <종류>` |
| 칩에 있는, 드라이버가 없는 장치 | 드라이버, 바인딩, 모델, 테스트 | `kw new driver <이름> --class <클래스>` |
| 새 CPU 아키텍처 | `arch/` 아래의 디렉터리와 몇 군데의 한 줄 | `kw new arch <이름>` |

위에서 아래로 갈수록 일이 많다. **가장 위에서 맞는 줄을 고른다.** 파일을 복사해서 고치는 방법은 쓰지 않는다. 바탕의 수정이 사본에는 오지 않기 때문이다.

공용 코드(`kernel/`, `drivers/`, `subsys/`, `lib/`)는 칩이나 보드의 이름을 묻지 않는다. 그래서 새 칩과 새 보드는 자기 디렉터리 밖의 파일을 바꾸지 않는다. 이 소스 트리 밖의 디렉터리에 두고 `kw --root <디렉터리>`로 알려 주면 된다. 제품의 칩과 보드는 그렇게 두는 것이 좋다.

## 수준

포팅은 한 번에 되지 않는다. 다섯 수준으로 나누고, 아래 수준이 끝난 다음에 위로 간다.

| 수준 | 뜻 | 확인하는 것 |
|---|---|---|
| 0 | 빠진 것이 없다 | `kw port check <보드>`. 하드웨어가 필요 없다 |
| 1 | 켜진다 | 이미지 `port_conf` |
| 2 | 코어 하나에서 커널이 맞게 돈다 | `port_conf` |
| 3 | 모든 코어가 맞게 돈다 | `port_conf` |
| 4 | 드라이버와 부팅 | 이미지 `port_drv` |

`kw port check`의 결과는 넷이다. `DONE`은 됐다, `MISSING`은 없거나 틀렸다, `PLACEHOLDER`는 있지만 임시 값이거나 빈 함수다, `SKIP`은 이 보드에는 해당하지 않는다. `MISSING`이 하나라도 있으면 종료 상태가 1이다. `--strict`를 주면 `PLACEHOLDER`도 실패다. 양산할 보드는 `--strict`로 통과해야 한다.

## 따라 하기: 파생 보드 하나를 끝까지

프로젝트를 처음 보는 사람이 이 장만으로 자기 보드를 돌려 보는 연습이다. 하드웨어는 필요 없다. 시뮬레이터에서 도는 Cortex-M3 보드 `emu_m3`에서 RAM이 적은 칩 `acme_m3`와 보드 `acme_dev`를 파생한다. 이름과 번호는 지어낸 것이다.

명령은 이 소스 트리의 최상위 디렉터리에서 적힌 순서대로 실행한다. 새 파일은 모두 옆 디렉터리 `../acme`와 `../blinky`에 생긴다. `build/acme_dev-make`는 Ninja가 있는 컴퓨터에서는 `build/acme_dev`다. 이 장의 명령은 테스트(`tests/tools/test_docs.py`)가 적힌 그대로 실행한다.

### 1. 도구 확인

<!-- walk -->
```sh
python3 scripts/kw doctor --require emu_m3
```

없는 도구와, 없어서 못 하는 일이 나온다. Python 3.11 이상, CMake 3.21 이상, `make`나 Ninja, `arm-none-eabi-gcc`가 있어야 한다. 이 명령은 아무것도 설치하지 않는다.

### 2. 칩과 보드 만들기

<!-- walk -->
```sh
mkdir ../acme
python3 scripts/kw --root ../acme new soc acme_m3 --from emu_m3 --chip-id 0x5803
python3 scripts/kw --root ../acme new board acme_dev --from emu_m3 --soc acme_m3 --board-id 0x0001
```

파일은 둘뿐이다. `soc.cmake`와 `board.cmake`에 바탕의 이름과 번호가 있다. 나머지는 모두 바탕에서 온다. 번호를 빼면 비어 있는 시험용 번호(0x4B70~0x4B7F)를 준다. 제품의 칩 번호는 ROM과 BL1에 적은 것과 같아야 한다.

이 디렉터리를 나중에 다시 쓸 때도 `--root ../acme`를 준다. 이 옵션은 명령 이름보다 앞에 온다.

### 3. 다른 점 적기

칩은 RAM이 적다. 디바이스트리에 다른 노드만 적는다. 뒤에 적은 값이 바탕의 값을 이긴다.

<!-- walk -->
```sh
cat > ../acme/soc/acme_m3/soc.dtsi <<'END'
/* acme_m3: emu_m3 with less RAM. Only the differences. */
#include <emu_m3/soc.dtsi>

&code_ram {
	reg = <0x10000000 0x18000>;		/* 96 KB */
};

&data_ram {
	reg = <0x20000000 0xc000>;		/* 48 KB */
};
END
cat > ../acme/boards/acme_dev/board.dts <<'END'
/* acme_dev: emu_m3 whose console is a device of the firmware. Only the differences. */
#include <emu_m3/board.dts>

/ {
	model = "acme development board";

	chosen {
		stdout-path = &emu_console;
	};
};

&emu_console {
	status = "okay";
};
END
```

파생 파일은 바탕 파일을 `<바탕/파일>`로 읽는다. `"soc.dtsi"`처럼 따옴표를 쓰면 구성이 오류로 멈춘다.

### 4. 빠진 것 찾기

<!-- walk status=1 -->
```sh
python3 scripts/kw --root ../acme port check acme_dev
```

```text
MISSING     rule.derive.budget       boards/emu_m3/budgets.conf:3: image:* load=114688, but the chip has 81920
```

일부러 하나를 빠뜨렸다. 크기 한도도 바탕에서 물려받는데, 바탕의 한도는 새 칩의 RAM보다 크다. 그대로 두면 너무 큰 이미지를 빌드가 막지 못한다. 보드의 한도를 적는다. 코드 RAM은 96 KB에서 로더 영역 16 KB를 뺀 81920바이트, 데이터 RAM은 48 KB에서 맨 앞의 공유 블록 64바이트를 뺀 49088바이트다.

<!-- walk -->
```sh
cat > ../acme/boards/acme_dev/budgets.conf <<'END'
image:*        load=81920 ram=49088
END
python3 scripts/kw --root ../acme port check acme_dev
```

마지막 줄이 `0 MISSING`이면 수준 0이다. 바탕과 무엇이 달라졌는지, 어느 파일 때문인지는 다음으로 본다. 다른 것이 있으면 종료 상태가 1이다.

<!-- walk status=1 -->
```sh
python3 scripts/kw --root ../acme diff board acme_dev emu_m3
```

### 5. 커널이 맞게 도는지 보기

`port_conf`는 부팅, 틱, 인터럽트, 문맥 전환, 코어 사이의 일을 하나씩 해 보고 결과를 한 줄씩 콘솔에 낸다. `port_drv`는 드라이버와 부팅 계약을 본다.

<!-- walk -->
```sh
python3 scripts/kw --root ../acme build acme_dev -t port_conf -t port_drv
mkdir -p ../acme/doc/porting/evidence/acme_dev
```

<!-- walk status=124 -->
```sh
python3 scripts/kw --root ../acme run acme_dev port_conf -- --schedule cycles --steps 900000000 --chip-id 0x5803 > ../acme/doc/porting/evidence/acme_dev/port_conf.log
```

<!-- walk status=124 -->
```sh
python3 scripts/kw --root ../acme run acme_dev port_drv -- --schedule cycles --steps 900000000 --chip-id 0x5803 --warm-resets 1 > ../acme/doc/porting/evidence/acme_dev/port_drv.log
```

종료 상태 124는 정상이다. 펌웨어는 마지막 줄 뒤에도 계속 돌고, 시뮬레이터가 `--steps`에서 끊는다. `--` 뒤는 시뮬레이터의 옵션이다.

| 옵션 | 까닭 |
|---|---|
| `--schedule cycles` | 시간을 재는 항목이 있다. 명령마다 CPU 설명서의 사이클을 센다 |
| `--chip-id 0x5803` | 시뮬레이터가 로더 대신 써 두는 칩 번호. 이미지의 번호와 다르면 `chain.info`가 실패한다 |
| `--warm-resets 1` | `chain.request`가 칩을 한 번 리셋한다 |

로그의 한 줄은 `$KT,2,pass,0,"tick.rate"*....`처럼 수준, 결과, 코드, 항목, 검사값이다. 끝까지 돌았으면 마지막 줄이 `$KT,end`로 시작한다. 이제 정적 검사의 결과를 옆에 두고 표를 만든다.

<!-- walk -->
```sh
cp build/acme_dev-make/port-check.json ../acme/doc/porting/evidence/acme_dev/
python3 scripts/kw --root ../acme port report -o ../acme/STATUS.md
grep acme_dev ../acme/STATUS.md
```

`acme_dev` 줄의 `Level`이 4다. `Skipped`의 항목은 이 칩에 없는 하드웨어의 것이라 수준을 깎지 않는다. 실제 보드에서는 `By hand`에 `time.clock`이 나온다. 로그가 증명하지 못해 사람이 [재야 하는](#실제-보드에서-시험하기) 항목이다. `-o`를 빼면 이 트리의 `doc/porting/STATUS.md`를 덮어쓰니, 트리 밖의 보드에는 꼭 준다.

### 6. 내 프로그램 돌리기

<!-- walk -->
```sh
python3 scripts/kw new app blinky --dir ../blinky
cat > ../blinky/main.c <<'END'
/* blinky: one thread that prints the seconds. */
#include <kw/device.h>
#include <kw/fmt.h>
#include <kw/kw.h>
#include <kw/kw_arch.h>

static kw_thread_t thread;
static uint32_t stack[256];                 /* 1024 bytes */

static void run(void *arg)
{
    uint32_t seconds = 0;

    (void)arg;
    (void)kw_dev_init(1);                   /* the devices that need a thread */
    for (;;) {
        kw_printf("%u s\n", (unsigned)seconds++);
        (void)kw_thread_sleep(KW_MS(1000));
    }
}

int main(void)
{
    kw_kernel_init();
    (void)kw_dev_init(0);                   /* the devices that everything needs: clocks, console */
    if (kw_thread_create(&thread, "blinky", run, NULL, stack, sizeof stack, KW_PRIO_LOWEST - 1, KW_AFFINITY_ANY) != KW_OK)
        kw_fatal_hook(2, &thread);
    (void)kw_arch_start_secondaries();
    kw_kernel_start();
    return 0;
}
END
python3 scripts/kw --app ../blinky --root ../acme build acme_dev
```

<!-- walk status=124 -->
```sh
python3 scripts/kw --app ../blinky --root ../acme run acme_dev -- --steps 250000000
```

```text
0 s
1 s
2 s
```

파생 보드에서 자기 프로그램이 돈다. 애플리케이션을 더 만들려면 [applications.md](../applications.md), 장치를 더 적으려면 [devicetree.md](../devicetree.md)를 본다.

## 파생 칩과 개정판

파일마다 무엇이 이기는지는 [BUILD.md의 파생 칩과 보드](../BUILD.md#파생-칩과-보드)에 표로 있다. 자주 하는 일은 이렇다.

| 다른 점 | 적는 곳 |
|---|---|
| RAM 크기 | 칩의 `soc.dtsi`에서 `&code_ram`, `&data_ram`의 `reg`. 보드의 `budgets.conf`도 고친다 |
| 코어 수 | 칩의 `soc.dtsi`에서 `/delete-node/ &cpu1;`, 보드의 `KW_BOARD_CONFIG`에 `KW_CFG_NUM_CORES` |
| 같은 IP가 다른 주소, 다른 인터럽트에 있다 | 칩의 `soc.dtsi`에서 그 노드의 `reg`, `interrupts` |
| 없어진 장치 | 칩이면 `/delete-node/`, 보드에서만 안 쓰면 `status = "disabled"` |
| 다른 IP로 바뀐 장치 | 옛 노드를 지우고 새 노드를 적는다. 드라이버는 `compatible`이 고른다 |
| CPU 종류 | 칩의 `cpus` 노드의 `compatible`, 보드의 `KW_CPU_DEFAULT` |
| 레지스터 매크로 | 칩의 `kw_soc.h`: 바탕을 `#include`하고 `#undef`, `#define` |

- **코어를 하나만 쓰는 보드**는 `KW_CFG_NUM_CORES=1 KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_UP`이다. 코어 사이의 락이 빠져 작고 빠르다.
- **개정판**은 `--same-identity`로 만든다. 칩 번호가 같으므로 같은 이미지를 받는다. 결함은 `KW_SOC_ERRATUM_<이름>`으로 적는다. 예는 `soc/kwref_arm_r1`과 `boards/ref_m3_r2`다.
- **파생 칩**은 칩 번호가 새것이다. 번호가 같으면 RAM이 큰 칩의 이미지가 작은 칩에 설치된다.
- 바탕을 고쳤으면 `kw affected <파일>`이 다시 시험할 보드를 알려 준다. 파생이 모두 들어 있다.

예제는 `boards/ref_m3_s`(다른 eMMC 호스트, DMA와 워치독 없음), `boards/ref_m3_b`(칩만 다름), `boards/emu_m3_s`(코어 하나)다.

## 새 보드

칩은 이미 있고 보드가 새것일 때다.

```sh
python3 scripts/kw --root ../acme new board acme_box --soc acme_m3 --cpu cortex-m3
```

1. **콘솔.** `board.dts`에 `stdout-path`를 적고 그 장치를 켠다. 없으면 `kw port check`가 `MISSING board.console`이라고 한다. 칩에 `console.overlay.dts`가 있으면(위의 `acme_m3`가 그렇다) 적합성 이미지와 `kw new app`이 만든 응용만 그 콘솔을 쓴다. 그때는 `SKIP board.console  only in the conformance images`이고, 보드의 다른 이미지에는 콘솔이 없다. 보드에 직접 적거나 이미지의 `DT_OVERLAYS`에 그 파일을 준다.
2. **장치.** 이 보드에 붙은 것만 `status = "okay"`로 켜고, 버스에 달린 부품(플래시, 센서)을 자식 노드로 적는다. 속성은 [devicetree.md](../devicetree.md)에 있다.
3. **부팅 매체.** 업데이트를 쓰면 슬롯의 파티션을 적는다. 자리는 부팅 계약이 정한다. [boot.md](../boot.md)와 [공장에서 준비할 것](../boot.md#공장에서-준비할-것)을 본다.
4. **클럭.** 앞 단계가 남긴 클럭과 다르게 돌리려면 `KW_CFG_BOARD_CLOCK_INIT=1`과 `kw_board_clock_init()`(`kw/board_clock.h`)이다. 바꾸지 않으면 `KW_CFG_CPU_HZ`가 실제 클럭과 같아야 한다. 다르면 [`time.clock`](#실제-보드에서-시험하기)을 재 보아야만 드러난다.
5. **설정.** 새 보드는 코어 하나(`KW_CFG_NUM_CORES=1`, `KW_ATOMIC_UP`)로 시작한다. 수준 2가 끝난 뒤 `board.cmake`에서 두 값을 고친다. 락의 줄을 지우면 `soc.cmake`의 값을 쓰는데, 새 칩은 그것도 `KW_ATOMIC_UP`으로 시작한다([새 칩](#새-칩)의 5).
6. **크기 한도.** `budgets.conf`에는 칩의 한계가 들어 있다. 이미지마다 잰 값보다 4분의 1쯤 큰 줄을 더한다.
7. **실행 명령.** `KW_RUNNER_FLASH`, `KW_RUNNER_DEBUG`, `KW_RUNNER_CONSOLE`을 `board.cmake`에 적으면 `kw flash`, `kw debug`, `kw console`이 된다 ([BUILD.md](../BUILD.md#kw-명령)).

## 새 칩

```sh
mkdir ../xy
python3 scripts/kw --root ../xy new soc xy200 --cpu cortex-m3 --chip-id 0x5802
python3 scripts/kw --root ../xy new board xy200_evb --soc xy200 --cpu cortex-m3
python3 scripts/kw --root ../xy new driver acme_uart --class serial
python3 scripts/kw --root ../xy port check xy200_evb
```

만들어진 파일은 그대로 빌드되지만 숫자는 모두 지어낸 것이고 함수는 비어 있다. 비어 있는 곳마다 `KW_PORT_TODO("<항목>")`이 있고, `kw port check`가 지금 설정에서 필요한 것만 골라 보여 준다. 처음에는 셋이 나온다: 콘솔이 없고(`board.console`), `soc.early_init`이 비어 있고, 디바이스트리의 숫자가 임시다. 다음 순서로 없앤다.

1. **`soc.dtsi`의 숫자.** 메모리, 로더 영역(`kw,loader-ram-size`), 코어, 인터럽트 선의 수(`kw,irq-lines`), 우선순위 비트 수. 데이터 시트에서 옮기고, ROM과 BL1에 적은 것과 같은지 본다. 모두 진짜 값이 되면 `kw,placeholder;`를 지운다. 하나라도 모르면 남겨 둔다.
2. **콘솔.** 칩의 UART 드라이버가 없으면 위의 `new driver`로 뼈대를 만들고 레지스터를 채운다. `soc.dtsi`의 `ranges;` 아래에 장치를 적고, 보드에서 켠다.

   ```dts
   uart0: serial@40010000 {
   	compatible = "kw,acme-uart";
   	reg = <0x40010000 0x1000>;
   	interrupts = <5 2>;
   	status = "disabled";
   };
   ```

   콘솔의 속도는 `current-speed`이고 적지 않으면 115200이다.

   ```dts
   / {
   	aliases { uart0 = &uart0; };
   	chosen { stdout-path = &uart0; };
   };

   &uart0 { status = "okay"; };
   ```

3. **`soc.early_init`.** `main()` 전에 0번 코어가 할 일이다. 할 일이 없으면 빈 함수에서 `KW_PORT_TODO` 줄을 지운다. 지우는 것이 "확인했다"는 뜻이다.
4. **수준 1과 2.** 아래의 [실제 보드에서 시험하기](#실제-보드에서-시험하기).
5. **두 번째 코어.** 락을 먼저 고른다. `soc.cmake`의 `KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_UP`은 코어 하나에서만 맞으므로 칩의 버스가 허락하는 방식으로 바꾸고, 보드의 `board.cmake`에서는 그 옵션을 지운다. 그다음 코어를 `soc.dtsi`의 `cpus`에 적고, 보드의 `KW_CFG_NUM_CORES`를 올린다. 락을 그대로 두면 구성이 멈추고 `kw port check`에는 `MISSING build ... KW_ATOMIC_UP is only correct on one core` 하나만 나온다. 바꾸었으면 이제 필요한 것이 나온다: 코어 번호 읽기(C와 어셈블리), 코어 사이 인터럽트 올리기와 내리기, 필요하면 코어 풀기와 락 IP. 약속은 [CONTRACT.md의 Chip](CONTRACT.md#chip)에 있다. 락을 고르는 기준은 `KW_CFG_ATOMIC_BACKEND`의 설명([OPTIONS.md](../OPTIONS.md))에 있다.
6. **나머지 장치.** 있는 드라이버를 쓰는 장치는 `soc.dtsi`에 노드만 적는다. `dts/bindings/`에 드라이버마다 속성이 있다.

하드웨어의 사실을 추측해서 적지 않는다. `KW_SOC_HAS_*`는 확인한 다음에 정의한다. 모르는 채로 두면 그 기능이 꺼질 뿐이지만, 틀리게 적으면 드물게 깨진다.

## 드라이버

`kw new driver <이름> --class <클래스>`가 여덟 파일을 만든다.

| 파일 | 할 일 |
|---|---|
| `drivers/<클래스>/<이름>.c`, `.h` | 레지스터 정의와 함수의 속을 진짜 장치에 맞춘다 |
| `dts/bindings/<클래스>/<이름>.json` | 이 장치에만 있는 속성을 더한다 |
| `tests/models/<이름>_model.c`, `.h` | 레지스터가 장치처럼 움직이게 한다 |
| `tests/drivers/<클래스>/test_<이름>.c`, `.cmake`, `.overlay.dts` | 테스트. 처음부터 통과하고, 고칠 때마다 다시 돌린다 |

```sh
python3 scripts/kw --root ../xy test -R '^drivers_acme_uart[.]'
```

- 클래스마다 함수 표가 하나이고, 상위 코드는 그 표를 한 번 거쳐 부른다. 드라이버가 채울 함수의 약속은 `include/kw/drivers/`에 있는 그 클래스의 헤더에 있다.
- 장치의 결함이나 버전 차이는 `compatible`이나 속성으로 구별한다. 칩의 이름으로 나누면 `kwcheck.py sources`가 찾는다.
- 규칙, 완전한 예제, DMA와 기다리기, 모듈로 싣는 법은 [드라이버 안내서](../drivers.md)에 있다.
- 드라이버의 머리 주석에 있는 "invented" 문장은 레지스터를 모두 확인한 뒤에 지운다. 남아 있으면 `rule.todo.list`가 `PLACEHOLDER`다.

### 트리 밖에 이미 있는 드라이버를 이 트리에 맞추기

저장 장치를 지키는 검사가 들어오면서 바인딩과 드라이버에 꼭 있어야 하는 것이 늘었다. 바인딩에서 빠진 것은 구성이 멈추고 말해 준다. 소스에서 빠진 SPI, eMMC, DMA의 검사는 이미지를 만들 때 [소스 검사](../drivers.md#소스-검사)가 찾아 빌드를 멈춘다. 소스는 그 디렉터리의 `drivers/` 아래에 있어야 한다. **블록 장치와 표의 마지막 줄은 도구가 찾지 못한다.** 시험으로 지킨다.

| 드라이버 | 바인딩에 | 소스에 |
|---|---|---|
| SPI 컨트롤러 (`"bus": "spi"`) | `{"name": "flash_cs", "type": "flash-cs"}` 하나. 플래시가 달리고 `dmas`가 있으면 `"dma-data"` | 모든 연산에 `KW_SPI_HELD()`와 `KW_SPI_ISSUE()`, `probe()`, `resume()`, `suspend()`에 `KW_SPI_LIFE()` ([설명](../drivers.md#버스-위의-장치)) |
| eMMC 호스트 (클래스 `mmc`) | - | `request`, `set_ios`, `hw_reset`에 `kw_mmc_pass()`, `probe()`와 `resume()`에 `kw_mmc_life()` ([설명](../drivers/mmc.md#다른-호스트-컨트롤러-붙이기)) |
| DMA 컨트롤러 (클래스 `dma`) | - | `start()`의 첫 문장에 `KW_DMA_ISSUE()`, `stop()`과 `left()`의 첫 문장에 `KW_DMA_SLOT()`, `probe()`, `resume()`, `suspend()`, `remove()`에 `KW_DMA_LIFE()` ([설명](../drivers.md#dma에-닫힌-레지스터)) |
| 블록 장치 (클래스 `block`) | - | 쓰기 앞에 `kw_guard_latched()`와 `kw_guard_write()` ([설명](../storage.md#블록-장치-드라이버-만들기)) |
| 전송을 소프트웨어가 이어 가는 DMA 드라이버 | - | 이어 가는 자리마다 `KW_DMA_REISSUE()`. **도구가 찾지 못한다** |

- 플래시, 플래시가 달린 SPI 컨트롤러, eMMC 호스트, 그리고 그 둘 가운데 하나가 있는 보드의 DMA 컨트롤러는 펌웨어에 넣는다. 모듈로 실을 수 없다.
- 바인딩의 배치가 바뀌면 `compatible`의 번호도 바뀐다. 모듈로 만든 드라이버는 모두 다시 빌드한다.

## 새 아키텍처

Cortex-M0, M0+, M3, M4, M7과 RV32는 이미 있다. 그 밖의 CPU일 때만 한다.

```sh
python3 scripts/kw new arch xarch --dry
```

`--dry`를 빼면 `arch/` 아래의 `xarch`에 뼈대 넷이 생기고, 손으로 고칠 곳(CPU 종류의 번호, 툴체인, 링커의 섹션, 명령어 검사, 칩의 틀)이 줄마다 나온다. 아키텍처는 트리 밖에 둘 수 없다.

만들 것은 [CONTRACT.md의 Architecture](CONTRACT.md#architecture)가 전부다. 순서는 표의 `Level`을 따른다. 특히 다음 네 가지는 정확히 지켜야 한다.

1. `kw_arch_irq_save()`와 `kw_arch_irq_restore()`는 겹쳐 쓸 수 있고, 풀 때 미뤄 둔 전환이 다음 명령 전에 일어난다.
2. `kw_arch_pend_switch()`의 요청은 잃지 않는다.
3. 코어 번호는 스택을 쓰기 전에도 읽을 수 있어야 한다.
4. 폴트는 `kw_fault_handle()`까지 와야 한다. 그래야 기록이 남고 스레드 하나만 끝난다.

`arch/riscv/`가 Cortex-M이 아닌 예다. 여러 아키텍처가 함께 쓰는 것은 `arch/common/`에 있다.

## 실제 보드에서 시험하기

1. `kw build <보드> -t port_conf -t port_drv`로 빌드하고 `port_conf`를 올린다. `KW_RUNNER_FLASH`가 있으면 `kw flash <보드> port_conf`다.
2. 콘솔을 파일로 받는다. 속도는 보드의 `current-speed`, 형식은 8N1이다. `$KT,end` 줄까지 받는다.
3. 첫 줄이 나오지 않으면 [막혔을 때](#막혔을-때)를 본다.
4. **`time.clock`을 잰다.** `port_conf`가 `$KT,clock,0`을 내고 10초 뒤에 `$KT,clock,a`를 낸다. 두 줄 사이를 초시계나 시각을 찍는 터미널로 잰다. 10초가 아니면 `KW_CFG_CPU_HZ`가 실제 클럭과 다르다. 5초면 실제 클럭이 적은 값의 두 배, 20초면 절반이다. 칩 안의 시간은 모두 같은 클럭을 세어서 함께 틀리므로, 다른 항목은 이것을 찾지 못한다. 항목은 코드 3으로 건너뛰고 표의 `By hand`에 남는다.
5. `port_drv`도 같게 한다. 칩이 한 번 리셋되므로 앞 항목들이 두 번 나오는 것이 정상이다. 한 로그에 같은 항목이 여러 번 있으면 가장 나쁜 결과를 센다. 고친 뒤에는 로그를 새 파일로 받는다.

항목 가운데 보드가 도와주어야 하는 것이 있다. 그 클래스의 장치가 보드에 있는데 파일이나 이름이 없으면 코드 4(`no fixture`)로 건너뛰고 그 수준에 이르지 못한다.

| 파일 | 내용 |
|---|---|
| 보드의 `port_fixture.dtsi` | 아무 장치도 쓰지 않는 인터럽트 선 둘. A가 B보다 급해야 한다. 예: `boards/emu_m3/port_fixture.dtsi` |
| 보드의 `port_fixture.h` | TX와 RX를 이은 UART, 응답하는 I2C 장치, 지워도 되는 파티션 등. 이름은 `tests/port/drv/port_fix.h`에 있다 |

**`PORT_FIX_SCRATCH_INDEX`의 파티션은 지워진다.** 쓰는 데이터가 없는 곳이어야 한다.

장치는 있지만 시험할 방법이 보드에 정말 없으면 `port_fixture.h`에 `#define PORT_FIX_ABSENT_SERIAL 1`처럼 클래스를 적고 까닭을 주석으로 남긴다. 그 클래스의 항목은 코드 2로 건너뛰고 수준을 막지 않는다. 그 드라이버는 시험되지 않은 것이다. 예: `boards/emu_m3/port_fixture.h`(하나뿐인 직렬 장치가 콘솔이다).

| 건너뛴 코드 | 뜻 | 수준 |
|---|---|---|
| 1 | 옵션이 꺼져 있다 | 그 항목이 필요 없는 보드면 인정 |
| 2 | 그런 하드웨어가 없다 | 인정 |
| 3 | 사람이 있어야 한다 | 인정. 손으로 확인한다. 표의 `By hand`에 나온다 |
| 4 | 위의 파일이 무엇을 쓸지 말하지 않는다 | 그런 장치가 없는 보드면 인정 |

## 증거 남기기

수준은 말이 아니라 파일로 남긴다. 보드가 있는 곳(이 트리나 `--root`의 디렉터리)의 `doc/porting/evidence/<보드>/`에 셋을 둔다.

| 파일 | 나온 곳 |
|---|---|
| `port-check.json` | `kw port check`가 빌드 트리에 쓴 것 |
| `port_conf.log`, `port_drv.log` | 콘솔에 나온 그대로 |

이 트리의 보드면 `kw port report`가 [STATUS.md](STATUS.md)를 다시 쓴다. 로그의 줄마다 검사값이 있어서 상한 줄은 세지 않고, 이미지의 신원이 `$KV` 줄에 들어 있어서 다른 보드의 로그는 받지 않는다. 그 줄이 없는 로그와 여러 이미지의 줄이 섞인 로그도 받지 않는다. 약속에 없는 항목이 있으면 그 수준에서 멈춘다.

`port-check.json`이 임시 값을 하나라도 말하면 표의 `Hardware`에 `placeholder hardware`라고 적힌다. 그 보드의 수준은 실제 칩에 대해 아무것도 증명하지 않는다.

## 막혔을 때

| 증상 | 볼 것 |
|---|---|
| `kw: error: ... is not a directory` | `--root`의 디렉터리는 먼저 만들어야 한다 |
| `there is no board` | `--root`를 빠뜨렸거나 명령 이름 뒤에 적었다 |
| `MISSING rule.derive.budget` | 파생 칩의 RAM이 작다. 보드의 `budgets.conf`에 `image:*` 줄을 적는다 |
| 구성이 모르는 `KW_` 변수라고 멈춘다 | 철자. 바탕의 값으로 조용히 빌드되지 않게 막은 것이다 |
| 콘솔에 아무것도 없다 | `kw show board <보드>`에서 콘솔 장치와 `KW_CFG_CPU_HZ`. 클럭이 틀리면 글자가 깨지거나 없다. 디버거로 `main()`에 오는지 본다. 오지 않으면 벡터 표, 스택, 시작 주소다 |
| `boot.info`가 실패한다 | 로더가 공유 블록을 쓰지 않았거나 데이터 RAM의 시작이 다르다 |
| `chain.info`가 실패한다 | 칩 번호. 시뮬레이터에서는 `--chip-id` |
| `$KT,clock` 두 줄의 사이가 10초가 아니다 | `KW_CFG_CPU_HZ`가 실제 클럭과 다르다 |
| `tick.rate`, `time.busy_wait`가 실패한다 | 틱과 CPU가 다른 클럭을 센다(`kw_soc_clock_*`). 하나의 비율이 틀렸다: 그 타이머의 클럭이나 `KW_CFG_CPU_HZ` |
| `irq.*`가 코드 4로 건너뛰어진다 | `port_fixture.dtsi`가 없다 |
| `smp.online`은 통과하고 `smp.run`부터 모두 실패한다 | 두 번째 코어가 돌지만 스레드를 받지 못한다: `kw_soc_ipi_send()`, `kw_soc_ipi_ack()`, 그 인터럽트의 번호와 우선순위 |
| `smp.online`이 실패한다 | 두 번째 코어를 풀지 못했다: `kw_soc_core_release()`, 코어 번호 읽기 |
| `smp.atomic`, `smp.lockstep`이 실패한다 | 락의 방식이 칩에 맞지 않는다: `KW_CFG_ATOMIC_BACKEND` |
| 로그가 거절된다(`its image is for chip ...`) | 다른 보드로 빌드한 이미지의 로그다 |

빌드 오류는 [BUILD.md의 자주 보는 오류](../BUILD.md#자주-보는-오류), 디바이스트리의 메시지는 [devicetree.md의 메시지](../devicetree.md#메시지)에 있다. 돌아가는 장치의 문제는 [RUNBOOK.md](../ops/RUNBOOK.md)로 간다.
