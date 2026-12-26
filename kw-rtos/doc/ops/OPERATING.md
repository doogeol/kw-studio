# 운영 안내서

펌웨어를 내보내고, 현장의 장치에 올리고, 돌아가는 장치를 보고, 죽은 까닭을 알아내는 순서다. 문제가 생겼을 때 증상으로 찾는 표는 [RUNBOOK.md](RUNBOOK.md)에 있다. 명령의 모든 인자는 [COMMANDS.md](../COMMANDS.md)에 있다.

- [한눈에](#한눈에)
- [제품에 켤 것](#제품에-켤-것)
- [시작 순서](#시작-순서)
- [내보내기](#내보내기)
- [올리기](#올리기)
- [장치에 연결하기](#장치에-연결하기)
- [상태 보기](#상태-보기)
- [로그](#로그)
- [죽은 까닭 알아내기](#죽은-까닭-알아내기)
- [감시와 회복](#감시와-회복)
- [현장에서 물건이 돌아왔을 때](#현장에서-물건이-돌아왔을-때)

## 한눈에

```text
kw release ──▶ 묶음(.img .elf manifest) ──▶ 보관
                    │
                    ▼
               kw update ──▶ 시험 시작 ──▶ 확정 ──▶ 정상 운영
                                 │                     │
                                 ▼                     ▼
                           옛 펌웨어로 복귀      kw status, kw log
                                                       │ 죽으면
                                                       ▼
                                                   kw crash
```

운영에서 가장 중요한 규칙은 하나다. **내보낸 이미지의 ELF 파일을 버리지 않는다.** 장치는 문자열과 이름을 보내지 않고 번호와 빌드 ID만 보낸다. 같은 빌드 ID의 ELF가 없으면 로그는 숫자로, 충돌 기록은 주소로만 읽힌다. `kw release`의 묶음에는 ELF가 들어 있다.

이 문서의 시뮬레이터 명령은 하드웨어 없이 그대로 해 볼 수 있고, 테스트(`tests/tools/test_docs.py`)가 적힌 그대로 실행한다. `build/emu_m3-make`는 Ninja가 있는 컴퓨터에서는 `build/emu_m3`다. 먼저 이미지 셋을 만든다.

<!-- walk -->
```sh
python3 scripts/kw build emu_m3 -t diag_shell -t diag_log -t crash
```

## 제품에 켤 것

모두 기본값이 0이고, 꺼진 기능은 이미지에 1바이트도 더하지 않는다. 이미지의 `COMPONENTS`에는 `diag`와 `mline`이 있어야 한다(`KW_FIRMWARE_COMPONENTS`에는 이미 있다).

| 옵션 | 주는 것 | 권하는 곳 |
|---|---|---|
| `KW_CFG_IMAGE_INFO=1` | 이미지의 신원. 아래의 모든 기능이 이것을 쓴다 | 모든 제품 |
| `KW_CFG_CRASH_RECORD=1` | 리셋 뒤에도 남는 충돌 기록 | 모든 제품 |
| `KW_CFG_RECOVERY=1` | 폴트 뒤에 할 일의 표. 되풀이되는 실패에서 멈추기 | 사람이 옆에 없는 제품 |
| `KW_CFG_SUPERVISE=1` | 스레드마다 마감 시각, 모두 살아 있을 때만 워치독을 먹인다 | 워치독이 있는 제품 |
| `KW_CFG_LOG_LEVEL=2` | 오류와 경고의 로그 | 모든 제품. 개발 중에는 3이나 4 |
| `KW_CFG_LOG_KEEP=1` | 리셋 앞의 로그 | 워치독 리셋을 쫓을 때 |
| `KW_CFG_SHELL=1`, `KW_CFG_DIAG_SHELL=1` | `kw status`, `kw log`, `kw crash`가 묻는 명령 | 콘솔이 있는 제품 |
| `KW_CFG_XFER=1` | `kw send`, `kw update`의 검사하는 블록 | 콘솔로 업데이트하는 제품 |
| `KW_CFG_UPDATE=1`, `KW_CFG_UPDATE_SHELL=1` | 슬롯에 설치 | 업데이트하는 제품 |
| `KW_CFG_MEM_STATS=1`, `KW_CFG_COUNTERS=1` | 메모리의 최저 잔량, 사건의 횟수 | 개발과 시험 |

드는 크기는 옵션의 설명([OPTIONS.md](../OPTIONS.md))에 있다. 보드의 모든 이미지에 한꺼번에 켜는 묶음은 `KW_PROFILE_FIELD`다.

## 시작 순서

순서가 틀리면 기록이 없거나, 시험 중인 이미지가 되돌아가지 못한다.

1. `kw_kernel_init()`.
2. `kw_diag_init()`: 신원, 충돌 기록과 회복 단계를 정한다. **장치보다 먼저다.** 그래야 드라이버가 죽어도 기록이 남는다.
3. `kw_dev_init(0)`: 클럭, 콘솔.
4. `kw_sys_workq_start()`: 로그는 여기서 나온다.
5. 커널을 시작하고, 첫 스레드에서 `kw_dev_init(1)`, `kw_update_init()`.
6. 제품이 제 일을 하는지 검사하고 `kw_update_confirm()`, 그리고 `kw_crash_healthy()`.
7. **그다음에** 워치독과 함께 `kw_sup_start()`. 확정 앞에서 부르면 `KW_EPERM`이다. 시험의 워치독은 시험의 마감 시각이기 때문이다.

6의 앞뒤를 담은 C 예제는 [boot.md의 애플리케이션이 할 일](../boot.md#애플리케이션이-할-일)에 있다. 로더가 워치독을 켜 두었을 수 있는 제품은 `kw_dev_init(1)`이 그 시간보다 오래 걸리지 않는지 본다(`include/kw/supervise.h`).

## 내보내기

1. 모든 변경을 커밋한다. `KW_CFG_BOOT_VERSION`이나 `--image-version`을 앞의 배포보다 크게 한다. 로더와 업데이터는 낮은 버전을 거절한다.
2. 검사한다: `kw check --quick`, 포트를 바꿨으면 `kw port check <보드> --strict`.
3. 묶음을 만든다.

   ```sh
   python3 scripts/kw release emu_m0 --image smp_demo --image-version 1 --allow-placeholder --skip-tests
   ```

   이 예는 시뮬레이터 보드라서 `--allow-placeholder`가 있다. 제품에서는 이것도 `--skip-tests`도 쓰지 않는다.
4. 묶음을 디렉터리째 보관한다. 안에 든 것과 서명, 가족 보드, 트리 밖의 애플리케이션은 [BUILD.md의 배포 묶음 만들기](../BUILD.md#배포-묶음-만들기)에 있다.

ROM, BL1과 함께 제품 하나로 묶는 일은 이 트리의 일이 아니다. 저장소 최상위의 `release/` 도구가 끝난 파일을 받아서 한다.

어떤 파일이 어느 빌드인지는 파일 자신에게 묻는다. ELF, `.bin`, `.img`가 같은 빌드 ID를 답한다.

<!-- walk -->
```sh
python3 scripts/kw version build/emu_m3-make/images/diag_shell/diag_shell.elf build/emu_m3-make/images/diag_shell/diag_shell.bin
```

## 올리기

공장에서 처음 쓰는 법은 [공장에서 준비할 것](../boot.md#공장에서-준비할-것), 현장의 장치는 [kw update](../boot.md#kw-update)다. 요점만 적으면 이렇다.

- 먼저 시험하고(`--trial 60`) 나중에 확정한다(`--confirm`). 확정하기 전에는 리셋 한 번으로 옛 펌웨어가 돌아온다.
- 설치만 해 두지 않는다. BL1이 있는 장치는 다음 리셋이 새 펌웨어를 워치독 없이 시험한다. `--trial`을 함께 주거나, 거두려면 `update revoke <슬롯>`이다.
- 장치가 많으면 한 대, 몇 대, 나머지의 순서로 한다. 단계 사이에 `kw status`로 비정상 시작의 수가 0인지 본다.
- 되돌리는 방법은 셋이다: 확정 전이면 리셋, 확정 뒤이면 옛 `.img`를 `--downgrade`로 설치, 장치가 답하지 않으면 전원을 껐다 켠다.

파일을 받는 쉘 명령이면 무엇이든 `kw send`로 보낸다. 모듈이면 `-- insmod ...`, 여기서는 받기만 하는 시험용 명령 `take`다.

<!-- walk -->
```sh
python3 scripts/kw send --emu emu_m3:diag_shell include/kw/kw_err.h -- take $(wc -c < include/kw/kw_err.h)
```

## 장치에 연결하기

장치와 말하는 명령은 모두 같은 방법으로 연결한다.

| 옵션 | 뜻 |
|---|---|
| `--port 장치` | 직렬 포트. 속도는 `--baud`, 없으면 115200 |
| `--cmd 명령` | 표준 입출력이 콘솔인 프로그램. 디버그 프로브나 원격 접속 |
| `--emu 보드:이미지` | 시뮬레이터 |
| `--file 파일` | 저장해 둔 콘솔. `kw log`와 `kw crash`에서 |

한 포트는 한 프로그램만 쓴다. 터미널 프로그램을 닫고 명령을 실행한다. 이름과 문자열은 `--elf 파일`이나 `--release 디렉터리`에서 찾는다(`kw status`는 `--elf`만). 프로그램으로 읽을 때는 `--json`을 준다.

## 상태 보기

<!-- walk -->
```sh
python3 scripts/kw status --emu emu_m3:diag_shell
```

```text
crashes   record: none; abnormal starts in a row: 0; recovery level: normal
```

| 볼 것 | 정상 | 아니면 |
|---|---|---|
| `crashes` | 기록 없음, 0번 | `kw crash` |
| `start` | 기대한 리셋 이유와 슬롯 | [RUNBOOK.md](RUNBOOK.md)의 업데이트 |
| `stack used` / `of` | 여유가 64바이트보다 많다 | 스택을 키운다 |
| `device`의 `state` | `ready` | 그 이름의 오류 코드. 표는 [RUNBOOK.md](RUNBOOK.md#결과-코드) |
| `load` (`--watch 2`) | 유휴가 남아 있다 | 우선순위, 기다리지 않는 반복문 |

장비에서 주기적으로 모을 때는 `--json`이다. 적어도 비정상 시작의 수, 충돌 기록의 유무, 장치의 상태를 모은다.

## 로그

로그를 쓰는 법과 옵션은 [BUILD.md의 로그 읽기](../BUILD.md#로그-읽기)에 있다. 콘솔을 파일로 받아 두었다가 나중에 읽을 수 있다.

<!-- walk status=124 -->
```sh
python3 scripts/kw run emu_m3 diag_log -- --steps 40000000 < /dev/null > build/console.txt
```

<!-- walk -->
```sh
python3 scripts/kw log --file build/console.txt --elf build/emu_m3-make/images/diag_log/diag_log.elf
```

```text
err c0 pangolin before the console, 0000BEEF
```

`c0`은 코어 번호다. 실제 장치에서는 `kw log --port 장치 --release 묶음`이 `Ctrl-C`까지 이어서 보여 준다. 리셋 앞의 기록은 `KW_CFG_LOG_KEEP=1`인 이미지에서 `--history`로 본다.

## 죽은 까닭 알아내기

폴트, 치명적 오류, 감시에 걸린 것, `kw_recovery_panic()`은 원인, 레지스터, 스택의 일부를 데이터 RAM의 정해진 곳에 남긴다. 리셋 뒤에 어느 이미지가 돌든 읽을 수 있다. 전원이 끊기면 없어진다. 파티션 `crash`와 `KW_CFG_CRASH_SAVE=1`이 있으면 다음 시작이 저장 장치에 옮긴다. 저장본은 하나다. 새 기록을 옮기는 도중(지우기 시작부터 쓰기 끝까지)에 전원이 끊기면 옛 기록과 새 기록이 모두 없어진다. eMMC에서 `KW_CFG_CRASH_SIZE=512`와 `KW_CFG_EMMC_RELIABLE=1`이면 옛 것이나 새 것 중 하나가 남는다.

일부러 죽는 이미지로 해 본다. `undef`가 잘못된 명령을 실행해 칩이 리셋되고, 다시 시작한 펌웨어의 `crash`가 기록을 낸다.

<!-- walk -->
```sh
printf 'undef\ncrash\nquit\n' | python3 scripts/kw run emu_m3 crash -- --warm-resets 1 --steps 400000000 > build/crash.txt
python3 scripts/kw crash --file build/crash.txt --elf build/emu_m3-make/images/crash/crash.elf
```

```text
pc  undefined_instruction at main.c
```

실제 장치에서는 `kw crash --port 장치 --release 묶음`이다. 읽는 순서는 이렇다.

1. `cause`와 `action`: 무슨 일이었고 무엇을 했나. 뜻은 [RUNBOOK.md](RUNBOOK.md#충돌의-원인)에 있다.
2. `when`: `age`가 `the run before`면 방금 앞의 실행이다. 더 오래된 기록이면 이번 리셋과 관계없다.
3. `where`의 `pc`: 죽은 줄. `lr`과 그 아래는 **가능한** 호출자다. 스택에서 돌아갈 주소처럼 생긴 값을 모두 보이므로, 옛 값이 섞일 수 있다.
4. `notes`: 스택이 넘쳤나, 시험 중이었나.

기록을 저장했으면 `--clear`로 지운다. 남아 있으면 다음 기록과 헷갈린다. 시험 중에 죽은 기록은 새 이미지의 것이므로 **새 이미지의** 묶음으로 읽는다.

## 감시와 회복

**감시.** 스레드는 `kw_sup_register("이름", 제한 시간)`으로 등록하고, 한 바퀴 돌 때마다 `kw_sup_checkin()`을 부른다. 하나라도 늦으면 기록을 남기고 워치독을 더 먹이지 않는다. 제한 시간은 가장 오래 걸리는 정상 동작의 두 배쯤으로 한다. 플래시 지우기처럼 오래 걸리는 일 앞에서는 `kw_sup_unregister()`로 빠진다. `kw_sup_start()`와 `kw_wdt_service_start()`를 함께 쓰지 않는다.

**회복.** 원인마다 할 일을 `kw_recovery_rules[]`가 정한다. 기본은 모듈의 폴트면 그 모듈만 내리고, 나머지는 리셋이다. 비정상 시작이 이어지면 단계가 오른다.

| 단계 | 언제 | 펌웨어가 하는 일 |
|---|---|---|
| 보통 | 0번부터 | 모두 시작한다 |
| 안전 (`KW_RECOVERY_SAFE`) | `KW_CFG_RECOVERY_SAFE_AFTER`번 이어지면 | `kw_recovery_level()`을 보고 꼭 필요한 것만 시작한다. 업데이트와 콘솔은 남긴다 |
| 마지막 (`KW_RECOVERY_LAST`) | `KW_CFG_RECOVERY_HALT_AFTER`번 이어지면 | 감시가 워치독을 켜지 않고, 로더가 켜 둔 것은 끈다. 끌 수 없으면 먹인다. 다음 실패는 리셋하지 않고 멈춘다. 기록은 RAM에 남는다 |

`kw_crash_healthy()`가 수를 0으로 만든다. **제품이 정말 일을 하고 있을 때 부른다.** 너무 일찍 부르면 끝없이 리셋하고, 부르지 않으면 며칠에 한 번의 리셋이 쌓여 멈춘다.

## 현장에서 물건이 돌아왔을 때

1. **전원을 끄지 않는다.** 기록과 로그는 RAM에 있다.
2. 콘솔을 연결하고 차례로 저장한다.

   ```sh
   python3 scripts/kw status --port 장치 --json > status.json
   python3 scripts/kw crash --port 장치 --release 묶음 > crash.txt
   python3 scripts/kw log --port 장치 --release 묶음 --history > log.txt
   ```

3. 셋째는 `Ctrl-C`로 끝낸다. 빌드 ID가 맞는 묶음이 없으면 `status.json`의 빌드 ID로 묶음을 찾는다: `kw version <묶음>/<보드>/<이미지>.elf`.
4. 그다음에 전원을 껐다 켜고, 그래도 같은지 본다.
5. [RUNBOOK.md](RUNBOOK.md)의 증상 표로 간다.
