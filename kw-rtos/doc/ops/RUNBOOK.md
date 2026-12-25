# 증상으로 찾는 표

장치가 이상할 때 여기서 시작한다. 먼저 `kw status`와 `kw crash`를 실행하고, 맞는 줄로 간다. 명령을 쓰는 법과 연결하는 법은 [OPERATING.md](OPERATING.md)에 있다. `<연결>`은 `--port 장치`처럼 장치를 가리키는 옵션이다.

- [증상](#증상)
- [리셋의 이유](#리셋의-이유), [펌웨어가 시작된 방법](#펌웨어가-시작된-방법), [슬롯이 거절된 까닭](#슬롯이-거절된-까닭)
- [충돌의 원인](#충돌의-원인), [충돌 뒤에 한 일](#충돌-뒤에-한-일), [결과 코드](#결과-코드)

`$KS`로 시작하는 말은 장치의 쉘에서 `status`를 직접 쳤을 때 나오는 줄의 이름이다. `kw status`는 같은 값을 표로 보여 준다.

## 증상

### 리셋과 멈춤

| 증상 | 명령 | 값이 말하는 것 | 할 일 |
|---|---|---|---|
| 업데이트를 확정하고 몇 초 뒤에 한 번 리셋된다 | `kw status <연결>`: 리셋 이유 워치독, 기록 없음 | 확정 앞에서 감시를 시작해 `KW_EPERM`을 받았다. 시험의 워치독을 아무도 이어받지 않았다 | 먼저 확정하고, 그다음에 `kw_sup_start()` |
| 계속 리셋된다 | 리셋 사이에 `kw status <연결>`, `kw crash <연결> --release 묶음` | `$KS,up`: 비정상 시작의 수와 회복 단계. 나이가 1인 기록이 바로 앞 실행의 것 | 기록대로 고친다. `KW_CFG_RECOVERY_SAFE_AFTER`번부터 안전 단계, `KW_CFG_RECOVERY_HALT_AFTER`번부터는 다음 실패에서 멈춘다. 수는 `kw_crash_healthy()`, 전원 끄기, 정상 리셋으로 0이 된다. 기록 없이 수만 오르면 워치독 리셋이거나 기록 없이 부른 `kw_recovery_act()`다. 로그의 시작 표시가 리셋 원인을 말한다 |
| 워치독 리셋인데 앞 실행의 기록이 없다 | `kw status <연결>`: 리셋 이유, 기록이 없거나 나이가 1보다 크다. `KW_CFG_LOG_KEEP`이면 `kw log <연결> --history` | 인터럽트를 너무 오래 막았거나 틱이 죽었다. 기록을 쓸 코드가 돌지 못했다 | 그 실행의 마지막 로그가 자리를 말한다. 제한 시간을 늘리지 말고 인터럽트를 막은 구간을 찾는다 |
| 감시가 리셋했다 | `kw crash <연결>`: 원인 5, 이름은 늦은 스레드 | 그 스레드가 제한 시간 안에 오지 않았다 | `kw status <연결> --watch 2`에서 그 스레드의 상태, 우선순위, 실행 시간: 막혔나, 밀렸나, 죽었나 |
| 콘솔은 답하는데 제품이 서 있다 | `kw status <연결>`: 회복 단계 2 | 되풀이된 실패 끝에 멈췄다. 기록은 RAM에 있다 | `kw crash <연결>`. 고친 뒤 장치의 쉘에서 `crash clear`, 그리고 `reset`이나 전원 |
| 모듈이 사라졌다 | `kw crash <연결>`: 원인 2, 한 일 2(내림)나 3(리셋). `kw log <연결>` | 모듈의 코드에서 폴트. `not the first crash of its run`은 앞의 기록이 바뀌었다는 뜻 | 모듈의 ELF로 `pc`를 찾는다. 3이면 펌웨어의 스레드였거나 뮤텍스를 쥐고 있었다 |

### 업데이트와 전송

| 증상 | 명령 | 값이 말하는 것 | 할 일 |
|---|---|---|---|
| 업데이트가 거절된다 | `kw update`의 말, `kw status <연결>`의 슬롯 넷 | [거절된 까닭](#슬롯이-거절된-까닭). `KW_EPROT`은 플래시 칩이 그 자리를 잠갔다는 뜻 | 파일의 `kw version`과 `$KS,boot`의 칩, 보드 번호를 견준다. `$KV`의 번호는 빌드가 말한 것이라 다를 수 있다. 잠긴 자리는 [쓰기 보호](../spi-flash.md#쓰기-보호)대로 연다 |
| 시험이 되돌아왔다 | `kw update --trial`이 상태 1. `kw crash <연결>` | 옛 빌드 ID(BL1이면 옛 슬롯)가 돈다. `a stage ran on trial`이 있는 기록은 **새** 이미지의 것 | 새 이미지의 묶음으로 해석한다 |
| 전송이 끝나지 않는다 | `kw send`, `kw update`의 말 | `KW_ETIMEOUT`은 선로가 바이트를 잃는다는 뜻. 다른 코드는 명령이 데이터를 거절했다 | 속도를 낮춘다. 8비트가 그대로 지나가는 길인지 본다. `KW_CFG_XFER`가 없는 펌웨어면 `kw update --raw` |

### 로그와 상태

| 증상 | 명령 | 값이 말하는 것 | 할 일 |
|---|---|---|---|
| 로그에 숫자나 `<string gone>`이 나온다 | `kw log <연결> --release 묶음` | 그 빌드 ID의 ELF가 없다. `<string gone>`은 모듈이 이미 내려갔다 | 그 빌드 ID의 묶음을 준다 |
| `--- n records lost ---` | `kw log <연결>` | 내보내기 전에 링이 덮였다 | `KW_CFG_LOG_RING`을 키운다, 쉘의 `log 2`로 단계를 낮춘다, 콘솔을 빠르게 한다 |
| 스택이 끝에 가깝다 | `kw status <연결>`: 스레드의 `stack used`와 `of` | 시작한 뒤 한 번도 쓰지 않은 바이트가 여유다 | 스택을 키운다. 64바이트가 안 남았으면 급하다 |
| 부하가 높다. 어떤 스레드가 돌지 않는다 | `kw status <연결> --watch 2` | 두 표본 사이의 코어와 스레드의 부하 | 우선순위. 기다리지 않는 반복문 |
| 장치가 준비되지 않는다 | `kw status <연결> --elf 파일` | 장치의 상태와 마지막 [결과 코드](#결과-코드) | 보드의 디바이스트리(`kw show board <보드>`), 클럭, 시작할 때의 로그 |
| `kw crash`가 상태 1로 끝난다 | 그 말 | 기록이 없다, 상했다(CRC), 맞는 빌드 ID의 ELF가 없다 | 메모리 덤프면 `--area 파일`. 묶음은 `kw version 파일`로 찾는다 |
| 상태 표본이 거절된다 | `kw status <연결>` | 줄의 수가 `$KS,end`와 다르다. 선로가 줄을 잃었다 | 도구가 세 번 묻는다. 그래도 그러면 선로를 본다 |

## 표

아래 표는 도구가 해석할 때 쓰는 것과 같은 곳에서 만든다. 고치려면 헤더나 `scripts/kwcli/tables.py`를 고치고 `kw doc`을 실행한다.

### 리셋의 이유

<!-- kw doc: table reset -->
| Code | Name |
| --- | --- |
| 0 | `UNKNOWN` |
| 1 | `POWER` |
| 2 | `PIN` |
| 3 | `WATCHDOG` |
| 4 | `SOFTWARE` |
| 5 | `LOCKUP` |
| 6 | `BROWNOUT` |
<!-- kw doc: end -->

### 펌웨어가 시작된 방법

<!-- kw doc: table how -->
| Code | Name |
| --- | --- |
| 0 | `NONE` |
| 1 | `CONFIRMED` |
| 2 | `TRIAL` |
| 3 | `LAST_RESORT` |
| 4 | `STREAM` |
<!-- kw doc: end -->

### 슬롯이 거절된 까닭

<!-- kw doc: table reject -->
| Code | Meaning |
| --- | --- |
| `0x00` | slot not examined |
| `0x01` | slot started |
| `0x02` | header usable, image not loaded |
| `0x10` | header or state block cannot be read |
| `0x11` | no image: wrong magic |
| `0x12` | unknown version of the header |
| `0x13` | CRC of the header |
| `0x14` | image of another type |
| `0x15` | image requires a feature that the loader does not know |
| `0x16` | image for another CPU kind |
| `0x17` | image for another chip or board |
| `0x18` | size, load address or entry out of range |
| `0x19` | image needs a newer ROM |
| `0x1A` | image needs a newer BL1 |
| `0x1B` | older than the rollback floor |
| `0x20` | payload cannot be read |
| `0x21` | CRC of the payload |
| `0x22` | signature refused or missing |
<!-- kw doc: end -->

### 충돌의 원인

<!-- kw doc: table crash -->
| Code | Name | Meaning |
| --- | --- | --- |
| 1 | `FAULT` | CPU fault in a thread of the firmware; code = vector |
| 2 | `FAULT_MODULE` | CPU fault in code of a loaded module; code = vector |
| 3 | `FAULT_FATAL` | CPU fault that cannot be survived (handler, kernel, no frame); code = vector |
| 4 | `FATAL` | kw_fatal_hook(); code = its code (kw/kw.h and the lists of the areas) |
| 5 | `SUPERVISION` | a supervised client did not check in; code = client id, name = its name |
| 6 | `PANIC` | kw_recovery_panic(); name = reason, aux[0] = value |
<!-- kw doc: end -->

### 충돌 뒤에 한 일

<!-- kw doc: table recovery -->
| Code | Name | Meaning |
| --- | --- | --- |
| 0 | `HALT` | the failing core stops with interrupts masked; a hardware watchdog that runs still resets |
| 1 | `KILL` | end the faulting thread. Only for a CPU fault that can be survived, in a thread that holds no mutex; for every other cause or state: KW_RECOVER_RESET. What the thread had open stays open: the application cleans up, for an update with kw_update_abort(NULL) |
| 2 | `UNLOAD` | KW_RECOVER_KILL, then unload the module, in the system work queue. Only when the thread is the module's own and no other unload is pending, else KW_RECOVER_RESET; an unload that fails resets. A fault outside a module: as KW_RECOVER_KILL |
| 3 | `RESET` | system reset by kw_arch_reset(); storage is synced first (kw_boot_reset()) only from kw_recovery_panic() where kw_drv_can_block() is 1. At level KW_RECOVERY_LAST: KW_RECOVER_HALT |
<!-- kw doc: end -->

### 결과 코드

이름 앞에 `KW_`가 붙는다. 함수가 돌려주는 값이고, 장치의 상태와 전송의 결과에도 나온다.

<!-- kw doc: table result -->
| Code | Name | Meaning |
| --- | --- | --- |
| 0 | `OK` |  |
| -1 | `ETIMEOUT` | timeout expired while waiting |
| -2 | `EAGAIN` | would block and KW_NO_WAIT was given |
| -3 | `EINVAL` | bad argument |
| -4 | `EISR` | blocking is not allowed here: interrupt handler, interrupts masked, or a spinlock held |
| -5 | `EPERM` | caller does not own the object |
| -6 | `ENOMEM` | pool exhausted |
| -7 | `EBUSY` | object is in use |
| -8 | `EEXIST` | already exists |
| -9 | `ENOEXEC` | not a valid module image |
| -10 | `EVERSION` | module built for a different interface |
| -11 | `ENOENT` | no such file or directory |
| -12 | `ENOSPC` | no space left on the device |
| -13 | `EIO` | device error or corrupted file system |
| -14 | `ENODEV` | no such device: not fitted, unbound, failed, suspended; driver id mismatch |
| -15 | `ENOTSUP` | operation not supported by this device or driver |
| -16 | `ENOSYM` | module imports a symbol this firmware does not export |
| -17 | `EPROT` | write-protected in the device itself |
| -18 | `ERANGE` | not possible exactly as asked; the call hands back the nearest that is |
| -19 | `ELATE` | the frame asked for has already started; nothing was posted (kw/kw_trig.h) |
| -20 | `EGUARD` | a storage guard has stopped a request that a layer above should have refused (kw/guard.h) |
<!-- kw doc: end -->
