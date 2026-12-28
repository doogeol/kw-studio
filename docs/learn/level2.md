# 2단계 · 장치에서 읽고 파일에 남기기

1단계에서 만든 측정 스레드에 장치를 붙인다고 생각해 보자. 보드 설정에서 장치를 찾고, 센서 값을 읽고, 전원이 끊겨도 남길 설정을 저장한다. 끝으로 셸에서 메모리 사용과 로그를 확인한다. 네 실습에 약 1시간 50분이 걸린다.

명령은 저장소 맨 위에서 실행한다. 네 프로그램은 각각 따로 빌드한다. 모두 [시작 코드](examples/21-uart/start.c)와 [함수 선언](examples/21-uart/lesson.h)을 공유한다. 시작 코드는 장치를 준비한 뒤 스레드에서 각 예제의 `run_lesson()`을 부른다. 결과를 콘솔로 내보내고 [시험용 종료 함수](../../kw-rtos/tests/target/test_host.h)로 QEMU를 끝낸다. 출력은 표준 출력만 실었다.

## 21. 콘솔 속도는 어디서 정할까

**목표 · 20분** — 보드 파일에서 UART를 찾고, 응용에서 설정을 바꿔 드라이버가 읽은 값과 맞춰 본다.

**UART**는 두 장치가 약속한 속도로 한 비트씩 주고받는 직렬 포트다. 여기서는 QEMU가 UART에서 나온 글자를 터미널에 보여 준다. 응용은 포트 주소를 직접 쓰지 않는다. **디바이스트리**라는 하드웨어 설명을 빌드 도구가 읽어 C 코드와 헤더를 만든다.

| 순서 | 파일 | 따라갈 내용 |
|---|---|---|
| 1 | [칩 설명](../../kw-rtos/soc/mps2/soc.dtsi) | `uart0`의 주소와 인터럽트 번호가 있다. 처음에는 꺼져 있다 |
| 2 | [보드 설명](../../kw-rtos/boards/qemu_m3/board.dts) | `status = "okay"`로 켠다. `aliases`에 검색할 이름을, `chosen`의 `stdout-path`에 콘솔을 지정한다. 속도는 115200이다 |
| 3 | [응용 설정](examples/21-uart/speed.overlay.dts) | 보드 설명 위에 겹쳐 읽는 파일을 **오버레이**라고 한다. 여기서는 `current-speed`만 57600으로 바꾼다 |
| 4 | [빌드 설정](examples/21-uart/CMakeLists.txt) | `DT_OVERLAYS`에 이 파일을 넣는다. 이 이미지에서만 속도가 바뀐다 |

[실습 코드](examples/21-uart/main.c)는 `kw_dev_find("uart0")`와 `kw_console_dev()`가 같은 장치를 가리키는지 확인한다. `kw_dev_get`으로 장치 참조를 얻으면 사용 중에 드라이버가 사라지지 않는다. 설정을 읽고 출력한 뒤에는 오류가 나도 `kw_dev_put`으로 참조를 돌려준다.

```sh
app=docs/learn/examples/21-uart
python3 kw-rtos/scripts/kw --app "$app" build qemu_m3 --make -j1
python3 kw-rtos/scripts/kw -q --app "$app" run qemu_m3 lesson --timeout 10
```

[실행 결과](examples/21-uart/expected.txt)

```text
uart0 = 콘솔, 57600 bit/s
```

`kw_serial_get_config`가 돌려준 설정이다. 실제 전선에서 전송 속도를 잰 값은 아니다. 빌드 후 `$app/build/qemu_m3-make/images/lesson/gen/devicetree_generated.h`에서 `KW_DT_CONSOLE`과 `KW_DT_ALIAS_UART0`의 값을 비교해 보자.

### 연습과 풀이

1. 보드의 원래 속도로 돌아가려면? **풀이** — `CMakeLists.txt`의 `DT_OVERLAYS speed.overlay.dts`만 빼고 다시 빌드한다. 원래 보드 파일은 그대로 둔다. 실습이 끝나면 그 두 단어를 복원한다.
2. 부팅 중 `kw_dev_init(0)`이 0을 반환했다. 모든 장치를 바로 쓸 수 있을까? **풀이** — 0단계는 콘솔처럼 일찍 필요한 장치만 준비한다. 나머지는 스레드에서 `kw_dev_init(1)`로 준비한다. 반환값은 실패한 장치 수다. 아예 없는 장치 등은 빠진다. 다른 초기화가 진행 중이면 `KW_EBUSY`가 온다. 별명 검색의 `NULL`과 참조 획득 실패를 모두 처리한다.
3. UART로 8바이트를 읽는데 3바이트만 왔다. 다음에는? **풀이** — `kw_serial_read(port, buf, 8, KW_MS(20))`의 결과가 3이면 앞의 3바이트만 유효하다. 남은 시간 안에 `buf + 3`부터 최대 5바이트를 더 받는다. 음수는 오류다. 시간 제한이 프레임 전체에 걸린다면 호출마다 20ms씩 새로 주면 안 된다.

**소스 따라가기** · [장치의 초기화와 참조](../../kw-rtos/include/kw/device.h) → [직렬 API](../../kw-rtos/include/kw/drivers/serial.h) → [직렬 공통 처리](../../kw-rtos/drivers/serial/serial_core.c) → [이 보드의 UART 드라이버](../../kw-rtos/drivers/serial/cmsdk_uart.c)

## 22. 센서 값 두 바이트는 언제 읽어도 될까

**목표 · 30분** — 한 번의 I2C 전송으로 레지스터를 읽고, DMA가 복사를 끝낸 뒤에만 결과를 사용한다.

**I2C**는 같은 선에 물린 여러 장치를 주소로 구별하는 버스다. 센서 안에서 값을 담는 자리를 **레지스터**라고 한다. 이 센서의 주소는 `0x48`이고 읽을 레지스터 번호는 0이다.

[실습 코드](examples/22-transfer/main.c)의 `kw_i2c_write_read`를 보자. 먼저 레지스터 번호 한 바이트를 쓴다. 버스를 놓지 않고 다시 시작 신호를 보낸 다음 두 바이트를 읽는다. 이 사이에 다른 스레드의 전송이 끼어들지 않는다. 성공하면 `KW_OK`가 돌아온다. 읽은 길이는 호출할 때 이미 정했다.

**DMA**는 CPU 대신 데이터를 옮기는 장치다. 보통 드라이버가 다룬다. 여기서는 읽기와 복사를 분리했다. `copy_sample`은 센서에서 읽은 RAM 버퍼를 다른 RAM 버퍼로 옮긴다.

1. `kw_dma_request`로 0번 채널을 확보한다. `KW_DMA_BUF`가 정렬과 여분의 공간을 챙긴다.
2. `kw_dma_map`으로 장치가 쓸 주소를 받는다. 원본은 장치가 읽으므로 `KW_DMA_TO_DEVICE`, 복사본은 장치가 쓰므로 `KW_DMA_FROM_DEVICE`다. 이제 CPU는 두 버퍼를 건드리지 않는다.
3. `kw_dma_start`로 실제 데이터 2바이트를 옮긴다. `kw_dma_wait`는 완료 여부를 반복해서 확인한다. 제한 시간 단위는 마이크로초다.
4. 전송이 끝나면 매핑할 때와 같은 버퍼, 길이, 방향, 주소로 `kw_dma_unmap`을 부른다. `kw_dma_release`로 채널을 돌려주고 두 배열을 비교한다.

[빌드 설정](examples/22-transfer/CMakeLists.txt)과 [장치 두 개를 추가한 오버레이](examples/22-transfer/models.overlay.dts)를 함께 보자. 이 QEMU 보드에 해당 센서와 DMA가 없어 [센서 모델](examples/22-transfer/drivers/i2c/learnreg.c)과 [복사기 모델](examples/22-transfer/drivers/dma/learncopy.c)을 붙였다. 버스 공통 코드와 버퍼 검사는 실제 프로젝트 코드를 쓴다. 모델 안에서 CPU가 두 바이트를 직접 복사한다. 전기 신호, 실제 인터럽트, 성능은 확인할 수 없다.

```sh
app=docs/learn/examples/22-transfer
python3 kw-rtos/scripts/kw --app "$app" build qemu_m3 --make -j1
python3 kw-rtos/scripts/kw -q --app "$app" run qemu_m3 lesson --timeout 10
```

[실행 결과](examples/22-transfer/expected.txt)

```text
I2C 0x48 → 01 2c
DMA 복사 후 값 = 300
```

첫 바이트가 상위 자리다. `0x01 × 256 + 0x2c`는 256 + 44, 즉 300이다.

### 연습과 풀이

1. 주소를 `0x49`로 바꾸면 어디서 실패할까? **풀이** — 유효한 7비트 주소라 공통 검사를 통과한다. 센서 모델은 이 주소에 응답할 장치가 없어 `KW_ENODEV`를 반환한다. `0x80`으로 바꾸면 7비트를 넘어서 공통 코드가 먼저 `KW_EINVAL`을 반환한다.
2. 두 바이트를 복사하면서 왜 `kw_dma_map`에는 `sizeof sample`을 넘길까? **풀이** — 매핑의 시작과 길이는 모두 `KW_DMA_ALIGN`의 배수여야 한다. 배열은 그만큼 여유를 두고 잡았다. 실제 전송 길이인 `x.len`은 2다.
3. 메모리 복사 제한 시간이 지났다. 바로 버퍼를 재사용해도 될까? **풀이** — `kw_dma_status`가 여전히 `KW_DMA_BUSY`라면 장치가 계속 쓸 수 있다. 매핑과 버퍼를 유지하고 사용을 멈춘다. 예제는 이때 채널을 반환하고 오류로 종료한다. 실제 시스템에서는 장치 정지를 확인한 뒤에만 버퍼를 회수한다.

**소스 따라가기** · [I2C 메시지 계약](../../kw-rtos/include/kw/drivers/i2c.h) → [두 메시지를 묶는 코드](../../kw-rtos/drivers/i2c/i2c_core.c) · [DMA 버퍼 규칙](../../kw-rtos/include/kw/dma_map.h) → [채널 API](../../kw-rtos/include/kw/drivers/dma.h) → [시작과 완료 처리](../../kw-rtos/drivers/dma/dma_core.c)

## 23. 전원이 끊기면 설정 A와 B 중 무엇이 남을까

**목표 · 35분** — 플래시와 eMMC의 주소 단위를 구분하고, 파일의 변경을 확정하는 시점을 실험한다.

**SPI**는 클록 신호에 맞춰 데이터를 주고받는 버스다. **칩 선택(CS)** 신호로 상대를 고른다. [이 실습의 SPI 배선](../../kw-rtos/tests/target/qemu/spi_guard.overlay.dts)에서 CS0은 NOR 플래시 전용이다. [실습 코드](examples/23-storage/main.c)의 `read_spi`는 CS1 장치에 `kw_spi_mem`으로 명령을 보내고, NOR의 1번 주소는 `kw_flash_read`로 읽는다.

**NOR 플래시**는 전원을 꺼도 내용이 남는 메모리다. **eMMC**는 플래시와 이를 관리하는 컨트롤러를 한 부품에 담은 저장 장치다. **파티션**은 장치에서 용도별로 나눈 범위다. 먼저 범위를 정해야 다른 데이터나 부팅 이미지를 덮어쓰지 않는다.

| 장치 | `kw_part_read`와 `kw_part_write`의 단위 | 쓸 때 주의할 점 |
|---|---|---|
| NOR 플래시 | 1바이트 | 0인 비트를 1로 돌리려면 지우기 블록 전체를 지운다. 같은 블록의 다른 데이터도 함께 지워진다 |
| eMMC | 512바이트짜리 섹터 | 컨트롤러가 지우기를 맡는다. 전원이 끊기면 쓰던 섹터가 깨질 수 있다. 여러 섹터의 동시 변경도 보장되지 않는다 |

이 실습의 파일 시스템은 [littlefs](../../kw-rtos/third_party/littlefs/)다. [실습용 eMMC](examples/23-storage/emmc.overlay.dts)의 `scratch`는 8번 파티션이다. `reg`의 길이 `0x1800`은 6,144바이트다. `kw_part_find`로 파티션을 찾고, `kw_blockdev_from_partition`으로 파일 시스템이 쓰는 1,024바이트 블록 여섯 개로 묶는다. [빌드 설정](examples/23-storage/CMakeLists.txt)의 `KW_CFG_FS_CACHE=512`는 섹터 하나를 담는다.

**마운트**는 장치에 있는 파일 시스템을 열어 쓸 수 있게 하는 일이다. 먼저 빈 모델만 한 번 포맷한다. `kw_fs_mount(&fs, &disk.bd)`으로 열고 `kw_fs_write_file`로 한 글자 A를 확정한다. 이어서 `try_update`가 B를 쓴다. 첫 시도는 쓰기 직후, 다음 시도는 `kw_fs_sync` 성공 직후에 열린 파일을 닫지 않고 **같은 객체로 다시 마운트**한다. 두 경우 모두 아직 확정하지 않은 버퍼는 버린다.

```sh
app=docs/learn/examples/23-storage
python3 kw-rtos/scripts/kw --app "$app" build qemu_m3 --make -j1
python3 kw-rtos/scripts/kw -q --app "$app" run qemu_m3 lesson --timeout 10
```

[실행 결과](examples/23-storage/expected.txt)

```text
SPI CS1 = 5a, NOR[1] = 03
eMMC 실습 파티션 = 6블록 × 1024바이트
sync 전 재마운트 → A
sync 후 재마운트 → B
```

`kw_fs_write`가 1을 돌려준 두 경우의 결과가 다르다. 이 호출은 받아들인 바이트 수를 알려 준다. 확정 여부는 `kw_fs_sync`나 `kw_fs_close`의 성공으로 확인한다.

**전원을 끄기 전 지킬 순서**

1. 새 쓰기를 멈추고 진행 중인 작업을 끝낸다. 파일을 계속 쓸 때는 `kw_fs_sync`를 쓴다. 중요한 설정을 통째로 바꿀 때는 임시 파일에 쓴 뒤 닫기 성공을 확인하고 `kw_fs_rename`으로 원본을 교체한다.
2. 파일을 모두 닫고 반환값을 확인한다. 문제가 있으면 저장 성공으로 처리하지 않는다. 파일 시스템을 더 쓰지 않으면 `kw_fs_unmount`를 부른다. 이 호출은 열어 둔 파일의 저장을 보장하지 않는다.
3. 프로그램이 직접 전원을 끄기 직전에 `kw_storage_sync_all()`의 성공을 확인한다. 준비되지 않은 장치는 건너뛰므로 필수 장치의 상태도 따로 확인한다. 이 호출은 eMMC까지 멈춘다. 더 쓸 일이 남아 있는 동안에는 부르지 않는다.

**실험 범위** · [SPI 모델](../../kw-rtos/tests/target/qemu/ramspi.c)은 정해진 값을 돌려준다. [eMMC 모델](../../kw-rtos/tests/target/qemu/rammmc.h)은 RAM에 앞 12개 섹터만 보관한다. 이 배치는 실습 전용이다. 재마운트로 파일 시스템의 동작을 봤다. 실제 전원 차단, 쓰기 도중의 손상, 전원 복구 후의 데이터 보존은 확인하지 못했다.

### 연습과 풀이

1. CS0에도 `kw_spi_mem`을 직접 쓰면 될까? **풀이** — 플래시에 배정된 선은 일반 SPI 명령을 `KW_EPERM`으로 거절한다. 플래시 드라이버를 거친다. 보통 응용의 데이터 읽기에는 `kw_part_read`로 지정된 파티션 안에서 접근한다.
2. 파일 시스템 블록을 4,096바이트로 바꾸면? **풀이** — 6,144바이트에 완전한 블록 하나만 들어간다. 마운트에는 적어도 네 블록이 필요하다. 이 모델에서는 1,024바이트를 유지한다.
3. 운영 중 마운트가 실패했다. `kw_fs_format`을 불러 복구해도 될까? **풀이** — 포맷하면 기존 파일이 모두 지워진다. 마운트는 실패해도 장치를 바꾸지 않으므로 먼저 장치 상태와 파티션 크기, 캐시 설정을 확인한다. 데이터를 보존한 뒤 초기화 여부를 결정한다.

**소스 따라가기** · [SPI](../../kw-rtos/include/kw/drivers/spi.h) · [NOR](../../kw-rtos/include/kw/drivers/flash.h) · [eMMC의 쓰기와 동기화](../../kw-rtos/include/kw/emmc.h) · [파티션과 블록 변환](../../kw-rtos/include/kw/storage.h) → [파일 API](../../kw-rtos/include/kw/kw_fs.h) → [재마운트 시 열린 파일을 버리는 코드](../../kw-rtos/subsys/fs/kw_fs.c)의 `forget`

## 24. 셸 명령 하나가 메모리를 돌려줬는지 확인하기

**목표 · 25분** — 명령을 등록하고, 한 단어를 복사한 뒤 메모리 사용량과 기록을 확인한다.

**셸**은 명령 줄을 단어로 나눠 등록한 함수에 넘긴다. **힙**은 필요한 크기만큼 빌리고 돌려주는 메모리 영역이다. **로그**는 나중에 살펴볼 실행 기록이다. 세 가지를 [실습 코드](examples/24-shell/main.c)에서 연결한다.

1. `kw_heap_init`에 512바이트 배열을 준다. `kw_shell_serial_io`로 UART를 셸과 잇고, `kw_shell_register`로 `copy` 명령을 등록한다. 명령 객체는 등록한 뒤에도 살아 있어야 하므로 `static`으로 둔다.
2. `kw_shell_init`이 입력 대기 표시를 내보낸다. 여기서는 직접 입력하는 대신 `kw_shell_exec`에 수정 가능한 배열을 넘긴다. `copy sample`은 두 단어다. `argv[0]`은 명령 이름, `argv[1]`은 복사할 단어다.
3. `kw_heap_alloc`으로 끝의 0까지 담을 공간을 요청한다. `KW_NO_WAIT`라서 공간이 부족하면 바로 `NULL`이 온다. 복사한 단어를 출력하고 `KW_LOG_INF`에 길이를 남긴 다음 같은 힙에 `kw_heap_free`로 돌려준다.
4. `kw_heap_info`로 남은 할당을 센다. 이 함수는 인터럽트를 막고 모든 블록을 훑는다. 시간에 민감한 경로에서는 피한다.

[빌드 설정](examples/24-shell/CMakeLists.txt)에서 로그 수준은 3이다. 오류와 경고, 정보까지 기록한다. [시작 코드](examples/21-uart/start.c)가 `kw_diag_init()`으로 기록을 시작한다. 이 예제에서는 작업 큐를 끄고 로그 서식을 이미지에 넣었다. `kw_log_dump`가 이력을 한 줄씩 건네면 `count_copy`가 `copy`의 서식이 담긴 줄만 센다. 시작 기록이나 매번 달라지는 시각과 구분하기 위해서다.

```sh
app=docs/learn/examples/24-shell
python3 kw-rtos/scripts/kw --app "$app" build qemu_m3 --make -j1
python3 kw-rtos/scripts/kw -q --app "$app" run qemu_m3 lesson --timeout 10
```

[실행 결과](examples/24-shell/expected.txt) · 첫 빈 줄도 셸이 보낸다.

```text

kw-rtos shell. Type 'help'.
kw> copy sample
복사한 단어 = sample (7바이트 할당 요청)
사용 중인 힙 블록 = 0, copy 로그 = 1건
```

`sample`은 6바이트다. 끝의 0까지 7바이트를 요청했다. 힙은 정렬과 관리 정보에 메모리를 더 쓸 수 있다. 마지막 줄의 0은 이 실습의 힙에 할당한 블록이 남지 않았다는 뜻이다.

### 연습과 풀이

1. `kw_shell_exec`에 문자열 리터럴을 그대로 넘기면 왜 위험할까? **풀이** — 이 함수는 공백을 0으로 덮어쓴다. 예제처럼 `char line[] = "copy sample";`로 준비한다. 다시 실행하려면 원래 명령 줄도 다시 채운다.
2. 복사한 문자열을 `KW_LOG_INF`의 `%s`에 넘기면 어떨까? **풀이** — 로그는 문자열 주소만 보관한다. 출력할 때 이미 해제된 메모리를 읽을 수 있다. 길이처럼 그 자리에서 값이 복사되는 정수를 기록한다.
3. 사용자가 직접 명령을 입력할 제품이라면? **풀이** — `kw_shell_exec`로 고정된 명령을 실행하는 부분 대신 `kw_shell_start`에 셸, 전용 스택, 바이트 크기, 우선순위를 준다. 셸과 스택을 유지하고 QEMU를 바로 끝내는 공통 종료 코드도 뺀다. [대화형 셸을 시작하는 예](../../kw-rtos/samples/native/main.c)의 `start_shell`을 보자.

**소스 따라가기** · [셸 명령과 입력](../../kw-rtos/include/kw/kw_shell.h) → [단어를 나누는 코드](../../kw-rtos/subsys/shell/kw_shell.c) · [힙 API](../../kw-rtos/include/kw/kw.h) → [할당과 통계](../../kw-rtos/kernel/kw_heap.c) · [로그의 인자 규칙](../../kw-rtos/include/kw/log.h) → [로그 저장과 조회](../../kw-rtos/subsys/diag/kw_log.c)

[이전 단계](level1.md) · [과정 지도](README.md) · [다음 단계](level3.md)
