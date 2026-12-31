# BL1을 선택하는 제품의 포팅 가이드

BL1을 쓸지는 ROM에서 결정한다. ROM이 펌웨어로 바로 점프하는 제품은 BL1 빌드, BL1 이미지, BL1용 플래시 기록이 필요 없다. 이때 클록, 칩별 보정, 시험 부팅 기록 등 BL1에 맡겼던 기능 중 필요한 것을 ROM이나 펌웨어로 옮긴다. 표준 KIMG 펌웨어의 `min_bl1`이 0보다 크면 ROM은 직접 부팅을 거부한다.

이 문서는 BL1을 거치는 경로를 제품이 선택했을 때 사용한다. 기준 보드는 부트 계약 1.0을 유지한다. [custom_m0](../boards/custom_m0/)는 Cortex-M0, SPI NOR, UART를 사용한 포팅 예제다. `PRD1`은 예제로 만든 형식이다. 제품 개발자는 기존 양산 헤더를 그대로 정의하고 양산 도구를 계속 쓸 수 있다.

## 어디를 수정하는가

| 바꿀 내용 | 제품이 관리하는 파일과 함수 |
|---|---|
| 초기 진입, 잠금 조건, 클록, 재시도, 복구, 종료 | [main.c](../boards/custom_m0/main.c)의 `bl1_main(share, magic)` |
| 저장된 필드 폭, 엔디언, 파라미터 해석 | [product.h](../boards/custom_m0/product.h), 기존 제품 헤더 |
| 모델과 버전 호환, 메타데이터 검증, 주소 변환 | [boot.c](../boards/custom_m0/boot.c)의 `decode_product` |
| 펌웨어 선택 순서와 실패 시 대체 경로 | 같은 파일의 `product_boot`, [kw_board.h](../boards/custom_m0/kw_board.h)의 `board_boot_policy` |
| 보드별 초기화와 칩별 보정, UART 허가 | `kw_board.h` 또는 `kw_soc.h`의 훅, [하드웨어 포팅 안내](GUIDE.md) |
| NOR, eMMC, UART, 핀과 주파수 | [board.dts](../boards/custom_m0/board.dts), SoC의 DTSI, [드라이버](drivers.md) |
| 어떤 파일을 넣을지, 어떤 설정을 상속할지 | [board.cmake](../boards/custom_m0/board.cmake) |
| 실제 기록 파일 생성 | 기존 생산용 프로그램 또는 예제 [pack.py](../boards/custom_m0/pack.py) |

## 기존 제품을 옮기는 순서

1. 자기 보드 폴더를 만든다. 같은 하드웨어로 시작한다면 `boards/custom_m0`를 `boards/my_product`로 복사하고 헤더 가드를 바꾼다. `board.cmake`에서 보드 계층과 파일 목록을 결정한다.

```cmake
set(KW_BOARD_BASE ref_m0_n)
set(KW_BOARD_MAIN main.c)
set(KW_BOARD_SOURCES boot.c)
```

2. `KW_BOARD_MAIN`은 보드 폴더 안의 C 파일 하나다. 가장 가까운 보드의 지정이 우선한다. 같은 파일을 `KW_BOARD_SOURCES`에 다시 넣지 않는다. `KW_BOARD_MAIN`이 상속 계층 어디에도 없으면 표준 진입점을 쓴다. 기존 KIMG 순서를 쓰려면 `board_boot_policy` 정의와 `boot.c` 등록을 빼면 된다. 두 선택은 독립적이다.
3. `main.c`에서 초기화 순서를 결정한다. 어셈블리 시작 코드가 레지스터 r0, r1로 받은 인계 주소와 매직을 그대로 전달한다. 표준 인계가 필요하면 `bl1_boot_prepare`를 한 번 호출한다. 클록을 제품이 직접 관리하면 대신 `bl1_boot_attach`를 부른 뒤 자체 초기화를 한다. KW의 SoC 보정과 클록 설정을 나중에 실행하려면 `bl1_start_clock`을 호출한다. 두 초기화 방법을 겹쳐 쓰면 일회성 워치독 힌트가 사라진다.
4. 매체를 열기 전 잠금 상태를 판정한다. 아래 코드는 보드가 정의한 `product_locked()`, `product_locked_mode()`를 사용하는 예다. 잠금 모드는 복귀하지 않도록 구현한다. 정상 경로는 NOR, 허가된 UART, ROM 복귀 순서다. 실제 예제 [main.c](../boards/custom_m0/main.c)는 재시도와 시험 부팅 실패까지 다룬다.

```c
#include <kw/bl1_main.h>

void bl1_main(uint32_t share, uint32_t magic)
{
    bl1_boot_attach(share, magic);
    if (product_locked())
        product_locked_mode();
    bl1_start_clock();
    bl1_scan_medium(KW_MEDIUM_NOR);
    bl1_try_recovery();
    if (SHARE->bl1_how == 2u)
        bl1_fault();
    bl1_request_rom_recovery();
}
```

`bl1_boot_attach`는 공유 블록 버전과 CRC를 검사하고 이번 시작의 워치독 초 값을 소비한다. 상위 펌웨어 비트는 남긴다. 더 새로운 계약이면 원본 블록을 건드리지 않고 내부 대체 블록을 사용한다. 자체 인계 규약을 쓰는 제품은 이 서비스들도 생략할 수 있다. 이 경우 KW 공통 적재기를 부르기 전에 호환되는 공유 블록과 칩 정보를 준비해야 한다. `bl1_main`은 반환하지 않는다.

`bl1_scan_medium`은 저장 매체를 열고 보드 정책을 호출한다. 실패해 돌아오면 매체를 닫는다. `bl1_try_recovery`는 UART 설정과 `soc_stream_allowed()`를 검사한다. 허용되지 않거나 사용할 수 없으면 `KW_RJ_NONE`을 반환한다. 이 훅의 기본값은 허용이다. 제품의 잠금 조건은 보드가 직접 정의한다. `bl1_request_rom_recovery`는 유효한 요청의 펌웨어 비트를 보존하고 복구 요청을 기록한 뒤 재설정한다.

## 제품 이미지와 부팅 정책

[공개 API](../include/kw/boot_policy.h)의 `struct kw_boot_image`는 RAM에서만 쓰는 값이다. 플래시에는 기존 헤더를 그대로 둔다. `bl1_try_custom(4, decode_product)`는 첫 512바이트와 0으로 초기화된 결과 구조체를 디코더에 전달한다. 원본 검증을 마친 후 CPU, 칩, 필요하면 보드 ID, 버전, 적재 주소, 벡터 테이블 주소, 슬롯 내 0보다 큰 바이트 오프셋, 실제 길이, CRC, 확정 여부를 채운다. `entry`는 첫 두 워드가 MSP와 리셋 핸들러인 벡터 테이블 주소다.

- 추가 파라미터는 `bl1_read_bytes(slot, offset, dst, length)`로 읽는다. 3번과 4번 슬롯만 허용하며 시작과 끝이 512바이트 경계를 걸쳐도 된다. 읽기 전에 전체 길이를 확인한다. 성공은 0이다. `first`는 다음 읽기에서 덮일 수 있으므로 필요한 부분만 먼저 복사한다. 버퍼는 호출자가 제공한다.
- [별도 제품 시험](../tests/tools/test_board_main.py)의 `RECORD_C`는 509번째 바이트부터 두 블록에 걸친 17바이트 레코드를 해석한다. 페이로드 시작은 526, 1023 또는 슬롯 끝에서 실제 길이만큼 앞이다. 끝을 1바이트 넘는 값과 덧셈이 넘치는 값은 거부한다.
- 성공하면 0, 실패하면 헤더 거부 코드 `0x10..0x1B`를 돌려준다. `KW_RJ_MAGIC`은 예제에서 다른 형식을 시도해도 된다는 의미다. 올바른 매직에서 CRC나 제품 ID가 틀리면 공장 펌웨어만 시도한다. 손상된 헤더가 다른 형식으로 해석되면 안 되는 제품은 알 수 없는 매직도 거부한다.
- `bl1_try_slot(3)`은 표준 KIMG 한 개, `bl1_boot_default()`는 표준 KIMG 두 개를 검사한다. 예제는 4번 PRD1이 유효하면 바로 실행하고, 판독 또는 검증이 실패하면 3번 공장 KIMG를 시도한다. 매직이 다르면 표준 KIMG 순위와 시험 횟수를 적용한다. 이전 ROM이 기록한 1·2번 슬롯의 진단 값은 유지한다.
- 사용자 형식의 `confirmed`는 0 또는 1이다. 사용자 경로는 KIMG의 시험 횟수를 읽거나 기록하지 않는다. `bl1_try_slot`으로 표준 시험 이미지를 명시적으로 선택하면 해당 KIMG의 시도 기록은 갱신된다. 기존 업데이터가 제품 슬롯을 빈 슬롯으로 오인하지 않도록 업데이트 대상과 상태 기록 위치도 함께 포팅한다.

## 공통 검사와 한계

공통 로더는 CPU와 칩·보드, 버전 하한, 슬롯 범위, BL1 아래의 코드 RAM, 벡터 위치, 적재한 페이로드의 CRC를 확인한다. NOR 반복 주소 검사는 첫 블록을 비교하므로 해당 제품의 배치와 미러 위치에 같은 블록을 복제하는 설계를 검토해야 한다. 예제에서 4번 슬롯은 NOR `0x90000`, 페이로드는 기본 `0x90400`, 실행 RAM은 `0x10000000`부터 `0x1001BFFF`까지다. 실행 중인 BL1 영역을 제외한 크기는 114,688바이트다.

사용자 형식은 지정한 오프셋부터 정확히 `payload_size`바이트, 이어서 `sig_size`바이트를 읽는다. KIMG의 512바이트 패딩 규칙은 표준 KIMG에만 적용한다. 서명 처리를 켰다면 `bl1_sig_check`가 받는 헤더는 공통 필드로 변환된 값이다. 원본 헤더도 인증해야 하는 제품은 디코더에서 그 바이트를 유지하고 제품 검증 정책에 포함한다. CRC만으로는 출처를 확인할 수 없다. 서명을 필수로 하는 보드에서는 서명이 없는 예제 PRD1을 허용하지 않는다.

플래시 파티션까지 바꾸면 `include/kw/boot_share.h`의 크기, `subsys/storage/bl1_medium.c`의 위치·한도·미러 판정, NOR와 eMMC 드라이버의 독립 범위 검사, 생산 도구와 다음 단계의 배치를 함께 맞춘다. 로더 자체의 위치를 바꾸면 링커 스크립트와 `KW_BL1_BASE`까지 확인한다. 이 API는 기존 슬롯 안에서 형식을 바꾸는 용도다. 별도 쓰기 규약이나 압축 해제기는 제품이 구현한다.

## 빌드와 검증

이 프로젝트 루트에서 실행한다. CMake, Ninja, Python 3, Arm GCC가 필요하다. Make를 쓰면 프리셋 이름에 `-make`를 붙인다.

```sh
cmake --preset custom_m0
cmake --build --preset custom_m0 -j2
ctest --preset custom_m0 -j1 --output-on-failure
python3 -B tests/tools/test_board_main.py -v
```

`build/custom_m0/bl1.img`는 ROM이 실행할 BL1 자체를 KIMG로 포장한 파일이다. 다음 명령은 BL1에서 실행할 제품 펌웨어를 만든다. 입력은 해당 보드의 벡터 테이블로 시작하는 원시 바이너리다. 이 명령은 저장 장치에 쓰지 않는다.

```sh
python3 -B boards/custom_m0/pack.py firmware.bin build/custom_m0/firmware.prd --version 7 --block 2
```

새 보드에 프리셋이 없으면 아래 명령을 쓴다. `gen/devicetree_facts.h`와 실제 회로를 대조한 뒤 디바이스 트리 기준값과 해당 보드의 시험을 등록한다.

```sh
cmake -S . -B build/my_product -G Ninja -DKW_BOARD=my_product \
  -DCMAKE_TOOLCHAIN_FILE=cmake/toolchain/arm-none-eabi.cmake
cmake --build build/my_product --target image -j2
```
