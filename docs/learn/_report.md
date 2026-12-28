# 교재 작성과 실행 검증 기록

2026년 12월 27일 · [과정 지도](README.md) · [API 빠른 찾기](cheatsheet.md) · [자동 검사기](examples/run_all.py)

**5단계, 16강, 풀이가 있는 연습 47문제**를 작성했다. 예제 16개를 처음부터 빌드했다. 00강은 두 보드에서 실행해 총 17건이다. 제품 소스와 기존 문서는 수정하지 않았다. 네트워크와 추가 설치 없이 진행했다.

## 무엇을 실행했나

각 번호의 링크는 실행 당시의 표준 출력이다. 소스와 빌드 설정은 같은 폴더에 있다.

| 단계 | 실습 | 실행 환경 | 관측 결과 |
|---|---|---|---|
| [0](level0.md) | [00 첫 응용](examples/00-hello/expected.txt) | QEMU와 kwemu | 두 보드에서 같은 한국어 문장과 추가 인자 수 0 |
| [1](level1.md) | [11 스레드](examples/11-threads/expected.txt) | QEMU | 측정이 먼저 실행됐고 20틱 대기와 스택 여유 검사 통과 |
| 1 | [12 세마포어와 뮤텍스](examples/12-inheritance/expected.txt) | QEMU | 쓰기 우선순위 4 → 1 → 4, 읽은 값 25 |
| 1 | [13 메시지와 타이머](examples/13-samples/expected.txt) | QEMU | 콜백 3회, 큐에 2건, 이벤트 비트 3 |
| [2](level2.md) | [21 콘솔과 보드](examples/21-uart/expected.txt) | QEMU | 오버레이 적용 후 57,600bit/s |
| 2 | [22 I2C와 DMA](examples/22-transfer/expected.txt) | QEMU와 실습용 모델 | 01 2c를 읽고 복사한 값 300 |
| 2 | [23 SPI와 파일](examples/23-storage/expected.txt) | QEMU와 SPI·eMMC 모델 | NOR 읽기, 동기화 전후 재마운트에서 A와 B |
| 2 | [24 셸과 힙](examples/24-shell/expected.txt) | QEMU | 명령을 실행한 뒤 할당 블록 0개, 해당 로그 1건 |
| [3](level3.md) | [31 보드 이식과 드라이버](examples/31-clock/expected.txt) | 파생 보드 `learn_m3`, QEMU | 클록 2MHz, 초과 해제 거절. 이식 검사 완료 72개, 제외 59개 |
| 3 | [32 모듈](examples/32-module/expected.txt) | QEMU | 빌드한 `score.kwm`을 적재해 종료 코드 42와 메모리 회수 확인 |
| 3 | [33 SMP와 비용](examples/33-smp/expected.txt) | kwemu 두 코어 | 합계 32, 대기 5틱. 적재 크기 10,584바이트, RAM 5,564바이트 |
| 3 | [34 폴트](examples/34-fault/expected.txt) | QEMU | UsageFault의 PC와 [예외를 낸 명령](examples/34-fault/main.c#L14)의 주소 일치 |
| [4](level4.md) | [40 문맥 전환](examples/40-switch/expected.txt) | QEMU | 차단 → 준비 → 실행 → 종료 순서 확인 |
| 4 | [41 인터럽트 지연](examples/41-irq/expected.txt) | kwemu 한 코어, `cycles` | 같은 선에서 49사이클과 305사이클 |
| 4 | [42 저장 가드](examples/42-guard/expected.txt) | QEMU, RAM 디스크 | 입구 오류 −3, 최종 오류 −20, 쓰기 차단 뒤 읽기 성공 |
| 4 | [43 부트 체인](examples/43-chain/expected.txt) | `chain-test`의 `ref_m3` | 정상·직접·시험 확정·멈춤 복귀·설치 중 정전까지 5건 통과. 정전 조건 30개 |

### 재현과 대조

macOS, Python 3.12.4, CMake 3.30.1, Make 3.81, Arm GCC 13.3.1, QEMU 11.2.0을 썼다. 예제 하나씩 순서대로 검사하며 빌드당 동시 작업은 2개다. 저장소 맨 위에서 실행했다.

```sh
python3 docs/learn/examples/run_all.py
```

빌드 결과물을 비운 뒤 실행한 전체 기록이다.

```text
00-hello (qemu_m3) … 통과
00-hello (emu_m3) … 통과
11-threads (qemu_m3) … 통과
12-inheritance (qemu_m3) … 통과
13-samples (qemu_m3) … 통과
21-uart (qemu_m3) … 통과
22-transfer (qemu_m3) … 통과
23-storage (qemu_m3) … 통과
24-shell (qemu_m3) … 통과
31-clock (learn_m3) … 통과
32-module (qemu_m3) … 통과
33-smp (emu_m3) … 통과
34-fault (qemu_m3) … 통과
40-switch (qemu_m3) … 통과
41-irq (emu_m3_s) … 통과
42-guard (qemu_m3) … 통과
43-chain (ref_m3) … 통과
통과 17건, 실패 0건
```

- 각 응용의 종료 코드와 `expected.txt`를 확인했다. CRLF를 LF로 맞췄다. 43강만 [시험기](../../chain-test/run.py)가 붙이는 CPU 소요 시간을 비교에서 뺐다. 예상 파일과 교재에는 실제 실행 시간을 남겼다.
- 0~4단계의 셸 명령 블록 21개를 그대로 실행해 교재에 실은 부분과 대조했다. 이식 검사, 모듈이 가져온 함수, 크기 표, 예외 위치와 역어셈블 결과도 확인했다. 이 추가 진단은 `run_all.py`의 출력 비교와 별도로 실행했다.
- 비교기가 차이를 잡는지 보려고 00강의 예상 출력에 한 줄을 더했다. 두 보드 모두 차이를 보고하고 검사기가 1로 끝났다. 원본을 복원한 뒤 두 건 모두 통과했다.
- 별도 사본에서 앱 이름 변경, 화면 우선순위 변경, 뮤텍스 해제 뒤 신호 보내기, 선점 잠금 제거도 시험했다. 12강은 우선순위 상속이 사라지고 40강은 준비 상태를 읽기 전에 상대가 끝났다. 이 두 변형에서는 바뀐 조건에 맞춰 종료 검사도 고쳤다.
- API는 [공개 헤더](../../kw-rtos/include/kw/)와 빌드가 생성한 클래스·장치 헤더에서 확인했다. 커널 내부 함수와 빌드 명령은 해당 구현과 빌드 규칙을 대조했다.

## 실제로 확인하지 못한 범위

- 실물 보드와 기준 칩은 없다. UART 전기 신호, 센서와 DMA 하드웨어, 캐시 일관성, 클록 핀, 실물에서의 최악 지연과 스택 한계는 알 수 없다. 22강은 복사기 모델 안에서 CPU가 바이트를 옮긴다.
- 23강은 열린 파일의 미확정 상태를 버리는 재마운트 실험이다. 42강은 RAM 디스크의 크기 정보에만 오류를 넣었다. 43강은 설치 쓰기의 일부만 남긴 매체를 복원했다. 실제 전압 강하와 물리 매체의 손상은 재현하지 않았다.
- 43강은 시험 요청의 10초 값과 리셋 뒤 선택을 확인했다. 실제 워치독의 만료 동작은 시험하지 못했다. 정상 펌웨어는 직접 빌드했고, 멈춤과 설치 중 정전에는 시험기가 만든 짧은 장애 이미지도 사용했다. 전체 가능한 시나리오 중 교재에 적은 다섯 개만 실행했다.
- 이 컴퓨터에서 Make와 위 도구 버전으로 확인했다. 다른 운영 환경, 컴파일러, Ninja는 검증하지 않았다. 33·34·41강의 크기, 주소, 사이클은 빌드에 따라 달라질 수 있다. [프로젝트 자체의 미검증 목록](../unverified.md)도 참고한다.

## 배우는 과정에서 걸린 점

| 지점 | 확인한 문제와 실습에서의 처리 |
|---|---|
| [응용 생성 틀](../../kw-rtos/scripts/kwcli/templates/app/main.c.in) | 첫 프로그램은 초를 세며 계속 돈다. 화면에 성공 표시가 없어 멈춘 것처럼 보인다. 00강에서 출력과 [시뮬레이터 전용 종료](../../kw-rtos/tests/target/test_host.h)를 추가했다. 이후 생성 틀이 시작할 때 `<이름>: running` 한 줄을 출력하도록 고쳤다 |
| [기본 설정](../../kw-rtos/include/kw/kw_config.h)과 [작은 보드 설정](../../kw-rtos/cmake/profile/small.cmake) | 기본 우선순위 수 32를 보고 8 이상의 값을 고르면 이 보드에서 실패한다. `qemu_m3`의 실제 범위는 0~7이다 |
| [부트 셸 예제의 주석](../../kw-rtos/samples/boot_shell/main.c#L26) | `boot_shell_devices`를 첫 장치 오류라고 설명한다. 이 변수에 대입하는 [kw_dev_init](../../kw-rtos/drivers/core/kw_device.c#L274)은 보통 실패한 장치 수를 돌려준다. `KW_ENODEV`도 세지 않는다. 개별 오류는 [kw_dev_error](../../kw-rtos/include/kw/device.h)로 확인한다. 이후 주석을 고쳤다 |
| [파일 마운트](../../kw-rtos/include/kw/kw_fs.h) | [eMMC 예제](../../kw-rtos/samples/emmc_fs/main.c)는 마운트의 마지막 인자로 1을 썼다. 마운트 실패 때 자동 포맷을 시도하므로 기존 자료가 있으면 위험했다. 23강은 빈 실습용 장치만 명시적으로 포맷한다. 이후 예제가 기본으로 포맷하지 않게 고쳤다. 빈 매체는 `KW_SAMPLE_EMMC_FS_FORMAT=ON`으로 빌드할 때만 포맷한다. 그 뒤 `kw_fs_mount`에서 포맷 인자를 없앴다. 이제 포맷은 `kw_fs_format`만 한다 |
| [시험용 eMMC](../../kw-rtos/tests/target/qemu/rammmc.h) | 8,388,608섹터로 보이지만 사용자 영역의 앞 12섹터만 쓰기를 기억한다. 23강은 이 안에 실습 파티션을 뒀다 |
| [셸 입력](../../kw-rtos/include/kw/kw_shell.h)과 [로그](../../kw-rtos/include/kw/log.h) | `kw_shell_exec`는 전달한 줄을 수정한다. 로그의 `%s`는 반대로 문자열 주소를 오래 보관한다. 24강은 입력을 배열로 두고 로그에는 숫자를 남긴다 |
| [클록 클래스](../../kw-rtos/include/kw/drivers/clock.h)와 [모듈 빌드](examples/32-module/CMakeLists.txt) | `KW_CLASS_CLOCK`에는 별도로 생성된 `<kw/class.h>`가 필요하다. 모듈을 펌웨어에 함께 실으려면 조립 전에 `.kwm`을 만들고 변경 시 다시 조립하도록 의존성도 지정해야 한다 |
| [실행 도구](../../kw-rtos/scripts/kwcli/run.py) | `build --make`와 달리 `run`은 설치된 도구와 캐시로 빌드 폴더를 고른다. 두 생성기의 결과를 섞지 않았다. QEMU가 표준 오류에 출력한 네트워크 장치 경고는 UART 출력에서 분리했다 |

실행한 범위에서 커널이나 드라이버의 새로운 동작 결함은 확인하지 못했다. 위의 주석 차이와 사용상 주의점은 처음에 이 문서에만 기록했고, 고친 항목은 표에 적었다.
