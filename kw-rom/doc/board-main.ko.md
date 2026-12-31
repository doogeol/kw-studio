# 보드에서 직접 작성하는 rom_main()

**부팅과 잠금 시나리오는 [보드의 main.c](../boards/custom_m0/main.c)에서 작성한다.** `KW_BOARD_MAIN`을 지정하면 리셋 코드가 보드의 `rom_main()`을 직접 호출한다. 공통 부팅 루프나 플래시 탐색이 먼저 실행되지 않는다. 기존 보드에는 이 설정이 없으므로 기존 진입점이 그대로 빌드된다.

## 1. 제품이 맡을 범위 선택하기

| 원하는 범위 | 보드 설정 | 직접 작성할 코드 |
|---|---|---|
| 표준 부팅 그대로 사용 | 두 설정 모두 생략 | 하드웨어 포팅만 수행 |
| 열린 매체 안의 이미지 형식과 순서만 변경 | `kw_board.h`에 `board_boot_policy` 정의 | [boot.c](../boards/custom_m0/boot.c)의 파서와 슬롯 정책 |
| 초기화, 잠금 판정, 매체 선택, 복구, 재시도까지 제어 | `board.cmake`에 `KW_BOARD_MAIN` 지정 | `main.c`의 `void rom_main(void)` |
| 진입점과 플래시 형식을 모두 변경 | 두 설정 함께 사용 | [custom_m0](../boards/custom_m0/)의 `main.c`, `boot.c`, `product.h` 참고 |

마지막 두 경우에는 공통 부트 서비스를 하나도 호출하지 않고 제품 코드를 실행할 수 있다. 리셋 벡터, 코어 구분과 보조 코어 대기, RAM 준비와 BSS 초기화, 공통 예외 처리, ROM 끝 레코드는 기존 아키텍처에 남는다. 코어 0이 ROM 스택에서 인터럽트를 마스킹한 상태로 진입한다. `rom_main()`은 반환하지 않는다.

## 2. 진입점만 교체하기

`boards/my_product/board.cmake`에 아래 두 줄을 넣는다. 같은 폴더에 `main.c`를 만든다. 이 예제는 기존 NOR 전용 보드의 장치 설정을 상속한다.

```cmake
set(KW_BOARD_BASE ref_m0_n)
set(KW_BOARD_MAIN main.c)
```

`KW_BOARD_MAIN`에는 보드 폴더 안의 C 파일 이름 하나만 지정한다. `KW_BOARD_SOURCES`에는 그 밖의 제품 소스만 넣는다. 파생 보드가 자기 진입점을 지정하면 기반 보드의 진입점은 제외된다. 생략하면 가장 가까운 기반 보드의 진입점을 상속한다. 지정한 파일이 없으면 구성 단계에서 실패한다.

아래 예제는 NOR를 한 번 검사하고 실패하면 제품이 선택한 방식으로 리셋한다. UART 복구와 재시도는 자동으로 실행되지 않는다.

```c
#include <kw/rom_main.h>

void rom_main(void)
{
    soc_early_init();
    rom_boot_prepare();
    rom_scan_medium(KW_MEDIUM_NOR);
    rom_fault();
}
```

`kw-rom`에서 빌드한 뒤 링크 맵으로 진입점의 소유자를 확인할 수 있다.

```sh
cmake -S . -B build/my_product -G Ninja -DKW_BOARD=my_product \
  -DCMAKE_TOOLCHAIN_FILE=cmake/toolchain/arm-none-eabi.cmake
cmake --build build/my_product --target rom_bin -j2
grep -A1 '^ .text.rom_main' build/my_product/rom.map
```

마지막 출력에 `boards/my_product/main.c.obj`가 나타난다. 같은 방식으로 예제 보드는 `boards/custom_m0/main.c.obj`, 기본 보드는 `subsys/boot/rom_main.c.obj`가 나타난다.

## 3. 제품별 잠금과 복구

잠금 상태의 저장 위치, 판정 조건, 잠겼을 때 허용할 동작은 제품이 정한다. 아래는 제품의 기존 함수 `product_is_locked()`와 `product_locked_mode()`를 연결하는 예다. 두 함수는 제품에서 구현한다. 잠금 상태를 읽지 못했을 때의 동작도 그 구현에서 정한다.

```c
#include <kw/rom_main.h>
#include "product.h"

void rom_main(void)
{
    soc_early_init();
    rom_boot_prepare();

    if (product_is_locked()) {
        product_locked_mode();
        rom_fault();  /* 잠금 처리에서 돌아와도 일반 부팅으로 넘어가지 않는다. */
    }

    if (rom_req & KW_REQ_RECOVERY) {
        if (rom_try_recovery() == KW_RJ_NONE)
            SHARE->flags |= KW_INFO_F_RECOVERY;
    }
    rom_scan_medium(KW_MEDIUM_NOR);
    rom_fault();
}
```

이 예제는 잠금 상태에서 일반 부팅과 UART 복구를 모두 건너뛴다. 잠금 처리가 반환하면 리셋하므로 계속 잠긴 제품에서는 리셋이 반복될 수 있다. 실제 제품에서는 워치독과 대기 전력, 재시작 조건에 맞춰 정지·제한 운용·재시도 중 적합한 동작을 구현한다. 출하용 잠금 값을 쓰거나 OTP를 변경하는 기능은 예제에 없다.

[실행 가능한 진입점 시험](../tests/tools/test_board_main.py)은 모의 레지스터로 잠금 상태와 UART 허용 여부를 분리한다. 잠겼을 때 복구 요청을 넣어도 eMMC 명령, NOR 명령, UART 접근이 모두 없는지 확인한다. 잠금이 풀린 경우에는 제품이 UART를 먼저 선택하고, SoC가 UART를 허용하지 않으면 NOR로 진행한다.

## 4. 필요한 서비스만 호출하기

| 서비스 | 호출 시점과 결과 |
|---|---|
| `soc_early_init()` | 제품의 클록과 핀 등 초기 하드웨어 설정. 보드 진입점이 호출 시점을 정한다 |
| `rom_boot_prepare()` | 표준 KW 인계를 사용한다면 SoC 초기화 후, 매체 접근 전에 한 번 호출한다. 공유 정보 초기화와 일회성 요청 소비를 수행한다 |
| `rom_req` | 소비한 요청의 하위 16비트다. 준비 후 제품이 우선순위와 재시도 정책을 정한다 |
| `rom_scan_medium(medium)` | eMMC 부트 영역, eMMC 사용자 영역, NOR 중 하나를 시도한다. 실패하면 매체를 닫고 돌아온다. UART 번호와 잘못된 번호는 받지 않는다 |
| `rom_try_fw_recovery()` | 같은 UART 허가를 검사하고 펌웨어 KIMG만 받는다. BL1은 `KW_RJ_TYPE`으로 거부한다 |
| `rom_try_recovery()` | 표준 KIMG UART 수신을 한 번 시도한다. 빌드에 UART가 없거나 SoC가 금지하면 접근 없이 `KW_RJ_NONE`, 수신 거부 시 거부 코드를 반환한다 |
| `board_fail_signal()` | 실패 표시를 제품이 원하는 시점에 호출한다 |
| `rom_fault()` | 실패 표시 후 리셋을 요청하고 반환하지 않는다 |

API 선언은 [kw/rom_main.h](../include/kw/rom_main.h)에 있다. 기존 양산 코드가 자체 인계 규약을 쓴다면 `rom_boot_prepare()`를 생략할 수 있다. 이때는 표준 공유 블록 초기화와 일회성 요청 소비도 일어나지 않는다. KW 표준 로더나 BL1을 그대로 호출하려면 해당 인계 규약을 지켜야 한다. 전용 플래시 헤더를 함께 쓰는 방법은 [제품 포팅 가이드](custom-boot.ko.md)를 참고한다.

## 5. 확인하기

```sh
python3 -B tests/tools/test_board_main.py -v
cmake --preset custom_m0
cmake --build --preset custom_m0 -j2
ctest --preset custom_m0 --output-on-failure
```

첫 명령은 실제 Cortex-M0 기계어를 시뮬레이터에서 실행해 진입점 상속과 교체, 잠금 시 매체 접근 차단, UART 우선 실행과 금지, UART가 없는 보드를 확인한다. 지정 파일이 없을 때의 구성 오류도 검사한다. 마지막 명령은 제품 헤더와 실제 예제의 전체 부팅 흐름을 확인한다.
