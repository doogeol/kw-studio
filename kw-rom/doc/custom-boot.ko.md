# 기존 양산 이미지를 KW-ROM에서 부팅하기

**제품의 전체 시나리오는 [보드 main.c](../boards/custom_m0/main.c)에서 시작한다.** 초기화와 잠금 처리까지 직접 작성하려면 [진입점 포팅 가이드](board-main.ko.md)를 먼저 본다. 제품에서 쓰던 헤더와 양산 도구를 유지하고, 그 값을 읽어 실행에 필요한 정보만 ROM에 넘긴다. 양산 이미지가 아직 제공되지 않아 이 예제는 가상의 제품 형식 `PRD1`을 사용한다. 이 이름, 매직, 필드, 정책은 모두 예제 보드 소유다.

표준 보드는 기존 KIMG와 부트 계약 1.0을 계속 쓴다. 보드별 진입점은 `KW_BOARD_MAIN`으로, 열린 매체 안의 검색 정책은 `board_boot_policy`로 각각 선택한다. 플래시 내용을 보고 기존 ROM이 갑자기 새 형식을 허용하지 않는다. 마스크를 확정한 칩은 ROM 자체를 바꿀 수 없다. 그런 칩에서는 기존 ROM이 읽는 BL1을 유지하고 그 뒤에서 제품 형식을 해석해야 한다.

## BL1을 생략하거나 제품이 선택하기

| ROM 프리셋 | 일반 부팅 | BL1 요청 또는 복구 |
|---|---|---|
| `direct_m0` | 4번 PRD1에서 펌웨어를 직접 실행한다. 다른 형식이면 3·4번 KIMG 펌웨어만 검사한다 | 1·2번 요청은 소비하고 무시한다. UART도 펌웨어만 허용한다 |
| `custom_m0` | 유효한 PRD1이 있으면 BL1 설치 여부와 관계없이 직접 실행한다 | 일회성 요청이 있으면 지정한 BL1을 먼저 시도한다. UART는 KIMG BL1과 FW를 받는다 |
| 기존 기준 보드 | 표준 KIMG 순서로 BL1과 펌웨어를 탐색한다 | 기존 부트 계약을 따른다 |

BL1이 없는 제품은 아래 명령만으로 ROM을 만들고 시험할 수 있다. [direct_m0](../boards/direct_m0/kw_board.h)는 `custom_m0`의 진입점과 파서를 상속하고 `PRODUCT_FW_ONLY`를 정의한다. UART에서 BL1을 받으면 `0x14`로 거부한다. NOR 용량 판정용 미러 읽기는 남는다. 슬롯 배치는 그대로 두므로 BL1용으로 예약한 앞 128 KiB가 자동으로 펌웨어 영역이 되지는 않는다.

```sh
cmake --preset direct_m0
cmake --build --preset direct_m0 -j2
ctest --preset direct_m0 -j1 --output-on-failure
```

직접 실행하는 KIMG 펌웨어는 `min_bl1=0`이어야 한다. BL1의 클록 설정이나 칩별 보정에 의존하는 펌웨어는 직접 진입할 때도 필요한 초기화를 완료해야 한다. PRD1의 표준 예제는 BL1이 필요 없는 제품을 가정한다.

## 1. 무엇을 어디에 옮길까

| 가지고 있는 코드나 요구 사항 | 포팅할 곳 | ROM이 계속 담당하는 일 |
|---|---|---|
| 초기화, 잠금 판정, 복구와 재시도 순서 | [main.c](../boards/custom_m0/main.c)의 `rom_main()` | 리셋과 보조 코어 대기, 공통 예외 처리, ROM 끝 레코드 |
| 기존 C 헤더, 모델 번호, 옵션 비트, 주소 단위, 파라미터 | [product.h](../boards/custom_m0/product.h)에 원래 정의를 넣거나 자체 헤더를 포함 | 이 헤더를 공통 코드에서 참조하지 않는다 |
| 버전별 파싱, 헤더 무결성, 호환 제품 판별, 확정 상태 | [boot.c](../boards/custom_m0/boot.c)의 `product_decode()` | CPU·칩·보드·버전·크기·RAM 범위와 적재 후 CRC 검사 |
| 공장 모드, A/B 우선순위, 실패 시 대체 순서 | 같은 파일의 `product_boot()` | 열린 매체 전달과 실패 시 닫기. 다음 매체와 복구 시점은 진입점에서 정한다 |
| 빌드할 제품 선택 | [kw_board.h](../boards/custom_m0/kw_board.h), [board.cmake](../boards/custom_m0/board.cmake) | 기존 보드·SoC 상속, 필요한 드라이버만 링크 |
| 양산 파일 생성, 출하 파라미터 주입 | 기존 양산 도구 유지. 새 형식이면 [pack.py](../boards/custom_m0/pack.py) 참고 | ROM은 플래시를 읽기만 한다 |
| eMMC와 NOR 중 무엇을 먼저 읽을지 | `board.dts`의 `kw,boot-media` 또는 `board_media()` | 매체 열기, 초기화, 재시도 |
| 클록, 핀, 스트랩, 리셋 원인, 컨트롤러 | [하드웨어 포팅](GUIDE.md)과 [드라이버 안내](drivers.md) | 리셋, 보조 코어 대기, 워치독, 최종 점프 |
| 물리 파티션이나 로더와 펌웨어 간 전달 규약까지 다름 | 아래 6절의 저장소·단계 간 계약 포팅 | 표준 보드의 기존 규약을 유지한다 |

헤더 형식이 KIMG와 같고 순서만 바꾸고 싶다면 `product.h`, 파서, 패커는 필요 없다. 정책에서 `rom_try_slot()`과 `rom_boot_default()`만 사용하면 된다.

## 2. 예제 실행

`kw-rom` 폴더에서 실행한다. CMake, Ninja, Python 3, Arm GCC가 필요하다. Make 환경에서는 프리셋 이름 뒤에 `-make`를 붙인다.

```sh
cmake --preset custom_m0
cmake --build --preset custom_m0 -j2
ctest --preset custom_m0 -R '^sim.product$' -V
ctest --preset custom_m0 --output-on-failure
python3 -B tests/tools/test_custom_pack.py -v
```

`build/custom_m0/rom.bin`은 칩에 넣을 ROM이다. `sim.product`는 패커가 생성한 제품 파일을 모의 SPI NOR에 설치하고 Cortex-M0 기계어를 실행한다. 성공 시 점프한 주소, 스택 포인터, 공유 블록, 실제 복사한 페이로드까지 비교한다. 실제 장치를 쓸 필요가 없다.

이미 가지고 있는 펌웨어로 예제용 슬롯 파일을 만들려면 벡터 테이블로 시작하고 `0x10000000`에 링크한 Cortex-M0 원시 바이너리를 사용한다. ELF나 이미 포장한 KIMG를 입력하지 않는다.

```sh
python3 boards/custom_m0/pack.py firmware.bin build/custom_m0/firmware.prd --product 0x42 --version 7 --block 2
```

`firmware.prd`는 슬롯 하나의 내용이다. 예제 NOR의 슬롯 4 시작 주소는 `0x90000`이고 `--block 2`이면 페이로드는 `0x90400`에서 시작한다. 패커는 파일만 만들며 장치에 쓰지 않는다. 제품 도구가 이미 파일을 만든다면 그 파일을 그대로 시험 입력으로 사용한다.

## 3. 내 보드로 분리하기

`custom_m0`는 `ref_m0`에서 eMMC를 제외해 `ref_m0_n`과 같은 하드웨어를 쓴다. 아래 예제에서는 같은 동작을 `ref_m0_n`에서 직접 상속한다. [main.c](../boards/custom_m0/main.c), [boot.c](../boards/custom_m0/boot.c), [product.h](../boards/custom_m0/product.h)를 아래 보드 폴더로 복사해 제품에 맞게 수정한다. 자기 제품을 추가할 때는 `boards/my_product/`를 만들고 다음 두 파일로 보드 코드를 연결한다. 기존 보드의 설정은 그대로 둔다.

`board.cmake`

```cmake
set(KW_BOARD_BASE ref_m0_n)
set(KW_BOARD_MAIN main.c)
set(KW_BOARD_SOURCES boot.c)
```

`kw_board.h`

```c
#ifndef KW_BOARD_MY_PRODUCT_H
#define KW_BOARD_MY_PRODUCT_H
#include <ref_m0/kw_board.h>
#include <stdint.h>

void product_boot(uint32_t medium);
#define board_boot_policy(medium) product_boot(medium)
#endif
```

이 예제에서 `ref_m0_n`에는 전용 헤더가 없어 가장 가까운 `ref_m0`의 헤더를 포함한다. 다른 보드는 자신의 상속 계층에서 실제 헤더가 있는 가장 가까운 기반 보드를 사용한다. 제품별 파서가 여러 C 파일로 나뉘어 있으면 `KW_BOARD_SOURCES`에 추가한다. 새 보드는 프리셋을 만들기 전에도 직접 구성할 수 있다.

```sh
cmake -S . -B build/my_product -G Ninja -DKW_BOARD=my_product \
  -DCMAKE_TOOLCHAIN_FILE=cmake/toolchain/arm-none-eabi.cmake
cmake --build build/my_product --target rom_bin -j2
```

빌드 결과의 `gen/devicetree_facts.h`를 검토하고 `tests/devicetree/facts/my_product.h`에 기록한다. [기반 보드와 비교하는 시험](../tests/devicetree/test_derived.py)에 의도한 차이를 등록한다. 고유한 부팅 순서는 [제품 시험](../tests/emu/test_product.py)을 본떠 별도로 검증한다. 표준 순서를 가정하는 시험의 기대값을 공통으로 바꾸지 않는다.

## 4. 개발자가 결정하는 순서

아래는 예제의 `main.c`와 `boot.c`가 선택한 순서다. 진입점을 생략하고 매체 정책만 바꾸면 공통 진입점이 재시도와 복구를 담당한다.

```text
리셋 → 제품 rom_main → soc_early_init → rom_boot_prepare → 복구 요청 확인
  ├─ UART 복구가 허용되고 요청됨 → 표준 KIMG 수신
  └─ rom_scan_medium → medium_open → 거부 코드 초기화
       ├─ 기본 보드 → 표준 2회 탐색
       └─ 제품 보드 → product_boot(medium)
            ├─ custom_m0에서 명시한 BL1 요청이 있으면 해당 슬롯만 실행 시도
            ├─ rom_try_custom(4, product_decode) → 제품 헤더 해석
            ├─ rom_try_slot(3) → 지정한 KIMG만 시도
            └─ rom_boot_default() → 이 매체의 표준 탐색을 처음부터 수행
성공 → 공통 검사·적재 → 매체 종료 → 공유 블록·워치독 → rom_jump
실패 후 정책 반환 → 매체 종료 → 제품 main.c에서 허용된 UART 복구 → 재시도
```

아래는 `custom_m0`의 정책이다. 실행에 성공한 API는 돌아오지 않는다. 정책은 열린 매체에서 한 차례 탐색한 뒤 반환한다. 드라이버를 직접 재초기화하거나 무한 재시도하거나 `rom_jump()`를 직접 호출하지 않는다.

```c
void product_boot(uint32_t medium)
{
    uint32_t requested = rom_req & 3u;
    if (requested == 1u || requested == 2u)
        rom_boot_pair(KW_IMG_TYPE_BL1, 1, 2, requested, 3);
    if (medium == KW_MEDIUM_NOR && rom_try_custom(4, product_decode) != KW_RJ_MAGIC) {
        rom_try_slot(3);
        return;
    }
    rom_boot_default();
}
```

| 조건 | 동작 |
|---|---|
| UART 복구 요청 또는 복구 스트랩이 유효함 | 예제 main.c가 먼저 처리한다. 저장소 정책보다 우선한다 |
| 유효한 KRQ1의 비트 1..0이 1 또는 2 | BL1 두 슬롯의 상태를 확인하고 요청한 BL1만 시도한다. 해당 슬롯이 없거나 적재가 실패하면 4번 제품을 시도한다. 다음 리셋에는 요청이 남지 않는다 |
| BL1 요청이 없고 슬롯 4의 PRD1이 정상임 | 슬롯 3 요청이나 더 높은 버전의 BL1이 있어도 4번을 직접 실행한다 |
| 매직이 다름. 매직 자체가 깨진 경우도 포함 | 표준 탐색을 새로 시작한다. 제품 탐색의 거부 코드는 지운다 |
| 슬롯 4 읽기 실패 또는 PRD1 확인 뒤 검증 실패 | 슬롯 3의 공장 KIMG만 시도한다. 실패하면 보드의 `main.c`로 돌아간다 |
| 표준 탐색 | 요청·확정된 BL1과 FW를 먼저, 이후 미확정까지 포함해 재시도한다 |

제품이 슬롯 요청을 우선해야 한다면 정책에서 `rom_req`의 비트 1..0과 3..2를 확인하고 순서를 직접 고른다. `rom_try_slot()`은 미확정 이미지도 시도한다. 확정 여부로 거르는 기본 규칙이 필요한 경우 `rom_boot_default()`를 쓴다. 제품 전용 보드가 다른 형식을 허용하지 않아야 한다면 매직 불일치 시에도 정책을 바로 반환한다. UART 허용 여부는 별도로 SoC와 보드 설정에서 결정한다.

## 5. 제품 헤더와 실행 정보를 분리하기

다음 표는 예제에서만 사용하는 리틀엔디언 구조다. 새 제품에서는 바이트 배치, 이름, 태그, 파라미터 수, 버전 선택, 무결성 규칙을 개발자가 정의한다.

| 슬롯 상대 바이트 | PRD1 값 | 처리 |
|---|---|---|
| 0..3 | `PRD1` | 형식 식별 |
| 4..7 | 제품 ID와 칩 ID, 각각 16비트 | 제품 ID는 보드 파서가, 칩 ID는 공통 코드가 확인 |
| 8..15 | 버전과 시작 블록, 각각 32비트 | 시작 블록은 슬롯 기준 512바이트 단위 |
| 16..27 | 페이로드 길이, 적재 주소, 벡터 테이블 주소 | 크기와 RAM 범위 재검사 |
| 28..35 | 페이로드 CRC-32와 제품 플래그 | 예제에서 플래그 1만 허용하고 확정 이미지로 처리 |
| 36..39 | 헤더 CRC-32 | 앞의 36바이트만 계산 |

[부팅 정책 API](../include/kw/boot_policy.h)의 `struct kw_boot_image`는 RAM에서 쓰는 전달 구조다. 이 구조를 플래시에 직렬화할 필요가 없다. 제품의 별도 파라미터는 파서에서 쓰고, 실행에 필요한 값만 다음 원칙으로 채운다.

- `product_decode(slot, first, out)`은 슬롯 첫 블록의 512바이트와 0으로 초기화한 결과를 받는다. C 구조체를 복사할 때는 바이트 순서, 패딩, 크기와 필드 위치를 확인한다. 구조체가 맞지 않으면 원본에서 바이트 단위로 해석한다.
- 512바이트보다 긴 헤더나 별도 설정은 `medium_read(slot, block, 1, rom_blk)`로 읽는다. `first`와 `rom_blk`는 같은 버퍼다. 추가 읽기 전에 필요한 값을 복사하고 실패한 읽기의 데이터는 사용하지 않는다. 추가 블록 수와 범위를 먼저 제한한다.
- 매직이 다르면 `KW_RJ_MAGIC`, 매직이 맞지만 CRC가 틀리면 `KW_RJ_HDR_CRC` 등으로 구별한다. 성공은 0이며 거부 코드 `0x10..0x1B`만 보존된다. 다른 오류는 `KW_RJ_FLAGS`로 기록한다.
- 제품 종류가 많아도 최종 실행 역할은 슬롯 1·2의 BL1 또는 슬롯 3·4의 FW로 매핑한다. `cpu`, `chip`, `type`, `payload_block`, `payload_size`, `load_addr`, `entry`, `payload_crc`를 설정한다. 제품 버전과 호환 하한, 롤백 수준, 서명 길이, 보드 ID, 확정 여부는 제품의 실제 규칙을 반영한다. FW에 `min_bl1`이 있으면 ROM 직접 부팅은 거부된다.
- 페이로드는 1번 이후 블록에서 시작하며 마지막 블록은 512바이트로 패딩한다. CRC-32는 패딩을 제외한 원본 길이로 계산한다. 예제는 서명 블록이 없다. 공통 로더는 패딩한 페이로드와 서명 블록이 슬롯과 코드 RAM에 모두 들어가는지 확인한다.
- NOR 반복 주소 검사는 사용자 형식의 첫 블록 전체를 FNV-1a로 비교한다. 짝 주소의 값이 같으면 작은 NOR가 같은 데이터를 반복하는 경우로 간주해 거부한다. 두 위치에 동일한 첫 블록을 두지 않는다. 이 판정과 이미지 CRC는 서명 검증을 대신할 수 없다.

### 별도 블록에 양산 파라미터가 있는 경우

예를 들어 기존 제품은 매직이 없고 첫 블록에 12바이트 헤더, 두 번째 블록에 패널 설정, 네 번째 블록부터 프로그램을 둔다고 하자. 모델 7의 120·240Hz 설정만 허용하고 잘못된 설정이면 공장 이미지를 사용한다. 이 경우에도 양산 형식에 PRD1 필드를 추가할 필요가 없다.

3절에서 만든 `my_product` 보드의 `product.h`를 아래처럼 정한다. 이 예제는 두 레코드 모두 리틀엔디언이며 각 CRC는 해당 레코드의 앞 8바이트에 대한 값이다.

```c
#ifndef MY_PRODUCT_FORMAT_H
#define MY_PRODUCT_FORMAT_H
#include <stdint.h>
struct fixed_header { uint32_t size, checksum, control_crc; };
struct panel_config { uint32_t panel_id, refresh_hz, crc; };
#endif
```

다음은 `my_product/boot.c` 전체다. 슬롯 3에 제품 형식, 슬롯 4에 표준 KIMG가 들어 있다. 첫 블록을 로컬 변수에 보관한 다음 공용 버퍼로 다음 블록을 읽는 순서에 유의한다.

```c
#include <kw/boot_policy.h>
#include "product.h"

static uint32_t decode(uint32_t slot, const uint8_t first[512], struct kw_boot_image *out)
{
    struct fixed_header h;
    struct panel_config panel;
    memcpy(&h, first, sizeof(h));
    if (kw_crc32(first, 8) != h.control_crc)
        return KW_RJ_HDR_CRC;
    if (medium_read(slot, 1, 1, rom_blk))
        return KW_RJ_READ_HDR;
    memcpy(&panel, rom_blk, sizeof(panel));
    if (kw_crc32(rom_blk, 8) != panel.crc)
        return KW_RJ_HDR_CRC;
    if (panel.panel_id != 7 || (panel.refresh_hz != 120 && panel.refresh_hz != 240))
        return KW_RJ_IDENT;

    out->chip = 0x4b01;
    out->type = KW_IMG_TYPE_FW;
    out->cpu = 1;
    out->load_addr = out->entry = 0x10000000;
    out->payload_block = 3;
    out->payload_size = h.size;
    out->payload_crc = h.checksum;
    out->confirmed = 1;
    return 0;
}

void product_boot(uint32_t medium)
{
    if (medium == KW_MEDIUM_NOR)
        rom_try_custom(3, decode);
    rom_try_slot(4);
}
```

위 코드는 설정에 따라 부팅할 이미지를 고른다. 화면에 주사율을 적용하는 일은 펌웨어가 담당한다. 같은 보드에서 다른 설정을 허용하려면 `panel_config`와 조건만 제품 규칙에 맞추면 된다.

## 6. 별도 포팅이 필요한 경계

**제품용 헤더만 바꾸는 경우** 공통 `boot_share.h`와 KIMG 예약 필드를 손대지 않는다. KIMG의 예약 필드와 빈 패딩은 업데이트 시 초기화될 수 있다. 영구 설정은 제품이 소유하고 업데이트 도구가 보존하는 구역에 둔다. ROM이 읽은 값이 다음 단계로 자동 전달되지는 않는다. 다음 단계가 원본을 다시 읽거나 별도의 버전 있는 전달 규약을 합의한다.

**플래시 물리 배치가 다른 경우** 이 예제는 기존 4개 슬롯을 유지한다. NOR 슬롯 시작은 `0x00000`, `0x10000`, `0x20000`, `0x90000`이다. BL1은 각각 64 KiB, FW는 각각 448 KiB다. 파티션 위치·개수, 512바이트 비정렬 시작, 압축, 분할 적재 또는 다른 페이로드 검사 방식이 필요하면 다음 부분을 함께 검토한다.

| 검토 영역 | 파일과 항목 |
|---|---|
| 슬롯·매체 범위 | `include/kw/boot_share.h`의 슬롯 크기, NOR 상한, eMMC LBA 상하한 |
| 블록 매핑 | `subsys/storage/rom_medium.c`의 `slot_blk`, `slot_len`, eMMC 영역 매핑, 정적 검증, NOR 반복 주소 검사 |
| 독립적인 드라이버 경계 | `drivers/flash/spi_nor.c`, `subsys/emmc/mmc_core.c`의 주소·용량 검사 |
| 적재와 실행 | `subsys/boot/rom_image.c`의 `hdr_check()`, `load()`, `start()` 및 아키텍처별 점프 코드 |
| 실제 장치 | 칩의 `soc.dtsi`, 보드의 `board.dts`, 핀과 클록 훅, 해당 컨트롤러 드라이버 |

**공장 기록과 업데이트** 표준 BL1과 RTOS 업데이터는 PRD1을 해석하지 않는다. 같은 제품용 파서로 구성한 BL1은 PRD1을 실행할 수 있다. 두 경로에 같은 이미지를 쓰면 0x10000000에서 실행되는 페이로드는 BL1 아래 114,688바이트에 맞춘다. ROM으로만 실행할 때의 한도는 131,072바이트다. 특히 3번 공장 이미지가 표준 업데이트를 실행하면 4번 제품 슬롯을 비어 있거나 잘못된 슬롯으로 보고 덮어쓸 수 있다. 제품 슬롯 보호와 상태 기록, 전원 차단 시 복구를 포팅하기 전까지 해당 경로의 표준 업데이트를 비활성화한다. 예제의 UART 복구는 KIMG만 받는다.

**서명과 양산 검증** 파서가 원본 제품 헤더의 무결성을 검증해야 한다. 공통 서명 훅에 전달하는 정보는 변환한 이미지 필드다. KIMG의 매직·헤더 CRC와 제품 전용 파라미터가 그대로 포함되지 않는다. 서명 제품은 원본 헤더와 실행에 영향을 주는 필드까지 검증하는 제품별 구현이 필요하다. 이 예제의 CRC만으로는 발행자를 인증할 수 없다.

## 7. 포팅 완료 판정

1. 양산 도구로 만든 정상 이미지와 손상 이미지를 확보한다. 실제 출하 버전별로 기존 로더와 선택한 슬롯, 적재 주소, 페이로드와 진입점을 대조한다.
2. 매직 손상, 제품·칩 불일치, 상태값 오류, 범위 끝과 오버플로, 읽기 실패, 복구 요청, 전원 차단 후 재시작을 시험한다.
3. 공통 코드를 수정했다면 기본 보드의 ROM 바이트와 표준 부팅 시험을 다시 비교한다. `scripts/budget.txt`의 구성별 한도와 전체 8,192바이트 한도, 스택 1,024바이트를 확인한다.
4. 실제 보드에서 플래시 읽기, 워치독, UART, 공유 블록, 다음 단계의 업데이트와 복구까지 확인한다. 예제는 모의 칩에서 검증했으며 실제 양산 장치의 통과를 뜻하지 않는다.

## 8. 이번 변경의 확인 결과

Arm GCC 13.3.1로 기준 커밋 `744881a`와 작업 사본을 별도로 빌드했다. 기존 Cortex-M 보드 10종 각각에서 16,384바이트 `rom.bin`이 변경 전과 일치했다. 이 비교는 같은 컴파일러와 같은 설정을 사용했다.

| 대상 | 결과 | 확인 범위 |
|---|---|---|
| 호스트 | 75/75 | 진입점 선택과 잠금 정책 6개 사례, 시뮬레이션, 빌드 도구, 저장소 경계 검사, 폴더 단독 복사 후 빌드 |
| 기존 `ref_m0`, `ref_m0_n`, `ref_m0_r2` | 14/14, 15/15, 15/15 | 기계어 실행과 기존 부팅 순서 |
| 기존 `ref_m3` | 19/19 | QEMU의 C 시험 13개와 도구 검사 6개 |
| `direct_m0` | 8/8 | 유효한 BL1 두 개와 요청이 있어도 직접 부팅. UART에서 BL1 거부 후 펌웨어 수신 |
| 신규 `custom_m0` | 16/16 | 패커 출력에서 부팅, 거부 조건 14종, 공장 대체 부팅, 표준 탐색, UART 복구 |
| 5절 패널 설정 예제 | 별도 보드 5/5 | 120·240Hz 값은 슬롯 3, 30Hz 값과 두 레코드 각각의 CRC 오류는 슬롯 4 |

`custom_m0`의 ROM 사용량은 3,648바이트이며 `ref_m0_n`보다 804바이트 늘었다. 두 보드의 `.bss`는 528바이트로 같다. `direct_m0`의 ROM은 3,556바이트다. 이 값은 예제 구성에 한정된다. 실제 제품 이미지, 패널의 화면 갱신 타이밍, 실물 보드의 전기적 동작은 이 시험 범위에 들어가지 않는다.
