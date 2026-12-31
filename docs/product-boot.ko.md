# 제품별 ROM 직접 부팅과 선택적 BL1

제품이 부팅 순서를 결정한다. **BL1이 없는 제품은 ROM과 펌웨어만 빌드한다.** BL1 슬롯에 예전 이미지가 남아 있어도 실행하지 않는 구성과, 필요할 때만 BL1을 실행하는 구성을 분리했다. 아래 명령은 저장소 루트에서 실행한다. 예제는 모의 칩의 RAM과 SPI NOR만 사용한다.

| 제품 요구 | 선택할 ROM | BL1 빌드 | 부팅 결과 |
|---|---|---|---|
| 어떤 입력으로도 BL1을 실행하지 않음 | `direct_m0` | 필요 없음 | ROM → 제품 펌웨어 또는 공장 펌웨어. UART에서도 FW만 허용 |
| 평소에는 직접 실행하고 특정 리셋에서만 BL1 요청 | `custom_m0` | 요청할 때만 필요 | ROM → 제품 펌웨어 또는 ROM → 지정한 BL1 → 제품 펌웨어 |
| 기존 표준 KIMG 배치와 정책 유지 | 기존 기준 보드 | 해당 제품 구성에 따름 | 부트 계약 1.0의 표준 순서 |

제품 코드의 진입점은 [ROM main.c](../kw-rom/boards/custom_m0/main.c)와 [BL1 main.c](../kw-bl1/boards/custom_m0/main.c)다. 각 단계에서 `KW_BOARD_MAIN`과 `board_boot_policy`를 독립적으로 선택한다. ROM의 결정은 [ROM 포팅 가이드](../kw-rom/doc/custom-boot.ko.md), 로더를 채택한 경우의 세부 절차는 [BL1 포팅 가이드](../kw-bl1/doc/product-boot.ko.md)를 따른다.

## 1. BL1 없이 실행하기

CMake, Ninja, Python 3, Arm GCC와 objcopy가 필요하다. `direct_m0`는 [보드 헤더](../kw-rom/boards/direct_m0/kw_board.h)에 `PRODUCT_FW_ONLY`를 정의하고 같은 제품 파서와 진입점을 상속한다.

```sh
(cd kw-rom && cmake --preset direct_m0 && cmake --build --preset direct_m0 -j2 && ctest --preset direct_m0 -j1 --output-on-failure)
python3 -B chain-test/product_chain.py --direct-only \
  --rom kw-rom/build/direct_m0/rom.bin --pack kw-rom/boards/custom_m0/pack.py
```

이 명령은 BL1 폴더를 쓰지 않는다. `chain-test`는 모의 Cortex-M0용 시험 펌웨어를 만들고 그 페이로드로 제품 이미지와 공장 KIMG를 만든다. 제품 이미지만 있는 경우, 1·2번 슬롯 요청, 손상된 헤더와 페이로드, 표준 KIMG 직접 부팅, UART에서 BL1을 거부한 다음 FW 수신까지 확인한다. 직접 실행하는 KIMG는 `min_bl1=0`이어야 한다. 클록 설정과 칩 보정 등 생략한 단계의 작업이 필요한 제품은 초기화 책임을 ROM과 펌웨어 사이에 배분한다.

## 2. 같은 플래시에서 부팅 경로 선택하기

```sh
(cd kw-rom && cmake --preset custom_m0 && cmake --build --preset custom_m0 -j2)
(cd kw-bl1 && cmake --preset custom_m0 && cmake --build --preset custom_m0 -j2)
python3 -B chain-test/product_chain.py --rom kw-rom/build/custom_m0/rom.bin \
  --bl1 kw-bl1/build/custom_m0/bl1.img --pack kw-bl1/boards/custom_m0/pack.py
```

`--bl1`을 생략하고 ROM의 패커를 지정하면 BL1이 설치되지 않은 상태도 시험할 수 있다. 1절 명령에 `--bl1 kw-bl1/build/custom_m0/bl1.img`를 추가하면 유효한 BL1 두 개가 남은 상태에서 직접 실행만 허용하는지 확인한다.

| 입력과 플래시 상태 | `custom_m0`에서 실행되는 경로 |
|---|---|
| 유효한 PRD1, BL1 요청 없음 | 4번 제품으로 직접 진입한다. 1·2번에 더 높은 버전이 있어도 동일하다 |
| 유효한 KRQ1 요청의 하위 두 비트가 1 또는 2 | 두 BL1의 상태를 진단하고 요청한 슬롯을 먼저 실행한다. 요청은 한 번 사용하면 지워진다 |
| 요청한 BL1이 없거나 CRC 오류, PRD1 정상 | 다른 BL1을 실행하지 않고 제품으로 바로 간다 |
| PRD1 매직 일치, 헤더·제품·주소 또는 페이로드 검사 실패 | 3번 공장 KIMG를 시도한다. 이마저 실패하면 제품의 복구 절차로 돌아간다 |
| 매직이 다르거나 깨짐 | 표준 KIMG 순서로 돌아간다. 이때는 BL1도 후보가 된다. 이 경로까지 금지하려면 `direct_m0`를 선택한다 |

`KRQ1`은 웜 리셋에서 사용하는 공유 RAM의 요청이다. 유효한 매직과 명령의 비트 반전값이 필요하다. 요청을 처리하기 위해 플래시를 바꾸지 않는다. 표준 KIMG의 시험 부팅은 별도로 시도 횟수를 기록할 수 있다. 형식과 요청 비트는 [부트 계약](boot-contract.md) 5.3절을 참고한다.

## 3. 양산 이미지의 경계

| NOR 주소 | 예제 내용 | 포팅 시 결정할 것 |
|---|---|---|
| `0x00000`, `0x10000` | 선택적인 BL1 슬롯 1·2 | 생략하면 비워 둬도 된다. 파티션을 재활용하려면 드라이버의 범위 검사와 후속 단계도 함께 바꾼다 |
| `0x20000` | 슬롯 3, 공장 KIMG | 제품 오류 시 허용할 복구 버전과 권한 |
| `0x90000` | 슬롯 4, PRD1 | 헤더, 파라미터와 상태, 무결성 및 인증, 펌웨어 위치 |
| `0x90400` | 예제의 실제 페이로드 | `--block 2`일 때의 위치다. 제품에서 결정한다 |

PRD1은 기존 양산 파일을 제공받기 전 쓸 수 있는 예제다. 제품은 원래 레이아웃을 유지하고 두 단계의 `product.h`와 `boot.c`에 해석을 구현한다. 디스크의 구조체를 공통 로더가 강제하지 않는다. 두 프로젝트는 소스나 헤더를 공유하지 않는다. 같은 제품을 두 경로에서 실행하려면 패커 출력이 일치하고 메모리 조건을 모두 만족해야 한다. 예제의 128 KiB 코드 RAM 중 BL1이 실행될 때는 마지막 16 KiB를 사용하므로 두 경로 공용 페이로드 상한은 112 KiB다. 직접 경로만 쓰면 128 KiB까지 가능하다. CRC는 오류 검출용이다. 서명이나 제품별 잠금 정책은 별도로 구현한다.

## 4. 실제 KW-RTOS 셸로 확인하기

Cortex-M0 기준 칩과 RTOS의 동명 보드는 주변 장치 주소와 클록이 다르다. 실제 `boot_shell` 시험에는 일치하는 듀얼 Cortex-M3 기준 칩 `0x4B03`과 SPI NOR 보드 `ref_m3_n`을 사용한다. [재현 스크립트](examples/product_m3.py)는 지정한 외장 작업 폴더 아래에 새 사본을 만들고 보드 전용 파일을 포팅한다. 원본과 기존 빌드 디렉터리를 유지한다. `TMPDIR`과 캐시가 외장 볼륨에 설정된 환경에서 실행한다.

```sh
python3 -B docs/examples/product_m3.py --out "$TMPDIR"
python3 -B docs/examples/product_m3.py --out "$TMPDIR" --with-bl1
```

첫 명령은 ROM과 RTOS만 빌드한다. 두 번째는 선택형 ROM과 BL1, RTOS를 빌드하고 양쪽 패커가 같은 PRD1 파일을 만드는지 확인한다. 생성된 `product-m3-…` 아래에서 두 보드의 `boards/custom_m3`와 페이로드를 확인할 수 있다. 시뮬레이터는 두 코어가 온라인이 된 뒤 UART로 `boot`와 `update status`를 입력한다. `boot`의 `path   direct` 또는 `path   BL1 v1`, 4번 제품 슬롯, CRC가 손상됐을 때 3번 복구 슬롯을 검증한다. [완성 파일로만 실행하는 시험](../chain-test/product_shell.py)도 제공한다.

**업데이트 주의 사항** 표준 업데이터는 KIMG를 검사하므로 정상 PRD1도 `4 fw invalid v0 0 running`으로 표시할 수 있다. 현재 실행 경로는 `boot`로 확인한다. 표준 업데이터가 4번을 재사용하지 않도록 예제에서는 제품과 공장 펌웨어 모두에 다음 DTS 설정을 적용했다.

```dts
&nor0 {
    partitions {
        partition@90000 { read-only; };
    };
};
```

시뮬레이터에서 일반·강제 업데이트와 슬롯 취소가 각각 `KW_EPERM`으로 끝나고 NOR 내용이 변하지 않아야 통과한다. 이 설정은 4번 슬롯 업데이트도 막는다. PRD1을 현장에서 갱신하려면 별도의 형식 인식과 설치·확정·전원 차단 복구 절차를 포팅한 뒤 쓰기를 허용한다. 기준 RTOS 보드의 설정은 그대로 유지한다.

## 5. 검증 범위

Cortex-M0는 실제 ROM과 BL1 기계어에 시험용 펌웨어를 연결했다. Cortex-M3는 실제 RTOS 펌웨어의 UART 응답을 모의 칩에서 확인했다. 두 시험 모두 실물 플래시 기록, 전원 차단 특성, 제품 키나 실제 고객 양산 파일의 검증을 대신하지 않는다.
