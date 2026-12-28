# kw-rtos API 빠른 찾기

[과정 지도](README.md) · [오류 코드 원문](../../kw-rtos/include/kw/kw_err.h)

각 줄은 호출 모양을 보여 주는 발췌다. 변수 선언, 오류 처리, 자원을 돌려주는 순서는 연결된 실습에서 확인한다. `r`은 결과 코드, `n`은 길이나 개수다. `KW_OK`는 0이고 오류 코드는 음수다. 길이·포인터·비트 마스크를 돌려주는 함수는 각각의 성공 조건을 본다.

## 시작과 스레드

[앱 선언](../../kw-rtos/include/kw/app.h) · [장치 초기화](../../kw-rtos/include/kw/device.h) · [커널](../../kw-rtos/include/kw/kw.h) · [코어 시작](../../kw-rtos/include/kw/kw_arch.h) · [00](examples/00-hello/hello.c) · [11](examples/11-threads/main.c) · [33](examples/33-smp/main.c)

| 바로 쓸 모양 | 용도와 주의점 |
|---|---|
| `KW_APP("hello", 1, hello, 1024, 4);` | 이름, 버전, 함수, 스택 바이트, 우선순위로 앱을 등록한다 |
| `kw_kernel_init();` | 부팅 코어가 다른 커널 호출 전에 한 번 준비한다 |
| `n = kw_dev_init(0);` | 부팅 중에 초기 장치를 준비한다. 1단계는 스레드에서 `kw_dev_init(1)`로 진행한다 |
| `r = kw_thread_create(&t, "rx", rx, NULL, stack, sizeof stack, 2, KW_CORE(0));` | 코어 0에 우선순위 2로 만든다. 스택은 배열일 때 `sizeof`를 쓴다 |
| `mask = kw_arch_start_secondaries();` | 나머지 코어를 시작한다. 응답한 코어의 비트가 켜진다 |
| `kw_kernel_start();` | 이 코어에서 스케줄링을 시작한다. 돌아오지 않는다 |
| `n = kw_apps_start();` | 첫 스레드에서 등록된 앱들을 한 번 시작한다. 음수면 생성 실패다 |
| `now = kw_tick_get();` | 부팅 뒤 지난 틱을 `kw_tick_t`에 받는다 |
| `r = kw_thread_sleep(KW_MS(20));` | 20ms를 틱으로 올림해 잠든다 |
| `r = kw_thread_sleep_until(next);` | 절대 시각까지 잔다. 주기마다 `next += KW_MS(20)`으로 기준을 옮긴다 |
| `kw_thread_yield();` | 같은 우선순위의 준비된 스레드에 차례를 양보한다 |
| `r = kw_thread_join(&t, KW_MS(500));` | 성공한 뒤에 스택과 스레드 객체를 재사용한다 |
| `r = kw_thread_get_info(&t, &info);` | `prio`, `base_prio`, `run_us`, `stack_unused` 등을 복사한다 |
| `bytes = kw_thread_stack_unused(&t);` | 아직 건드리지 않은 스택을 바이트로 센다 |
| `state = kw_thread_state(&t);` | 호출 시점의 실행·대기 상태를 읽는다 |
| `mask = kw_cores_online();` | 스케줄링 중인 코어를 확인한다. 3은 코어 0과 1이다 |
| `id = kw_core_id();` | 현재 코어 번호를 받는다 |

## 신호, 잠금, 큐와 타이머

[선언과 호출 조건](../../kw-rtos/include/kw/kw.h) · [12](examples/12-inheritance/main.c) · [13](examples/13-samples/main.c) · [40](examples/40-switch/main.c) · [41](examples/41-irq/main.c)

시간 제한은 `KW_NO_WAIT`면 즉시 시도, `KW_FOREVER`면 기한 없이 대기다. 인터럽트 안에서는 기다리지 않는다. 대기 시간 인자가 있다면 헤더가 ISR 호출을 허용할 때만 `KW_NO_WAIT`로 부른다.

| 바로 쓸 모양 | 용도와 주의점 |
|---|---|
| `kw_sem_init(&s, 0, 1);` | 빈 상태로 시작하고 최대 한 개까지 센다. 최댓값 0은 제한 없음이다 |
| `r = kw_sem_give(&s);` | 스레드 하나를 깨우거나 신호를 쌓는다. 가득 차면 `KW_EAGAIN`이다 |
| `r = kw_sem_take(&s, KW_MS(50));` | 한 개를 받는다. 기한이 지나면 `KW_ETIMEOUT`이다 |
| `kw_mutex_init(&m);` | 공유 값에 쓸 뮤텍스를 처음 한 번 준비한다 |
| `r = kw_mutex_lock(&m, KW_FOREVER);` | 스레드만 잠근다. ISR에서는 즉시 시도도 금지다 |
| `r = kw_mutex_unlock(&m);` | 소유자가 잠근 횟수만큼 푼다 |
| `r = kw_msgq_init(&q, slots, sizeof slots[0], 2);` | 두 항목을 담을 배열을 준다 |
| `r = kw_msgq_send(&q, &item, KW_NO_WAIT);` | 고정 크기로 복사한다. 가득 차면 `KW_EAGAIN`이다 |
| `r = kw_msgq_recv(&q, &item, KW_MS(50));` | 가장 먼저 들어온 항목을 꺼낸다 |
| `kw_evt_init(&e);` | 이벤트 비트를 모두 끈 채 시작한다 |
| `r = kw_evt_set(&e, 1u);` | 0번 비트를 켠다. 같은 비트를 또 켜도 횟수는 쌓이지 않는다 |
| `r = kw_evt_wait(&e, 3u, KW_EVT_ALL, KW_MS(50), &bits);` | 두 비트를 모두 기다린다. 받고 지우려면 옵션에 `KW_EVT_CLEAR`도 더한다 |
| `kw_timer_init(&tm, measure, NULL);` | 틱 인터럽트에서 실행할 콜백과 인자를 등록한다 |
| `r = kw_timer_start(&tm, KW_MS(5), 0);` | 5ms 뒤 한 번 만료된다. 마지막 인자가 반복 주기다 |
| `n = kw_timer_status_get(&tm);` | 만료 횟수를 읽고 0으로 되돌린다 |
| `r = kw_timer_stop(&tm);` | 이후 만료를 막는다. 다른 코어에서 이미 시작한 콜백은 계속될 수 있다 |
| `in_irq = kw_is_in_isr();` | 인터럽트 처리기 안이면 0이 아닌 값을 받는다 |
| `kw_sched_lock();` | 현재 코어에서 호출 스레드의 선점을 미룬다 |
| `kw_sched_unlock();` | 선점 잠금을 한 겹 푼다 |
| `key = kw_irq_lock();` | 이 코어의 인터럽트 마스크를 저장하고 적용한다 |
| `kw_irq_unlock(key);` | 방금 저장한 상태를 복원한다. 중첩했으면 역순으로 푼다 |
| `key = kw_spin_lock(&lock);` | 여러 코어가 공유한 짧은 구간을 보호한다. 잠금은 0으로 초기화한다 |
| `kw_spin_unlock(&lock, key);` | 같은 잠금을 풀고 마스크를 복원한다 |

## 장치와 메모리

[장치](../../kw-rtos/include/kw/device.h) · [출력](../../kw-rtos/include/kw/fmt.h) · [UART](../../kw-rtos/include/kw/drivers/serial.h) · [I2C](../../kw-rtos/include/kw/drivers/i2c.h) · [SPI](../../kw-rtos/include/kw/drivers/spi.h) · [DMA](../../kw-rtos/include/kw/drivers/dma.h) · [매핑](../../kw-rtos/include/kw/dma_map.h) · [21](examples/21-uart/main.c) · [22](examples/22-transfer/main.c)

| 바로 쓸 모양 | 용도와 주의점 |
|---|---|
| `port = kw_console_dev();` | 보드가 정한 콘솔을 찾는다. 없으면 `NULL`이다 |
| `port = kw_dev_find("uart0");` | 디바이스트리 별명으로 찾는다. 사용 전 `NULL`을 검사한다 |
| `r = kw_dev_get(port);` | 드라이버가 제거되지 않도록 참조를 얻는다 |
| `r = kw_serial_get_config(port, &cfg);` | 현재 직렬 포트 설정을 읽는다 |
| `n = kw_serial_read(port, buf, 8, KW_MS(20));` | 최대 8바이트를 읽는다. 일부만 올 수 있다 |
| `n = kw_serial_write(port, buf, 8);` | 그대로 전송하거나 대기열에 넣는다. 반환된 길이를 확인한다 |
| `n = kw_printf("값=%d\n", value);` | 콘솔로 출력한다. 성공하면 출력한 길이를 받는다 |
| `r = kw_serial_flush(port, 100);` | 실제 송신 완료를 최대 100밀리초 기다린다 |
| `kw_dev_put(port);` | 얻은 참조를 오류 경로에서도 반납한다 |
| `r = kw_i2c_write_read(bus, 0x48, &reg, 1, buf, 2);` | 한 바이트를 쓰고 이어서 두 바이트를 읽는다 |
| `r = kw_spi_mem(spi, &cfg, &op);` | 일반 장치에 메모리 명령 하나를 보낸다. 플래시 전용 CS는 제외한다 |
| `r = kw_dma_request(dma, 0, 0, NULL, NULL);` | 메모리 복사용 채널 0을 확보한다 |
| `r = kw_dma_map(src, sizeof src, KW_DMA_TO_DEVICE, &x.src);` | 원본을 장치가 읽을 주소에 연결한다. 목적지도 반대 방향으로 연결한다 |
| `r = kw_dma_start(dma, 0, &x);` | 주소와 길이, 전송 폭을 확인하고 시작한다 |
| `r = kw_dma_wait(dma, 0, 1000);` | 최대 1,000마이크로초 동안 확인한다. 오류 때는 정지 여부부터 본다 |
| `kw_dma_unmap(src, sizeof src, KW_DMA_TO_DEVICE, x.src);` | 정지를 확인한 뒤 매핑한 조건 그대로 해제한다 |
| `r = kw_dma_release(dma, 0);` | 확보한 채널을 돌려준다 |

## 파일, 진단과 부팅

[플래시](../../kw-rtos/include/kw/drivers/flash.h) · [파티션](../../kw-rtos/include/kw/storage.h) · [파일](../../kw-rtos/include/kw/kw_fs.h) · [셸](../../kw-rtos/include/kw/kw_shell.h) · [로그](../../kw-rtos/include/kw/log.h) · [모듈](../../kw-rtos/include/kw/kw_module.h) · [가드](../../kw-rtos/include/kw/guard.h) · [갱신](../../kw-rtos/include/kw/update.h)

| 바로 쓸 모양 | 용도와 주의점 |
|---|---|
| `r = kw_flash_read(nor, 1, &byte, 1);` | NOR의 1번 바이트를 읽는다 |
| `p = kw_part_find(8);` | `kw,index`가 8인 파티션을 찾는다. 없으면 `NULL`이다 |
| `r = kw_blockdev_from_partition(p, &disk, 1024);` | [23강](examples/23-storage/main.c)에서 파티션을 1,024바이트 블록으로 묶는다 |
| `r = kw_fs_mount(&fs, &disk.bd);` | 마운트한다. 실패해도 장치를 지우지 않는다. 포맷은 `kw_fs_format`만 한다 |
| `r = kw_fs_open(&fs, &file, "/mode", KW_FS_O_RDWR);` | 기존 파일을 연다. 처음 쓰는 `kw_file_t`는 0으로 초기화한다 |
| `n = kw_fs_read(&file, buf, sizeof buf);` | 실제 읽은 바이트 수를 확인한다. 파일 끝이면 0이다 |
| `n = kw_fs_write(&file, "B", 1);` | 받아들인 바이트 수를 확인한다 |
| `r = kw_fs_sync(&file);` | 열린 파일의 변경을 확정한다 |
| `r = kw_fs_close(&file);` | 확정하고 닫는다. 반환값을 확인한다 |
| `r = kw_fs_unmount(&fs);` | 열린 파일을 먼저 닫은 뒤 마운트를 해제한다 |
| `r = kw_storage_sync_all();` | 종료 직전 장치에 반영한다. eMMC는 이후 멈춘다 |
| `r = kw_shell_register(&command);` | [24강](examples/24-shell/main.c)의 정적 명령 객체를 등록한다 |
| `r = kw_shell_exec(&shell, line);` | 수정 가능한 배열에 담긴 명령을 실행한다 |
| `KW_LOG_INF("copy bytes=%u", bytes);` | 장기 보관할 문자열 대신 길이 값을 기록한다 |
| `r = kw_heap_init(&heap, memory, sizeof memory);` | 배열 하나를 전용 힙으로 만든다 |
| `ptr = kw_heap_alloc(&heap, bytes, KW_NO_WAIT);` | 즉시 할당한다. 실패하면 `NULL`이다 |
| `kw_heap_free(&heap, ptr);` | 빌린 힙에 한 번만 돌려준다 |
| `r = kw_mod_init(arena, sizeof arena);` | [32강](examples/32-module/main.c)처럼 모듈을 실행할 메모리를 지정한다 |
| `r = kw_mod_load(score_file, score_bytes, 2, args);` | 모듈 파일을 올리고 인자 두 개를 넘긴다 |
| `r = kw_mod_wait("score", &result, KW_MS(500));` | 종료와 해제를 기다린다. 앱의 종료 코드는 `result`에 있다 |
| `kw_guard_get(&record);` | [42강](examples/42-guard/main.c)의 최초 차단 기록과 횟수를 읽는다 |
| `info = kw_boot_info();` | [부트 정보](../../kw-rtos/include/kw/boot.h)를 읽는다. 정보가 없으면 `NULL`이다 |
| `r = kw_update_init();` | [43강](examples/43-chain/main.c)처럼 장치 준비 뒤 복귀 여부를 확인한다 |
| `result = kw_update_result();` | 이번 시작이 시험인지 복귀인지 읽는다 |
| `r = kw_update_confirm();` | 시험과 필수 상태 점검이 성공한 뒤에만 확정한다 |
