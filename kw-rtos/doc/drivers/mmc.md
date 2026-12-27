# eMMC

보드에 eMMC를 붙이고, 프로그램에서 읽고 쓰고, 파일 시스템을 올리고, 전원을 안전하게 끄는 방법을 다룬다. 호스트 컨트롤러는 Synopsys의 두 가지를 지원한다: DesignWare Mobile Storage Host(아래에서 DW MSHC)와 DWC_mshc(SDHCI 레지스터). 함수 하나하나의 계약(인자, 결과, 부를 수 있는 곳)은 `include/kw/emmc.h`에 있다.

- [프로그램에서 쓰기](#프로그램에서-쓰기)
- [보드에 적기](#보드에-적기)
- [파티션과 파일 시스템](#파티션과-파일-시스템)
- [옵션](#옵션)
- [오류와 복구](#오류와-복구)
- [범위를 지키는 장치](#범위를-지키는-장치)
- [명령을 보내는 길은 하나다](#명령을-보내는-길은-하나다)
- [절전, 리셋, 전원 끄기](#절전-리셋-전원-끄기)
- [내용 지우기](#내용-지우기)
- [내부 DMA](#내부-dma)
- [크기, 스택, 시간](#크기-스택-시간)
- [파생 칩과 보드](#파생-칩과-보드)
- [다른 호스트 컨트롤러 붙이기](#다른-호스트-컨트롤러-붙이기)
- [처음 켤 때 막히면](#처음-켤-때-막히면)
- [무엇을 확인했고 무엇을 확인하지 못했나](#무엇을-확인했고-무엇을-확인하지-못했나)

## 프로그램에서 쓰기

```c
#include "devicetree_generated.h"
#include <kw/emmc.h>

int demo(void)
{
    const struct kw_device *dev = KW_DT_ALIAS_MMC0;         /* 모듈에서는 kw_dev_find("mmc0") */
    static uint8_t buf[4 * 512];
    struct kw_emmc_info info;
    int r = kw_emmc_get_info(dev, &info);                   /* 크기, 클록, 버스 폭 */

    if (r == KW_OK)
        r = kw_emmc_read(dev, KW_EMMC_AREA_USER, 100, buf, 4);      /* 블록 100부터 네 개 */
    if (r == KW_OK)
        r = kw_emmc_write(dev, KW_EMMC_AREA_USER, 200, buf, 4);
    return r;
}
```

- 단위는 512바이트 블록이다. 버퍼는 어느 주소에 있어도 된다.
- 영역은 셋이다: 사용자 영역(`KW_EMMC_AREA_USER`)과 부트 영역 둘(`_BOOT1`, `_BOOT2`). 부트 영역의 크기는 `info.boot_blocks`이고, 0이면 그 장치에 없다. 부트 영역은 쓰기가 닫혀 있다: `kw_guard_open()`으로 열기 전에는 `KW_EPERM`이다 ([설명](../storage.md#쓰기가-닫혀-있는-자리)).
- `kw_emmc_write()`가 `KW_OK`를 주면 데이터는 매체에 있다. 장치의 쓰기 캐시를 켰다면(`KW_CFG_EMMC_CACHE`) `kw_emmc_sync()`가 `KW_OK`를 준 뒤에 그렇다.
- 스케줄러가 도는 스레드에서만 부른다. 인터럽트 처리기나 인터럽트를 막은 곳에서는 `KW_EISR`이고, 장치에는 아무 명령도 가지 않는다.
- 여러 스레드가 함께 불러도 된다. 한 호출이 끝난 뒤에 다음 호출이 시작된다.
- 호출 하나가 몇 초 걸릴 수 있다. 기다리는 동안 다른 스레드가 돈다.
- **호출 안에 있는 스레드를 `kw_thread_abort()`로 끝내지 않는다.** 호스트의 잠금이 풀리지 않아 그 뒤의 eMMC 호출이 모두 돌아오지 않고, DW MSHC에서는 끝난 스레드의 스택을 다시 쓰면 처리기가 끝나지 않을 수 있다. 잘못된 주소로 명령이 나가지는 않는다. 스레드에 끝내라고 알리고 스스로 돌아오게 한다. 밖에서 끝내야 하면 쉘의 `kill`을 쓴다: 뮤텍스를 쥔 스레드는 `KW_EBUSY`로 거절하므로 조금 뒤에 다시 한다. 모듈 적재기의 `kw_thread_scan_range()`는 스레드가 뮤텍스를 모두 놓은 뒤에 끝낸다. `KW_CFG_MODULES=0`인 여러 코어의 이미지에서는 `kill`도 그 순간에 다른 코어에서 잠금을 잡는 스레드를 놓칠 수 있다.

블록 하나를 정전에도 안전하게 바꾸려면 `KW_CFG_EMMC_RELIABLE=1`로 둔다. 그러면 블록 하나짜리 쓰기는 옛 내용이나 새 내용 가운데 하나로 남는다. 여러 블록에는 `kw_emmc_write_reliable()`을 쓴다. 이때도 보장은 블록마다 따로다.

모듈에서 쓰려면 이미지에 내보내기 묶음 `mmc`를 싣는다. 호스트 드라이버는 모듈로 만들 수 없다: eMMC로 가는 명령의 마지막 검사가 펌웨어 안에 있어야 한다 ([명령을 보내는 길](#명령을-보내는-길은-하나다)).

## 보드에 적기

칩의 `soc.dtsi`에 컨트롤러가 있고, 보드는 그것을 켜고 배선을 적는다. 한 보드에서 두 컨트롤러를 함께 켜면 생성기가 거절한다. `board.cmake`에는 `KW_CFG_EMMC=1`을 적는다. 잊으면 빌드가 그렇게 말한다.

DW MSHC:

```dts
/* soc.dtsi */
emmc_dw: mmc@40005000 {
	compatible = "snps,dw-mshc";
	reg = <0x40005000 0x1000>;
	interrupts = <5 2>;
	clocks = <&clkc KWREF_CLK_MMC_BIU>, <&clkc KWREF_CLK_MMC_CIU>;
	clock-names = "biu", "ciu";		/* 레지스터 쪽, 카드 쪽 */
	fifo-depth = <128>;			/* FIFO의 32비트 워드 수 */
	#address-cells = <1>;
	#size-cells = <0>;
	status = "disabled";
};

/* board.dts */
/ { aliases { mmc0 = &emmc_dw; }; };

&emmc_dw {
	status = "okay";
	bus-width = <8>;
	max-frequency = <52000000>;
	cap-mmc-highspeed;
	non-removable;
};
```

DWC_mshc는 `compatible = "snps,dwcmshc-sdhci"`이고 클록 이름이 `"bus"`(없어도 된다)와 `"core"`(분주기의 입력, 꼭 필요하다)다.

| 속성 | 두 드라이버 모두 |
|------|-----|
| `bus-width` | 이어진 데이터 선의 수: 1(기본), 4, 8 |
| `max-frequency` | 카드 클록의 한도. 기본 26 MHz, 최대 52 MHz. 실제 클록은 이보다 빨라지지 않는다 |
| `cap-mmc-highspeed` | 고속 타이밍을 써도 되는 배선이다 |
| `cap-mmc-hw-reset` | RST_n이 컨트롤러에 이어져 있다. 장치는 EXT_CSD[162]가 1일 때만 이 핀을 따른다 |
| `kw,internal-dma` | 컨트롤러 안의 DMA가 있고 써도 된다. [내부 DMA](#내부-dma) |

| 속성 | DW MSHC만 |
|------|-----|
| `fifo-depth` | FIFO의 워드 수. 꼭 적는다. 레지스터에서 읽을 수 있는 값은 믿을 수 없다 |
| `data-addr` | FIFO 창의 위치 0x100 또는 0x200. 없으면 버전 번호로 정한다 |

| 속성 | DWC_mshc만 |
|------|-----|
| `kw,vendor-base` | 벤더 레지스터의 위치. 없으면 레지스터 0xE8의 포인터를 읽는다 |
| `kw,card-is-emmc` | 벤더 레지스터에 "이 카드는 eMMC"를 적는다 |
| `kw,force-card-detect` | 카드 감지 핀이 묶여 있지 않다. 이때 이 속성이 없으면 컨트롤러는 명령을 하나도 끝내지 못한다 |
| `kw,power-control` | 전원 레지스터(0x29)에 쓸 값. 기본 0x0F |
| `kw,clock-pll-enable` | 카드 클록 전에 PLL Enable 비트를 켜야 한다 |
| `kw,clock-via-provider` | IP의 분주기 대신 칩의 클록 컨트롤러가 나눈다 |

장치 쪽은 적지 않는다. 용량, 타이밍, 전력 등급은 시작할 때 장치에서 읽고, 보드와 장치가 함께 할 수 있는 가장 빠른 방식을 고른다. 고른 결과는 `kw_emmc_get_info()`가 알려 준다. 마지막에는 EXT_CSD를 한 번 더 읽어 비교하므로, 끊어진 데이터 선은 시작할 때 `KW_EIO`로 드러난다. 더 좁은 폭으로 조용히 내려가지는 않는다.

## 파티션과 파일 시스템

파티션은 호스트 노드 아래의 `card@0`에 적는다. 노드 이름이 영역을 고른다: `partitions`는 사용자 영역, `partitions-boot1`과 `partitions-boot2`는 부트 영역이다. 형식은 [devicetree.md](../devicetree.md)에, 파티션을 쓰는 함수는 [storage.md](../storage.md)에 있다.

파일 시스템에는 `KW_CFG_FS_CACHE=512`가 필요하다. 더 작으면 `kw_fs_mount()`가 `KW_EINVAL`을 준다. 파일을 쓰는 스레드의 스택에는 littlefs의 몫에 640바이트를 더한다.

`samples/emmc_fs`가 전체 예다. 파티션 `fs`를 마운트하고, 켜진 횟수를 파일에 세고, 1초마다 기록을 한 줄 더한다. 두 컨트롤러의 보드(`ref_m3`, `ref_m3_s`)에서 같은 소스가 그대로 빌드된다.

```sh
cmake --preset ref_m3-make
cmake --build build/ref_m3-make --target emmc_fs
```

예제는 아무것도 지우지 않는다. 마운트하지 못하면 콘솔에 까닭을 알리고 끝낸다. **빈 매체**에 처음 쓸 때만 `-DKW_SAMPLE_EMMC_FS_FORMAT=ON`으로 한 번 빌드한다. 이 펌웨어는 마운트할 수 없는 파티션 `fs`를 포맷하므로, 그 안에 다른 자료가 있었다면 모두 사라진다. 포맷한 뒤에는 `OFF`(기본값)로 되돌린다.

```sh
cmake --preset ref_m3-make -DKW_SAMPLE_EMMC_FS_FORMAT=ON
```

## 옵션

| 옵션 | 기본 | 켜면 |
|---|---|---|
| `KW_CFG_EMMC` | 0 | eMMC 서브시스템. eMMC가 있는 보드는 1 |
| `KW_CFG_EMMC_RETRIES` | 2 | 실패한 조각을 다시 해 보는 횟수. 그 뒤에 장치를 처음부터 다시 시작시켜 한 번 더 한다 |
| `KW_CFG_MMC_DMA` | 0 | 컨트롤러 안의 DMA. 노드에 `kw,internal-dma`도 있어야 한다 |
| `KW_CFG_EMMC_CACHE` | 0 | 장치의 쓰기 캐시. 빨라지지만 `kw_emmc_sync()` 전의 데이터는 정전에 사라질 수 있다 |
| `KW_CFG_EMMC_ERASE` | 0 | `kw_emmc_erase()` |
| `KW_CFG_EMMC_RELIABLE` | `KW_CFG_UPDATE`와 같음 | 블록 하나짜리 쓰기를 정전에 안전하게, `kw_emmc_write_reliable()` |
| `KW_CFG_EMMC_BOOT_WP` | 0 | 부트 영역 둘을 장치가 스스로 쓰기 보호하게 한다. 전원이 꺼지거나 RST_n이 올 때까지다. 부트 슬롯이 부트 영역에 있는 보드에서는 업데이트를 할 수 없게 되므로 빌드가 거절한다 |
| `KW_CFG_EMMC_SLEEP` | 0 | 절전할 때 장치를 재운다 (CMD5) |
| `KW_CFG_EMMC_POWER_OFF_NOTIFY` | 0 | 전원이 꺼진다고 장치에 미리 알린다 |

캐시와 전원 알림에는 `KW_CFG_STORAGE=1`이 필요하다. 리셋하기 전에 장치를 정리하는 `kw_storage_sync_all()`이 거기 있기 때문이다.

## 오류와 복구

한 번의 오류는 부른 쪽에 보이지 않는다. 드라이버가 CRC 오류나 응답 없음을 알리면 서브시스템이 장치를 전송 대기 상태로 되돌리고 그 조각을 다시 보낸다. `KW_CFG_EMMC_RETRIES`번 더 해도 안 되면 장치를 CMD0부터 다시 시작시키고 마지막으로 한 번 더 한다.

| 결과 | 뜻 |
|---|---|
| `KW_EINVAL` | 범위가 영역을 벗어난다, 영역이 없다, 버퍼가 `NULL`이다 |
| `KW_ENODEV` | 장치가 없다, 절전 중이다, `kw_emmc_quiesce()` 뒤다 |
| `KW_EPERM` | 장치가 쓰기 보호를 알렸다, 또는 부트 영역이나 부트 슬롯처럼 닫힌 자리에 쓰려 했다. 뒤의 경우 장치에는 아무것도 가지 않는다 |
| `KW_EGUARD` | 명령 바로 앞의 마지막 검사가 막았다, 또는 그런 일이 있은 뒤의 쓰기다. [범위를 지키는 장치](#범위를-지키는-장치) |
| `KW_EIO`, `KW_ETIMEOUT` | 위의 순서를 다 해도 실패했다 |
| `KW_ENODEV` 다음에 `KW_EIO`가 이어진다 | 컨트롤러의 내부 DMA가 멈췄다고 확인해 주지 않았다. [내부 DMA](#내부-dma) |
| `KW_EISR` | 기다릴 수 없는 곳에서 불렀다 |

다시 시작시키기가 두 번 이어서 실패하면 그 뒤의 호출은 바로 `KW_EIO`다. `kw_emmc_restart()`나 절전 뒤의 재개가 다시 살린다.

시작할 때 장치가 전혀 답하지 않으면 "달려 있지 않음"이다. 장치 상태는 `KW_DEV_FAILED`, 이유는 `KW_ENODEV`이고, `kw_dev_init()`은 이것을 실패로 세지 않는다. 컨트롤러가 명령을 끝내지 못하면 `KW_ETIMEOUT`이고 실패로 센다.

## 범위를 지키는 장치

영역 밖의 블록은 장치에 가지 않는다. 서로 다른 자리에서 서로 다른 사본의 크기로 여러 번 확인한다([storage.md](../storage.md)).

| 언제 | 무엇을 | 아니면 |
|---|---|---|
| 연결 | 사용자 영역의 크기를 두 레지스터(EXT_CSD의 SEC_COUNT, CSD의 C_SIZE)로 견준다 | 장치는 쓴다. `info.size_doubt`가 1이고, 바이트 주소의 장치는 둘 가운데 작은 크기로 쓴다 |
| 연결 | EXT_CSD를 두 번 읽어 크기와 부트 영역이 같은지 본다. 입구의 한도는 첫 번째, 출구의 한도는 두 번째 것으로 만든다 | 다시 연결해 보고, 끝내 다르면 `KW_EIO` |
| 호출의 입구 | 블록과 수가 영역 안인지, 버퍼가 주소 공간의 끝을 넘지 않는지, 읽을 버퍼가 실행 중인 펌웨어의 자리가 아닌지 | `KW_EINVAL` |
| 명령 바로 앞 | 봉해 둔 한도 안인지, 지금 골라져 있는 영역이 부른 쪽의 영역인지, 한 번에 보낼 수 있는 수인지, 바이트 주소가 32비트에 들어가는지, 섹터 주소인지 바이트 주소인지를 두 벌로 적은 값이 서로 맞는지. 읽기, 쓰기, 지우기 모두 | `KW_EGUARD`, 아무것도 보내지 않는다 |
| 명령이 나가는 문 | 위의 검사를 모르는 다른 코드가 나갈 명령 그대로를 다시 본다. [다음 절](#명령을-보내는-길은-하나다) | `KW_EGUARD`나 `KW_EPERM`, 그 명령은 보내지 않는다 |
| 내부 DMA를 시작하기 앞 | 호스트 드라이버가 만든 서술자가 매핑한 버퍼를 빈틈없이, 꼭 그 길이만큼 덮는지, 표에 들어가는지 | `KW_EGUARD`, 아무것도 보내지 않는다 (`KW_GUARD_SITE_MMC_HOST`) |
| 장치 | 두 검사가 받아들인 주소를 장치가 거절했다: 알고 있던 크기가 틀렸다 | `KW_EINVAL`, 그리고 `KW_GUARD_SITE_EMMC_CARD`로 기록한다 |

명령 바로 앞부터 아래의 줄 가운데 하나가 `KW_EGUARD`나 기록으로 끝나면 리셋할 때까지 모든 저장 장치의 쓰기가 `KW_EGUARD`다(`KW_CFG_STORAGE_GUARD_LATCH`). 읽기와 `kw_emmc_sync()`는 계속된다. 잠금을 기다린 뒤에, 그리고 긴 쓰기와 지우기의 조각 사이에도 다시 묻는다. 그 사이에 걸린 것이 있으면 `KW_EGUARD`, 자리가 닫혔으면 `KW_EPERM`으로 끝난다.

크기가 서로 맞지 않는다고 장치를 거절하지는 않는다. 표준은 2 GiB가 넘는 장치만 섹터 주소를 쓰고 SEC_COUNT에 크기를 적는다고 하지만, 2 GiB보다 작으면서 그렇게 하는 장치도 있다. `size_doubt`는 새 장치를 보드에 올릴 때 한 번 확인할 값이다.

파티션은 이 함수들을 제한하지 않는다. 파티션이 덮지 않는 블록도 `kw_emmc_read()`, `kw_emmc_write()`, `kw_emmc_erase()`로 읽고 쓰고 지운다.

## 명령을 보내는 길은 하나다

eMMC에 명령을 보내는 것은 `subsys/emmc`뿐이다. 프로그램, 이미지에 든 다른 코드, 모듈이 직접 만든 명령은 거절된다. 쓰기와 지우기만이 아니라 부트 설정, 파티션 선택, 쓰기 보호, 전원과 리셋도 그렇다. 상태가 궁금하면 `kw_emmc_get_status()`(CMD13), 레지스터는 `kw_emmc_get_ext_csd()`(CMD8), 크기와 CID는 `kw_emmc_get_info()`를 쓴다. 이 함수들은 쓰기가 멈춘 뒤에도 된다.

서로를 모르는 세 층이 지킨다.

| 층 | 보는 것 | 거절하면 |
|---|---|---|
| 빌드 | 명령을 보내는 함수는 `kw/drivers/mmc.h`에 없고 `drivers/mmc/mmc_owner.h`에 있다. 모듈에 내보내지 않고, `scripts/kwlint.py`가 이미지의 모든 오브젝트를 본다. 손으로 적은 선언도 여기서 걸린다. 호스트 드라이버가 아래의 마지막 검사를 묻는지는 [소스 검사](../drivers.md#소스-검사)가 본다 | 빌드가 멈춘다. 모듈은 올라가지 않는다(`KW_ENOSYM`) |
| 문: `kw_mmc_owner_request()` | 호스트의 잠금을 가진 스레드인지. 이 시스템이 쓰는 명령과 인자의 표에 있는지. 지금까지 나간 명령으로 스스로 기억한 영역과 블록 수에 맞는지, 봉해 둔 크기 안인지. 쓰기와 지우기는 그 자리가 열려 있는지 | 잠금이 없거나 자리가 닫혔으면 `KW_EPERM`, 나머지는 `KW_EGUARD`와 기록(`KW_GUARD_SITE_MMC_CMD`) |
| 호스트 드라이버: `kw_mmc_pass()`, `kw_mmc_life()` | 이 호출이 그 문을 지나온 바로 그 스레드의 것인지. 통과는 한 번만 쓸 수 있다. 시작과 멈춤은 드라이버 코어가 부른 것인지. 레지스터를 건드리기 앞에서 본다 | `KW_EGUARD`와 기록(`KW_GUARD_SITE_MMC_PASS`) |

- `dev->api`에서 `request`를 꺼내 부르면 셋째 층에서 막힌다. `dev->drv`의 `probe`, `remove`, `suspend`, `resume`도 같다: 쓰고 있는 컨트롤러를 리셋하고 장치의 캐시에 있던 데이터를 잃게 할 함수다. 절전은 `kw_pm_suspend()`로 한다. 실수로 불렀더라도 `KW_EGUARD`이므로 리셋할 때까지 모든 저장 장치의 쓰기가 멈춘다. 읽기는 계속된다.
- 표에 없는 명령은 서브시스템이 보내도 나가지 않는다: RPMB와 범용 파티션, 부트 소스, 한 번만 쓸 수 있는 EXT_CSD 바이트, sanitize와 보안 지우기, CMD27~29와 42, 제조사 명령. 그래서 이런 설정은 이 펌웨어로 바꿀 수 없다. 생산 도구의 일이다.
- DMA 채널로 호스트의 레지스터에 쓰는 것도 막힌다. `kw_dma_start()`가 `KW_EGUARD`로 거절하고, DMA 드라이버의 함수표(`dev->api`)에서 `start`를 꺼내 불러도, `stop`을 없는 채널 번호로 불러도 드라이버가 거절한다. 꺼 둔 다른 eMMC 컨트롤러의 레지스터도 같다: 같은 칩에 이어져 있을 수 있다 ([설명](../drivers.md#dma에-닫힌-레지스터)).
- **소프트웨어가 막지 못하는 것**: 이미지에 든 코드나 올린 모듈이 컨트롤러(또는 꺼 둔 다른 컨트롤러)의 레지스터에 직접 쓰거나, DMA 컨트롤러의 레지스터나 그 하드웨어가 스스로 읽는 목록을 직접 고치거나, 핀의 기능을 바꾸거나, RST_n이나 전원을 다른 장치로 끊거나, 이 검사의 코드와 변수를 일부러 고치는 것. 그 앞에 남는 것은 장치 자신의 보호다(`KW_CFG_EMMC_BOOT_WP`).

## 절전, 리셋, 전원 끄기

- `kw_pm_suspend()`는 진행 중인 호출을 기다리고, 캐시를 비우고, 카드 클록과 컨트롤러의 클록을 끈다. 캐시를 비우지 못하면 절전을 거절하고 장치는 계속 쓸 수 있다. `kw_pm_resume()`은 장치를 처음부터 다시 시작시키므로 그동안 장치의 전원이 꺼졌어도 된다.
- 리셋하거나 전원을 끄기 전에 `kw_storage_sync_all()`을 부른다. `kw_boot_reset()`은 스스로 부른다. 그 뒤의 eMMC 호출은 `KW_ENODEV`다. 리셋을 취소했다면 `kw_emmc_restart()`로 다시 쓴다.
- 캐시를 켠 이미지에서 장치를 다시 시작시키다가 이미 받아들인 데이터를 잃으면, 다음 `kw_emmc_sync()`(또는 절전, `kw_emmc_quiesce()`)가 `KW_EIO`로 한 번 알린다. 그 손실 뒤에 쓴 데이터는 이때도 매체에 저장된다.
- 장치는 캐시를 비우다 생긴 오류를 한 번만, 블록을 말하지 않고 알린다. 그래서 `kw_emmc_sync()`는 그런 오류 뒤에 스스로 다시 해 보지 않고 오류를 돌려준다. 그때는 지난번 `KW_OK` 뒤에 쓴 데이터를 다시 써야 한다. 바로 이어서 부른 `kw_emmc_sync()`가 `KW_OK`를 주어도 그 데이터가 저장되었다는 뜻이 아니다.

이 펌웨어는 장치에 남는 설정을 하나도 바꾸지 않는다. 부트 영역을 고를 때도 PARTITION_CONFIG의 휘발성 비트만 하나씩 켜고 끈다. 부트 소스, 쓰기 보호, RST_n 기능 같은 한 번만 쓸 수 있는 설정은 생산 도구의 일이다.

## 내용 지우기

eMMC는 쓰기 전에 지울 필요가 없다. `kw_emmc_erase()`(`KW_CFG_EMMC_ERASE=1`)는 블록에 쓸모 있는 데이터가 없다고 장치에 알려서 이후의 쓰기를 빠르게 하는 함수다.

| 방식 | 그 뒤에 읽으면 | 필요한 장치 |
|---|---|---|
| `KW_EMMC_ERASE_TRIM` | 0x00 또는 0xFF (장치마다 정해져 있다) | SEC_FEATURE_SUPPORT의 비트 4 (`info.flags`의 `KW_EMMC_F_TRIM`) |
| `KW_EMMC_ERASE_DISCARD` | 옛 데이터일 수도, 지운 값일 수도 있다 | eMMC 4.5 이상 (`KW_EMMC_F_DISCARD`) |

장치에 없는 방식이면 `KW_ENOTSUP`이다. 512 KiB씩 나누어 보내고, 조각 하나의 시간 한도는 장치가 말한 값(TRIM_MULT)에서 계산한다. 오류가 나면 다시 해 보지 않고 거기서 멈춘다. 그때는 범위의 앞부분만 지워졌을 수 있다. 쓰기 보호된 블록을 만나면 `KW_EPERM`이다.

어느 방식도 비밀을 없애는 수단이 아니다. 장치 안의 옛 사본은 남을 수 있다.

## 내부 DMA

`KW_CFG_MMC_DMA=1`이고 노드에 `kw,internal-dma`가 있으면 컨트롤러가 메모리를 직접 읽고 쓴다. 칩 전체의 DMA 컨트롤러는 쓰지 않는다. 버퍼가 4바이트 경계(데이터 캐시가 있는 CPU에서는 캐시 줄의 경계)에 맞지 않으면 그 요청만 인터럽트 처리기가 옮긴다. 결과는 같고 CPU를 더 쓸 뿐이다. 실제로 쓰이는지는 로그 대신 `struct kw_mmc_host`의 `caps`에 있는 `KW_MMC_CAP_DMA`로 본다. 컨트롤러에 그 DMA가 없으면 이 비트가 꺼진 채 처리기가 옮긴다.

DW MSHC는 DMA를 쓸 때 요청 하나가 64블록까지이고 다른 경우는 256블록까지다. 나누는 일은 서브시스템이 한다.

**멈춤을 확인해 주지 않는 컨트롤러.** 오류가 난 요청 뒤에 드라이버는 DMA를 끄고 컨트롤러를 리셋한 다음, 리셋이 끝났고 컨트롤러가 아직 답하는지 확인한다. 확인되면 버퍼가 돌아가고 평소처럼 다시 해 본다. 확인되지 않으면 그 컨트롤러는 시스템을 리셋할 때까지 쓰지 않는다. 버스 클록을 끄고 다시 켜지 않으므로 버퍼에 늦게 쓰는 일도 없다.

| 부르는 것 | 결과 |
|---|---|
| 그 일을 만난 `kw_emmc_*()`, `kw_part_*()` | `KW_ENODEV`. 버퍼는 부른 쪽의 것이고 읽던 내용은 정해지지 않는다 |
| 그 뒤의 호출 | `KW_EIO`, 절전 뒤에 재개한 다음에는 `KW_ENODEV` |
| `kw_pm_suspend()`, `kw_pm_resume()` | 절전은 된다. 재개에서 이 장치만 `KW_EIO`로 실패한다 |
| 드라이버를 다시 올리기 | `KW_EIO` (`KW_ENODEV`가 아니다: 없는 것이 아니라 고장이다) |

`struct kw_mmc_host`의 `stuck`이 이 상태를 보여 준다. 이것을 끝내는 것은 시스템 리셋뿐이다.

이 울타리는 노드의 버스 클록(`clocks`의 첫 항목)이 이 호스트만의 게이트일 때만 성립한다. `soc.dtsi`에서 `kw,internal-dma`가 있는 노드의 첫 클록은 켜져 있는 다른 노드가 쓰지 않는 게이트를 가리켜야 한다. 칩에 그런 게이트가 없으면 `fixed-clock`으로 적는다. 그때 읽기 도중에 멈춤이 확인되지 않으면 돌아갈 버퍼를 지킬 방법이 없으므로 드라이버가 `kw_fatal_hook(7)`을 부른다. 기본 동작은 시스템을 멈추거나 리셋한다. 돌아오는 훅을 만들었다면 버퍼는 매핑된 채로 남고 결과는 위와 같다. 쓰기는 메모리를 바꾸지 않으므로 이 훅을 부르지 않는다.

## 크기, 스택, 시간

서브시스템, 클래스, 두 드라이버의 바이트는 빌드가 만드는 표 [generated/drivers.md](../generated/drivers.md)에 있다. 아래는 옵션 하나를 켤 때 더 드는 코드와 상수의 바이트다(GCC 13.3, `-Os`, 코어 하나).

| 옵션 | Cortex-M0 | Cortex-M3 |
|---|---:|---:|
| `KW_CFG_MMC_DMA`: DW MSHC / DWC_mshc | 724 / 582 | 696 / 562 |
| `KW_CFG_EMMC_CACHE` | 414 | 398 |
| `KW_CFG_EMMC_ERASE` | 412 | 380 |
| `KW_CFG_EMMC_RELIABLE`, `kw_emmc_write_reliable()`까지 | 132 | 134 |
| `KW_CFG_EMMC_BOOT_WP` | 90 | 88 |
| `KW_CFG_EMMC_SLEEP` | 52 | 54 |
| `KW_CFG_EMMC_POWER_OFF_NOTIFY` | 118 | 108 |

데이터 RAM은 호스트마다 약 140바이트이고 DMA를 켜면 DW MSHC는 136바이트, DWC_mshc는 40바이트가 더 든다.

스택은 두 코어의 Cortex-M0(소프트웨어 잠금)에서 시뮬레이터로 잰 최댓값이고(GCC 10.3에서 15.3까지 여섯 버전 가운데 가장 큰 값), 괄호 안은 시험이 지키는 한도다. 코어가 하나이거나 Cortex-M3이면 더 적다.

| 부르는 것 | 바이트 |
|---|---:|
| `kw_dev_init(1)`, `kw_pm_resume()`에서 장치를 시작시킬 때 | 928 (950) |
| `kw_emmc_read()`, `kw_emmc_write()` | 492 (510) |
| 같은 호출이 장치를 다시 시작시킬 때 | 604 (640) |
| 인터럽트 처리기 (처리기 스택) | 168 (176) |

시간 한도: 카드가 바쁜 상태를 기다리는 시간은 최대 60초(지우기는 장치가 말한 만큼)이고, 그 뒤에는 `KW_ETIMEOUT`으로 끝난다. 장치가 달려 있지 않은 것은 약 50 ms 만에 안다.

## 파생 칩과 보드

드라이버의 C 파일은 칩이나 보드의 이름을 묻지 않는다. 달라지는 것은 모두 노드에 있으므로 파생 보드는 차이만 적는다.

- **다른 컨트롤러**: 원래 노드를 `status = "disabled"`로 끄고 다른 노드를 켠 뒤, 별명 `mmc0`을 옮긴다. `boards/ref_m3_s`가 그 예다. 파티션은 `boards/ref_m3/emmc_partitions.dtsi`를 함께 쓴다.
- **다른 주소나 인터럽트**: 파생 칩의 `soc.dtsi`에서 노드를 바꾼다.
- **선이 적거나 느린 보드**: `bus-width`, `max-frequency`를 줄이고 `cap-mmc-highspeed`를 `/delete-property/`로 뺀다.
- **eMMC가 없는 보드**: 노드를 끈다. `KW_CFG_EMMC`가 1이어도 코드는 0바이트다.

이 경우들은 `tests/drivers/mmc/derived/`의 오버레이로 시험한다.

## 다른 호스트 컨트롤러 붙이기

프로토콜, 재시도, 복구는 모두 `subsys/emmc`에 있다. 새 드라이버는 `include/kw/drivers/mmc.h`의 `struct kw_mmc_ops` 네 함수만 만든다. 드라이버가 부르는 함수는 `drivers/mmc/mmc_owner.h`에 있다. 바인딩의 클래스가 `mmc`면 그 호스트 뒤에는 eMMC가 있다고 본다. 모듈로는 만들 수 없다.

| 함수 | 할 일 |
|---|---|
| `request` | 명령 하나와 그 데이터를 보내고 응답이나 오류를 채운다. 실패하면 컨트롤러를 다음 명령을 받을 상태로 되돌린다. 장치의 바쁨은 기다리지 않는다 |
| `set_ios` | 클록, 선의 수, 타이밍, 전원. 클록은 요청한 값을 넘지 않는다. 클록을 곧바로 멈춰도 된다: 장치가 마지막 명령 뒤에 필요로 하는 클록 8개는 부르는 쪽이 이미 기다렸다 |
| `card_busy` | DAT0이 낮은가 |
| `hw_reset` | RST_n 펄스. 핀이 없으면 `KW_ENOTSUP` |

`request`, `set_ios`, `hw_reset`은 인자를 확인한 바로 뒤에, 레지스터를 처음 건드리거나 내부 DMA에 버퍼를 주기 **앞에서** `kw_mmc_pass()`를 부르고, `KW_OK`가 아니면 아무것도 하지 않고 그 결과를 돌려준다. 서브시스템을 거치지 않은 호출이 여기서 멈춘다. 빠뜨리면 [소스 검사](../drivers.md#소스-검사)가 빌드를 멈춘다. 트리 밖의 드라이버도 같다.

```c
r = kw_mmc_pass(dev, req->opcode);          /* set_ios: KW_MMC_PASS_IOS, hw_reset: KW_MMC_PASS_RESET */
if (r != KW_OK) {
    req->err = KW_MMC_ERR_HOST;
    req->resp[0] = 0u;
    return r;
}
```

`probe()`와 `resume()`은 맨 먼저 `kw_mmc_life(dev, KW_MMC_LIFE_START)`를 부르고, `KW_OK`가 아니면 아무것도 하지 않고 그 결과를 돌려준다. 드라이버 코어가 아닌 누가 `dev->drv`로 부른 것이다. 이것도 소스 검사가 본다. `suspend()`와 `remove()`는 `kw_emmc_detach()`가 대신 묻는다. 그 결과가 `KW_OK`가 아니면 잠금만 풀고 컨트롤러는 그대로 둔다.

그다음 `probe()`는 `kw_mmc_host_init()`을 부르고 컨트롤러를 켠 뒤 `kw_emmc_attach()`를 부른다. `set_ios`와 `request`에서 지킬 것이 하나 있다. 응답하지 않게 된 컨트롤러의 레지스터는 0이나 늘 같은 값으로 읽힌다. 쓴 값을 다시 읽어 확인하지 않으면 드라이버가 클록을 바꿨다고 잘못 믿는다. `tests/drivers/mmc/test_mmc_sweep.c`가 레지스터 접근마다 컨트롤러를 멈춰 보며 이것을 시험한다.

내부 DMA가 있는 호스트에는 하나가 더 있다. 요청이 실패하면 `KW_OK`와 `KW_ENODEV`가 아닌 결과는 "컨트롤러가 멈췄다고 스스로 말했다"는 뜻이다. DMA를 끄고, 리셋하고, 리셋 비트가 0인지 본 다음 절대로 0이 아닌 레지스터를 **마지막에** 읽는다. 확인되지 않으면 처리기를 막고 클록을 끈 뒤 `kw_mmc_host_stuck()`을 부르고 `KW_ENODEV`를 돌려준다. 그 뒤로 네 함수, `probe()`, `resume()`은 레지스터를 건드리지 않는다. `tests/drivers/mmc/test_mmc_stuck.c`가 이것을 시험한다.

시험은 `tests/drivers/mmc/mmc_fixture.h`의 함수를 새 컨트롤러의 모델에 맞게 채우면 그대로 돈다. 가장 짧은 예는 레지스터가 없는 `fake_mmc.c`다. 컨트롤러만 보는 시험이 자기 명령을 보낼 때는 `tests/drivers/mmc/mmc_door.h`를 쓴다: 문이 명령을 가리지 않는다(`kw_mmc_door_plain`, 호스트 빌드에만 있다).

서브시스템이 새 명령이나 EXT_CSD의 새 바이트를 쓰게 하려면 `subsys/emmc`에 이름 있는 함수를 만들고 `drivers/mmc/mmc_core.c`의 표에도 한 줄을 더한다. 표에 없으면 `KW_EGUARD`다.

## 처음 켤 때 막히면

| 증상 | 먼저 볼 것 |
|---|---|
| `KW_ENODEV` | 장치가 CMD1에 답하지 않는다: 전원, CMD와 CLK의 배선, 풀업. 또는 컨트롤러의 버전 레지스터가 0이나 모두 1이다: 노드의 주소, 레지스터 쪽 클록 |
| 시작할 때 `KW_ETIMEOUT` | 컨트롤러가 명령을 끝내지 못한다: 카드 쪽 클록, DWC_mshc라면 `kw,force-card-detect`와 `kw,clock-pll-enable` |
| 시작할 때 `KW_EINVAL` | 카드 쪽 클록의 속도가 0이거나, 400 kHz까지 나눌 수 없다 |
| 시작할 때 `KW_EIO` | 폭을 바꾼 뒤 읽은 데이터가 다르다: 데이터 선. `bus-width = <1>`로 줄여 본다 |
| 시작할 때 `KW_ENOTSUP` | eMMC 4.0보다 옛 장치, 4 KiB 섹터만 되는 장치, 또는 FIFO 폭이 32비트가 아닌 DW MSHC |
| DW MSHC에서 큰 전송만 실패 | `fifo-depth`가 실제와 다르다 |
| 읽기가 가끔 다시 시도된다 | `max-frequency`를 26 MHz로 줄이고 `cap-mmc-highspeed`를 빼 본다 |

## 무엇을 확인했고 무엇을 확인하지 못했나

확인은 모두 모델로 했다. 두 컨트롤러와 장치의 모델은 데이터북과 JEDEC 표준의 글을 따르고, 글이 분명하지 않은 곳에서는 드라이버에 더 어려운 쪽을 고른다. 같은 시험 묶음이 두 드라이버에서 돌고, 그 가운데에는 명령마다 오류를 하나씩 넣는 시험, 모든 레지스터 접근 뒤에 컨트롤러를 멈추는 시험, 전원을 끊는 시험이 있다. Cortex-M0의 기계어로는 시뮬레이터에서 시작, 전송, 오류 복구를 돌려 보고 스택을 쟀다.

실제 하드웨어에서 확인해야 하는 것:

- 52 MHz에서의 신호와 샘플링, DW MSHC의 hold 레지스터 설정
- 실제 FIFO 깊이, FIFO가 차면 카드 클록이 데이터를 잃지 않고 멈추는지
- DWC_mshc의 분주기, 전원 레지스터의 값, 벤더 레지스터, 카드 감지 핀, TMCLK
- 내부 DMA가 있는지와 그 인터럽트
- 실제 장치의 쓰기 시간, 캐시와 정전에서의 동작, HS200 상태로 남은 장치가 CMD0에 돌아오는지
