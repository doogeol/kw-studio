# 저장 장치와 파티션

보드의 저장 장치를 파티션으로 나누고, 프로그램에서 번호나 이름으로 찾아 읽고 쓰고, 그 위에 파일 시스템을 올리는 방법을 다룬다. NOR 플래시, eMMC, RAM 디스크가 같은 함수로 보인다. 함수 하나하나의 계약(인자, 결과, 부를 수 있는 곳)은 `include/kw/storage.h`와 `include/kw/drivers/block.h`의 주석에 있다.

- [파티션을 읽고 쓰기](#파티션을-읽고-쓰기)
- [장치마다 다른 것](#장치마다-다른-것)
- [파일 시스템 올리기](#파일-시스템-올리기)
- [RAM 디스크](#ram-디스크)
- [리셋하기 전에](#리셋하기-전에)
- [범위를 지키는 장치](#범위를-지키는-장치)
- [쓰기가 닫혀 있는 자리](#쓰기가-닫혀-있는-자리)
- [어느 층을 쓸까](#어느-층을-쓸까)
- [블록 장치 드라이버 만들기](#블록-장치-드라이버-만들기)

## 파티션을 읽고 쓰기

파티션은 보드의 디바이스트리에 적는다 ([쓰는 법](devicetree.md#파티션)). 이미지는 컴포넌트 `storage`를 넣고 `KW_CFG_STORAGE=1`로 켠다.

```c
#include <devicetree_generated.h>
#include <kw/storage.h>

int save(const void *data, uint32_t len)
{
    const struct kw_partition *p = &kw_partitions[KW_PART_CONFIG];  /* label = "config" */
    int r = kw_part_erase(p, 0, 4096);

    if (r == KW_OK)
        r = kw_part_write(p, 0, data, len);
    return r;
}
```

- 펌웨어 안에서는 라벨로 만든 이름(`KW_PART_<라벨>`)을 쓴다. 모듈은 `kw_part_find(번호)`로 찾는다. 번호는 `kw,index`이고, 없으면 `NULL`이 온다.
- 파티션은 창이다. 0번 단위가 창의 처음이고, 창을 벗어나는 호출은 장치에 닿기 전에 `KW_EINVAL`로 끝난다.
- `read-only` 파티션에 쓰거나 지우면 `KW_EPERM`이다. 부트 슬롯과 `kw,guarded` 파티션도 열기 전에는 그렇다 ([쓰기가 닫혀 있는 자리](#쓰기가-닫혀-있는-자리)).
- 장치보다 큰 파티션, NOR에서 지우기 블록의 경계에서 시작하고 끝나지 않는 파티션은 쓸 수 없다: 모든 호출이 `KW_EINVAL`이다. 디바이스트리는 칩의 실제 크기를 모를 수 있으므로 첫 호출이 장치에 물어 확인하고 답을 기억한다. 다른 파티션과 장치 자체는 그대로 쓴다. 시작할 때 한꺼번에 확인하려면 `kw_storage_attach()`를 부른다. `kw_emmc_restart()` 뒤에 다시 확인할 때도 쓴다.
- 다른 오류는 장치의 클래스가 준 값 그대로다. 플래시의 쓰기 보호에 걸리면 `KW_EPROT`이다.

`KW_PART_<라벨>`은 그 이미지 안에서만 뜻이 있다. 다른 이미지나 저장된 자료에는 `kw,index`를 쓴다.

## 장치마다 다른 것

| | SPI NOR | eMMC | RAM 디스크 |
|---|---|---|---|
| 단위 | 1바이트 | 512바이트 | 512바이트 |
| 쓰기 전에 지우기 | 필요하다. 안 지우면 옛 값 AND 새 값 | 필요 없다 | 필요 없다 |
| `kw_part_erase()` | 4096바이트의 배수를 지운다 | 하는 일 없이 `KW_OK` | 하는 일 없이 `KW_OK` |
| `kw_part_sync()` | 하는 일 없다 | 장치의 캐시를 비운다 | 하는 일 없다 |
| 스케줄러 시작 전 | 된다 | 안 된다 | 된다 |

장치에 맞춰 도는 코드는 `kw_part_geometry()`로 단위와 지우기 블록을 묻는다. `erase_units`가 0이면 지울 필요가 없다.

## 파일 시스템 올리기

```c
#include <devicetree_generated.h>
#include <kw/kw_fs.h>
#include <kw/storage.h>

static struct kw_part_blockdev pb;          /* 마운트되어 있는 동안 있어야 한다 */
static kw_fs_t fs;

int mount(void)
{
    int r = kw_blockdev_from_partition(&kw_partitions[KW_PART_FS], &pb, 0);

    return r == KW_OK ? kw_fs_mount(&fs, &pb.bd) : r;     /* 실패해도 지우지 않는다 */
}
```

`kw_fs_mount()`는 실패해도 장치에 아무것도 쓰지 않는다. 포맷은 `kw_fs_format()`만 한다. 이 호출은 파티션의 내용을 모두 지우므로 데이터가 없다고 아는 빈 장치에만 쓰고, 그 뒤에 마운트한다.

- 마지막 인자는 파일 시스템 블록의 크기(바이트)다. 0이면 장치의 지우기 블록, 지울 필요가 없는 장치면 4096이다. 파티션에 블록이 4개는 들어가야 한다. 작은 RAM 디스크에는 512를 준다.
- eMMC와 RAM 디스크는 512바이트씩 읽고 쓴다. `KW_CFG_FS_CACHE=512`가 필요하고, 더 작으면 `kw_fs_mount()`가 `KW_EINVAL`을 준다.
- 칩 하나의 두 파티션에 파일 시스템 둘을 올려도 된다. 칩은 드라이버의 잠금이 지킨다.

파티션이 있는 장치의 드라이버는 펌웨어에 들어 있어야 한다. 모듈로 돌리면 구성 단계가 멈춘다.

## RAM 디스크

```dts
/ {
	ramdisk0: ramdisk {
		compatible = "kw,ramdisk";
	};
};
```

크기는 `KW_CFG_RAMDISK_BYTES`(512의 배수, 기본 8192)이고 노드마다 그만큼의 데이터 RAM을 쓴다. 리셋하면 내용이 사라진다. 512바이트 블록이라 eMMC용 코드를 카드 없이 시험할 때 좋다. 파티션도 나눌 수 있다. 메모리를 직접 주고 싶거나 드라이버 모델이 없는 이미지라면 `kw/blockdev.h`의 `kw_ramdisk_init(&rd, mem, sizeof mem, 512, 블록 수)`를 쓴다. 세 번째 인자는 메모리의 실제 크기이고, 디스크가 그 안에 들어가지 않으면 `KW_EINVAL`이다.

같은 블록을 두 스레드가 동시에 쓰면 섞일 수 있다. 부르는 쪽이 잠근다. 파일 시스템은 스스로 잠근다.

## 리셋하기 전에

`kw_storage_sync_all()`이 모든 블록 장치의 버퍼를 비우고 eMMC를 멈춘다. `kw_boot_reset()`이 대신 불러 준다. 다른 길로 전원을 끄거나 리셋하는 코드는 직접 부른다. 그 뒤로 eMMC 호출은 `KW_ENODEV`다. 장치 하나가 실패해도 나머지는 처리하고 첫 오류를 돌려준다. 열린 파일은 먼저 닫는다.

## 범위를 지키는 장치

장치 밖의 주소는 장치에 닿지 않는다. 검사는 한 번이 아니라 서로 다른 자리에서, 서로 다른 사본의 크기로 한다 (`kw/guard.h`, `kw/span.h`).

| 층 | 언제 | 거절하면 |
|---|---|---|
| 연결 | 장치를 찾을 때 한 번: 용량을 두 군데에서 확인하고 두 벌로 적는다. 파티션은 처음 쓸 때 그 용량과 견준다 | 장치나 파티션을 쓰지 않는다 |
| 입구 | 드라이버 함수의 첫 줄: 부른 쪽의 단위로 | `KW_EINVAL` |
| 창 | 파티션, 파일 시스템, 부트 슬롯: 자기 조각 안인지 | `KW_EINVAL` |
| 닫힌 자리 | 쓰기와 지우기: 부트 슬롯이나 닫아 둔 파티션에 닿는지 | `KW_EPERM` |
| 출구 | 명령이나 `memcpy` 바로 앞: 장치가 볼 주소를 따로 봉해 둔 크기와 견준다 | `KW_EGUARD` |

- 출구에서 걸렸다는 것은 부른 쪽의 실수가 아니라 위층이 고장 났거나 메모리가 깨졌다는 뜻이다. 처음 걸린 요청을 `kw_guard_get()`이 알려 주고, 그때부터 리셋할 때까지 모든 저장 장치의 쓰기와 지우기가 `KW_EGUARD`다 (`KW_CFG_STORAGE_GUARD_LATCH`). 읽기는 계속된다. 한 장치에서 걸려도 모든 장치가 멈춘다: 검사를 지나친 코드가 있거나 메모리가 깨졌으면 다른 장치의 요청도 믿을 수 없다. 푸는 방법은 리셋뿐이다. [걸린 요청을 보는 법](#걸린-요청을-보는-법)이 아래에 있다.
- 전송의 반대쪽인 메모리도 같은 식으로 지킨다. 실행 중인 펌웨어(코드가 RAM에서 돈다)로 읽어 들이는 요청은 입구에서 `KW_EINVAL`이고(파일 읽기도 같다. 작은 조각은 드라이버까지 가지 않고 캐시에서 나오므로 `kw_fs_read()`가 스스로 본다), `kw_dma_map()`은 버스 마스터가 닿는 RAM이 아니거나 그 펌웨어인 버퍼를 매핑하지 않으며, 전송을 시작하는 쪽이 하드웨어에 넘길 주소와 길이를 마지막으로 다시 본다 ([드라이버](drivers.md)의 "DMA 버퍼"). 앞의 두 가지는 `KW_CFG_STORAGE_GUARD_BUF=0`이면 펌웨어 자리를 가리지 않는다. 로드한 모듈의 코드는 여기에 들지 않는다.
- DMA 채널은 eMMC 호스트, 플래시가 달린 SPI 컨트롤러, DMA 컨트롤러의 레지스터에 닿지 못한다. 드라이버의 함수표로 부른 전송도 같다 ([설명](drivers.md#dma에-닫힌-레지스터)). `KW_GUARD_SITE_DMA`와 `KW_GUARD_SITE_DMA_PASS`로 기록된다.
- 검사를 없애는 옵션은 없다. `KW_CFG_STORAGE_GUARD=1`은 기록과 봉인을 뺀 작은 형태다.
- 파일 시스템이 장치에 없는 블록을 찾으면 그 요청은 드라이버에 가지 않고 `kw_fs_bad_requests()`가 센다. 쉘의 `df`도 알려 준다. 0이 아니면 매체의 파일 시스템이나 메모리가 깨진 것이다.
- 파티션 계층과 업데이트도 창을 두 번 본다. 파티션 계층은 단위를 바꾼 뒤에 다른 식으로 한 번 더 확인하고, 블록 장치로 쓸 때는 바이트와 단위로 따로 적어 둔 블록 크기가 서로 맞는지도 본다(`KW_GUARD_SITE_PART`), 업데이트는 디바이스트리가 아니라 부트 계약의 슬롯 크기와 견준다.
- 장치마다의 설명은 [SPI NOR](spi-flash.md#용량과-주소를-지키는-검사)와 [eMMC](drivers/mmc.md#범위를-지키는-장치)에 있다.
- 어느 파티션에도 들지 않는 곳은 장치의 함수로 읽고 쓸 수 있다. 파티션은 그 길을 막지 않는다.
- 드라이버 아래의 버스로 돌아갈 수도 없다. `kw_spi_mem()`과 `kw_spi_transfer()`는 플래시의 칩 선택을 `KW_EPERM`으로 거절하고, 그 검사를 지나친 것은 컨트롤러 드라이버가 `KW_EGUARD`로 막는다 ([SPI NOR](spi-flash.md#용량과-주소를-지키는-검사)).

- eMMC에는 서브시스템만 명령을 보낸다. 프로그램이나 모듈이 직접 만든 명령은 쓰기든 부트 설정이든 거절되고, 서브시스템의 명령도 나가면서 한 번 더 확인된다 ([명령을 보내는 길](drivers/mmc.md#명령을-보내는-길은-하나다)).

층마다 그 층을 뺀 시험이 있다. 시험은 빠진 것을 알아채야 하고, 그래도 금지된 접근이 장치 모델에 닿으면 안 된다. `python3 tests/tools/guard_mutants.py build/host --run`이 모두 돌리고 층마다 결과를 적는다.

### 걸린 요청을 보는 법

```c
#include <kw/fmt.h>
#include <kw/guard.h>

void report_guard(void)                 /* 스레드에서, 예를 들어 상태를 알릴 때마다 */
{
    struct kw_guard_trip t;

    kw_guard_get(&t);
    if (t.trips != 0u)
        kw_printf("guard: site %u start %x count %u, %u trips\n", (unsigned)t.site, (unsigned)t.start, (unsigned)t.count,
                  (unsigned)t.trips);
}
```

`site`는 걸린 검사(`KW_GUARD_SITE_*`), `start`와 `count`는 처음 걸린 요청이고 단위는 `kw/guard.h`의 그 줄에 있다. 기록은 RAM에 하나뿐이고 리셋하면 사라진다. 크래시 기록과 쉘에는 나오지 않으므로 남기려면 애플리케이션이 남긴다.

걸린 순간에 알고 싶으면 `kw_guard_hook()`을 정의한다. 드라이버의 잠금 안에서 불리므로 저장 장치의 함수를 부르지 않는다. 깃발만 세우고 스레드가 처리하게 하거나, `kw_fatal_hook()`으로 멈춘다.

## 쓰기가 닫혀 있는 자리

주소가 옳아도 쓰면 안 되는 곳이 있다. 아래 자리는 처음부터 닫혀 있어서, 파티션 함수든 물리 주소로 부르는 장치 함수든 파일 시스템이든 쓰기와 지우기가 `KW_EPERM`으로 끝나고 장치에는 아무 명령도 가지 않는다. 읽기는 언제나 된다.

| 자리 | 여는 이름 |
|---|---|
| 부트 슬롯 (`kw,index` 1~4) | `KW_GUARD_ID_<라벨>`. 업데이트는 스스로 연다 |
| `kw,guarded;`가 있는 파티션 | `KW_GUARD_ID_<라벨>` |
| `read-only;`가 있는 파티션 | 열 수 없다 |
| eMMC의 부트 영역 둘, 파티션이 없는 곳까지 | `KW_GUARD_ID_<호스트>_BOOT1`, `_BOOT2` |

```c
#include <devicetree_generated.h>
#include <kw/guard.h>
#include <kw/storage.h>

int set_serial_number(const void *data, uint32_t len)       /* label = "factory"; kw,guarded; */
{
    int r = kw_guard_open(KW_GUARD_ID_FACTORY, KW_GUARD_KEY(KW_GUARD_ID_FACTORY));

    if (r != KW_OK)
        return r;
    r = kw_part_erase(&kw_partitions[KW_PART_FACTORY], 0, 4096);
    if (r == KW_OK)
        r = kw_part_write(&kw_partitions[KW_PART_FACTORY], 0, data, len);
    kw_guard_close(KW_GUARD_ID_FACTORY);
    return r;
}
```

- 연 자리는 모든 스레드에 열려 있다. 쓰고 나서 바로 닫는다. 열쇠는 비밀이 아니다. 여는 곳을 소스에서 찾기 쉽게 할 뿐이다.
- 쉘에는 자리를 여는 명령이 없다. 여는 것은 코드의 `kw_guard_open()`뿐이다.
- 부트 영역 안의 파티션에 쓰려면 그 파티션을 연다. 부트 영역만 열면 파티션 밖만 열린다.
- **지금 실행 중인 펌웨어와 BL1의 슬롯은 열어도 쓸 수 없다.** 확정 표시가 들어가는 상태 블록(슬롯의 두 번째 512바이트)만 예외다. 정보 블록(`kw/boot.h`)이 어느 슬롯인지 알려 준다.
- NOR의 보안 레지스터는 따로 연다: `kw_flash_sec_unlock()` ([설명](spi-flash.md)).
- 이것은 펌웨어의 실수를 막는 장치다. 전원이 켜질 때부터 칩이 스스로 막게 하려면 [쓰기 보호](spi-flash.md#쓰기-보호)나 `KW_CFG_EMMC_BOOT_WP`를 함께 쓴다.
- 닫힌 자리는 이미지 하나에 16개까지다. 넘으면 구성 단계가 멈춘다.

## 어느 층을 쓸까

| 하고 싶은 것 | 쓸 것 |
|---|---|
| 파일 | `kw/kw_fs.h`를 `kw_blockdev_from_partition()` 위에 |
| 정해진 자리의 자료, 장치가 무엇이든 | `kw/storage.h` |
| NOR의 물리 주소, 쓰기 보호, 보안 레지스터 | `kw/drivers/flash.h` ([설명](spi-flash.md)) |
| eMMC의 모든 영역 | `kw/emmc.h` ([설명](drivers/mmc.md)) |
| 블록 장치 하나를 통째로 | `kw/drivers/block.h` |

파티션 함수는 창을 검사하고 클래스를 한 번 고른 뒤 그 클래스의 함수를 부른다. 따로 표를 두지 않으므로, 드라이버까지 포인터로 뛰는 것은 아래층을 직접 부를 때와 같이 한 번이다.

## 블록 장치 드라이버 만들기

지우지 않고 덮어쓸 수 있는, 크기가 같은 블록의 장치면 클래스 `block`이다. `drivers/block/ramdev.c`와 `dts/bindings/block/ramdev.json`을 본으로 삼는다.

1. 바인딩에 `"class": "block"`과 `"partition-unit"`(블록의 바이트 수)을 적는다.
2. `const struct kw_block_ops <드라이버>_api`에 `read`, `write`, `geometry`를 채운다. 셋은 필수다. 쓴 것이 버퍼에 남을 수 있으면 `sync`도 채운다.
3. 함수마다 먼저 `kw_dev_is_ready()`를 묻고 범위를 `kw_span_ok(block, count, 전체)`(`kw/span.h`)로 검사한다. 읽기는 `kw_guard_dest()`로 버퍼도 본다.
4. 쓰기는 범위 검사 다음에 `kw_guard_latched()`(1이면 `KW_EGUARD`)와 `kw_guard_write(dev, 0, block, count)`(`KW_OK`가 아니면 `KW_EPERM`)를 묻는다. 이것이 없으면 그 장치의 부트 슬롯과 `kw,guarded` 파티션이 물리 주소로 열려 있다.
5. 하드웨어에 주소를 넘기는 함수는 하나로 하고, 그 안에서 한 번 더 검사한다. 틀리면 `kw_guard_trip()`의 결과를 돌려준다.
6. 하드웨어를 쓰는 드라이버는 뮤텍스로 자기 상태를 지킨다. 규칙은 [drivers.md](drivers.md)에 있다.

모듈에 든 드라이버는 `kw_block_driver_register()`로 등록한다.
