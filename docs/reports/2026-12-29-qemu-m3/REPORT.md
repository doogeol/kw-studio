# QEMU Cortex-M3 16코어와 kw-rtos 후속 점검

2026년 12월 29일 KST · [kw-studio `main` / 1aad2b6](https://github.com/doogeol/kw-studio/commit/1aad2b610bccb1bbe34fb876f5a10836f040215a) · `qemu_m3_c16`

[인쇄용 PDF](kw-rtos-qemu16-review.pdf) · [시험 코드, 원시 로그와 통계](evidence.zip)

## 먼저 고칠 부분

**수신 큐가 비었을 때 과부하 판정에 쓰는 횟수를 초기화하는 작업을 가장 먼저 권한다.** 코어 7이 네 건씩 처리하고 충분히 쉬어도, 과거의 처리 횟수가 다음 요청에 영향을 줬다. 같은 다섯 번째 요청의 지연이 103µs에서 1,018µs로 늘었다. 1틱 기한을 둔 별도 시험에서는 마지막 깨우기가 9회 모두 만료됐다. 격리된 복제본에서 초기화 조건만 바꾸자 9회 모두 제때 깨어났다.

기본 설정의 전체 빌드, 부팅, 셸과 기존 시험은 정상이다. 펌웨어와 QEMU를 별도 복제본에서 검사했다. 비교용 변경은 원본 커널에 적용하지 않았다. 이번 검토의 우선순위는 실행 중 기한에 미치는 영향, 설정 오류의 발견 시점, 성능을 판단할 수 있는 근거 순으로 정했다.

| 순서 | 우선순위 | 확인한 사항 | 다음 변경의 통과 기준 |
|---|---|---|---|
| 1 | P1 | 빈 큐에서도 처리 횟수가 남아 수면 기한이 만료됨 | 짧은 대기 9회 모두 성공, 지속 포화 시 일반 스레드 진행 유지 |
| 2 | P2 | 보드 설정과 QEMU 배선이 달라도 빌드 가능 | 잘못된 IPI 주소와 콘솔 IRQ를 실행 전에 거부 |
| 3 | P2 | 패킷 기능이 없는 구형 QEMU가 사전 검사 통과 | 이미지에 필요한 머신 속성 검사, 기존 모드 호환 유지 |
| 4 | P2 | 실제 장치 부하는 콘솔 한 곳에서만 관찰 가능 | 서로 다른 코어의 장치 2개 이상에서 발생·처리 건수와 지연 대조 |
| 5 | P2 | 현재 성능 시험에서 패킷 깨우기 자체의 지연은 빠짐 | 유효 토큰 단건·15건의 중앙값, p95, p99와 만료 건수 기록 |
| 6 | P2 | 저장소에 활성화된 GitHub Actions 워크플로 없음 | PR에서 16코어 빌드와 핵심 시험이 실행되고 고의 실패를 감지 |
| 7 | P3 | `smp_demo`의 프로젝트 크기 한도까지 208바이트 | 크기 변화와 남은 예산을 매번 표시하고 한도 초과 차단 |

P1은 다음 커널 변경에서 우선 처리할 항목이다. P2는 보드 확장과 반복 개발을 위해 필요한 항목, P3는 크기 관리 항목이다. 1~3번은 조건을 만들어 직접 재현했다. 4~7번은 적용 범위와 검증이 부족한 지점이다.

## 1. 과거의 요청 때문에 새 깨우기가 늦어짐

### 재현 조건과 원인

코어 0이 코어 7에서 실제로 잠든 스레드에 **5 → 4 → 4 → 4 → 5건**을 보냈다. 매 묶음 전 큐 깊이가 0인지 확인하고, 사이마다 6틱씩 쉬었다. 무기한 대기 시험에서는 기존 `smp_wake`와 같은 수신 알림 마스크로 묶음을 만든 뒤 해제 직전부터 다섯 번째로 보낸 토큰의 스레드가 돌아올 때까지 측정했다. `icount shift=3`에서 직전 묶음의 처리가 끝난 뒤 다음 묶음을 준비하기까지 5,841~5,872µs가 지났다.

[`kw_ipi_drain()`](https://github.com/doogeol/kw-studio/blob/1aad2b610bccb1bbe34fb876f5a10836f040215a/kw-rtos/kernel/kw_smp.c#L139-L171)은 PendSV 한 번에 최대 4건을 처리한다. 4건 미만을 꺼내면 연속 처리 횟수를 지우고 정확히 4건이면 큐가 비어도 횟수를 올린다. 다음 묶음 직전 횟수는 `0 → 0 → 1 → 2 → 3`이었다. 마지막 묶음의 첫 4건을 처리하는 순간 과부하 조건이 성립해 다섯 번째 요청을 [두 번째 로컬 SysTick까지](https://github.com/doogeol/kw-studio/blob/1aad2b610bccb1bbe34fb876f5a10836f040215a/kw-rtos/kernel/kw_kernel.c#L1074-L1077) 미뤘다.

**시험 A · 기한 없는 대기** — 고정한 조건에서 22건 모두 전달됐고 무효 처리 건수는 0이다. 아래 값은 가상 시간이다.

| 틱 주파수 | 첫 묶음의 다섯 번째 | 마지막 묶음의 다섯 번째 | 빈 큐에서 횟수를 초기화한 복제본의 마지막 요청 |
|---:|---:|---:|---:|
| 100Hz | 103µs | 10,018µs | 103µs |
| 250Hz | 103µs | 4,018µs | 103µs |
| 1,000Hz 기본값 | 103µs | 1,018µs | 103µs |
| 2,000Hz | 103µs | 518µs | 103µs |

주파수별로 같은 프로그램을 두 번씩 실행했다. 호스트 스레드 16개를 쓰는 `mt`에서도 기본 코드는 20회 모두 마지막 요청이 첫 요청보다 느렸다. 각 묶음의 다섯 번째 요청 중앙값은 529.5µs와 2,945µs였다. 호스트 스케줄링이 개입하므로 이 수치를 실물 칩의 지연 보장값으로 쓸 수 없다.

**시험 B · 1틱 대기** — 수신함 마스크 레지스터를 조작하지 않고 코어 7의 로컬 인터럽트를 잠깐 막은 동안 코어 0이 공개 API로 요청을 보냈다. 각 5건 묶음의 다섯 번째 스레드만 1틱을 기다렸다. `shift=3`에서 로컬 마스킹은 두 번 모두 10µs였다. 다섯 번째 스레드의 수면 호출 직전부터 전송 수락까지는 두 번 모두 32µs였다.

| 관측 항목 | 현재 `main` | 대조용 복제본 |
|---|---:|---:|
| 첫 묶음의 다섯 번째 대기 만료 | 0/9 | 0/9 |
| 마지막 묶음의 다섯 번째 대기 만료 | **9/9** | **0/9** |
| 실행당 수락 / 유효 처리 / 만료 후 폐기 | 22 / 21 / 1 | 22 / 22 / 0 |
| 기존 `check-qemu` | 35/35 | 35/35 |

`icount shift=0,3,4`에서 각각 3회 반복했다. [`kw_ipi_wake()`](https://github.com/doogeol/kw-studio/blob/1aad2b610bccb1bbe34fb876f5a10836f040215a/kw-rtos/include/kw/kw_ipi.h#L29-L46)의 `KW_OK`는 수락을 뜻한다. 대기 기한이 먼저 지나면 수신 측은 패킷을 정상적으로 폐기한다. 이번 문제는 유휴 구간 뒤에도 과부하 제한을 걸어 이 상황을 유발한다는 점이다. 수락된 패킷의 집계 누락은 없었다.

**수정 방향** — 4건을 처리한 직후에도 FIFO에 대기 요청이 남았을 때만 연속 처리 횟수를 더한다. 전후 한 줄의 차이를 `probes/compare-only.diff`에 담았다. 이 변경은 원인 확인용이다. 반영할 때는 마지막 POP과 새 SEND가 겹치는 경우, 15개 송신 코어가 계속 채우는 경우, 64개 슬롯 재사용, CALL·RESCHED 동시 진행을 함께 검사한다. 연속 포화 중 일반 스레드가 진행하고 모든 송신이 끝난 뒤 `wakes = delivered + stale`가 성립해야 한다.

근거 파일은 `logs/12-bursts.log`, `13-bursts-mt.log`, `19-deadline.log`, `22~25`, `57-sweep-*.log`다.

## 2. 보드 설정과 QEMU 배선이 달라도 빌드됨

[기본 보드](https://github.com/doogeol/kw-studio/blob/1aad2b610bccb1bbe34fb876f5a10836f040215a/kw-rtos/boards/qemu_m3_c16/board.dts#L21-L27)의 IPI 레지스터는 `0x40001000`부터 `0x300`바이트이며, [콘솔](https://github.com/doogeol/kw-studio/blob/1aad2b610bccb1bbe34fb876f5a10836f040215a/kw-rtos/boards/qemu_m3_c16/console-irq.overlay.dts#L3-L7)은 IRQ 0을 사용한다. [QEMU 머신](https://github.com/doogeol/kw-studio/blob/1aad2b610bccb1bbe34fb876f5a10836f040215a/kw-rtos/third_party/qemu-kw-emu-m3/files/hw/arm/kw-emu-m3.c#L72-L78)은 주소를 고정하고 [콘솔 신호를 CPU 0의 IRQ 0에 연결한다](https://github.com/doogeol/kw-studio/blob/1aad2b610bccb1bbe34fb876f5a10836f040215a/kw-rtos/third_party/qemu-kw-emu-m3/files/hw/arm/kw-emu-m3.c#L149-L153).

| 단독으로 바꾼 조건 | 빌드 결과 | 실행 결과 |
|---|---|---|
| 기본 설정 | 성공 | 240개 송수신 조합 통과, `irqs` 응답 |
| 노드 이름은 유지하고 `reg` 주소만 변경 | 설정 단계에서 거부 | 노드 주소와 `reg`의 불일치를 이미 검사함 |
| 노드 이름과 `reg` 모두 `0x4000A000`으로 변경 | 성공 | 두 번 모두 부트 스텁 종료 `0xB0E`, 조합 0/240 |
| 콘솔 `interrupts`만 `<1 3>`으로 변경 | 성공 | `mt`와 `icount` 모두 4초 안에 셸 프롬프트가 나타나지 않음 |

[장치 트리 검사](https://github.com/doogeol/kw-studio/blob/1aad2b610bccb1bbe34fb876f5a10836f040215a/kw-rtos/scripts/kwdt/model.py#L889-L901)는 인터럽트 개수, 순서, 우선순위와 레지스터 블록의 최소 크기를 본다. [실행기](https://github.com/doogeol/kw-studio/blob/1aad2b610bccb1bbe34fb876f5a10836f040215a/kw-rtos/tests/emu/qemu/run_qemu_smp.py#L57-L67)는 패킷 모드를 켜면서 주소와 콘솔 배선을 대조하지 않는다. [부트 스텁](https://github.com/doogeol/kw-studio/blob/1aad2b610bccb1bbe34fb876f5a10836f040215a/kw-rtos/tests/target/kernel/stub.S#L1-L15)의 `0xB0E`는 예외 처리용 벡터 테이블을 아직 찾을 수 없는 경로의 종료 코드다.

**권고** — `kw-emu-m3` 보드 전용 검사에서 버스 주소 변환 후의 IPI 시작 주소와 콘솔의 IRQ 번호·담당 코어를 확인한다. 빌드 단계 또는 QEMU 실행 전에 이미지 이름, 기대값, 설정값을 함께 출력한다. 일반 DT 검사에 고정 주소를 강제하면 다른 보드에 영향을 주므로 적용 대상을 한정한다. 기본 보드, 32라인 기존 모드, 잘못된 주소와 배선을 모두 회귀 시험에 넣는다.

근거 파일은 `probes/review_base.overlay.dts`, `logs/15-address-mismatch.log`, `16-mmio.log`, `49-console.log`다.

## 3. 구형 QEMU와 가상환경 문제를 미리 구분하기 어려움

같은 `11.2.0`을 표시하는 두 실행 파일로 `KW_QEMU_SMP`를 바꿔 보았다.

| 검사 | 현재 전용 QEMU | 패킷 도입 전 QEMU |
|---|---|---|
| `kw doctor --require qemu_m3_c16` | OK | OK |
| `scripts/kwqemu_build.py`의 실행 파일 확인 | 통과 | 통과 |
| `smp_bench_legacy` 32라인 | 통과 | 통과 |
| `smp_routes` 240라인 | 240/240 | `ipi-packet` 속성이 없어 시작 실패 |

[`kw doctor`](https://github.com/doogeol/kw-studio/blob/1aad2b610bccb1bbe34fb876f5a10836f040215a/kw-rtos/scripts/kwcli/doctor.py#L55-L74)는 보드를 컴파일할 수 있는지 판단한다. [QEMU 확인 함수](https://github.com/doogeol/kw-studio/blob/1aad2b610bccb1bbe34fb876f5a10836f040215a/kw-rtos/scripts/kwqemu_build.py#L105-L109)는 머신 목록에 `kw-emu-m3`가 있는지만 본다. 패킷 모드 이미지를 실행할 때 `-M kw-emu-m3,help`에 필요한 속성이 있는지도 확인하면 선택한 바이너리와 문제를 즉시 알려줄 수 있다. 패킷을 쓰지 않는 이미지에는 기존 모드를 허용한다.

**이전 `VENV creation subprocess failed` 증상** — 이 호스트에서는 Python 3.15.3으로 QEMU의 `mkvenv.py create`와 새 디렉터리의 QEMU 빌드가 모두 성공했다. 이전 실패 당시의 하위 명령과 표준 오류가 없어 과거 원인은 확정하지 않았다. 재발 시 `mkvenv subprocess failed` 앞뒤의 `cmd`, `returncode`, `stdout`, `stderr`와 configure가 선택한 Python 경로를 함께 남기도록 안내를 추가한다. 기존 트리를 지우기 전에 새 임시 경로에서 환경 생성을 비교하면 원인 구분에 도움이 된다.

`kw-rtos`에서 현재 실행 파일과 가상환경만 점검할 때 다음 명령을 사용할 수 있다. 마지막 명령은 QEMU Git 소스가 이미 준비된 상태에서 실행한다.

```sh
python3 -B scripts/kw doctor --require qemu_m3_c16
QEMU=$(python3 -B scripts/kwqemu_build.py --jobs 8)
"$QEMU" -M kw-emu-m3,help | grep ipi-packet
python3 -B build/kwqemu/src/qemu-11.2.0/python/scripts/mkvenv.py create "$(mktemp -d)/pyvenv"
```

외부 바이너리가 오래됐다면 [현재 실행 안내](https://github.com/doogeol/kw-studio/blob/1aad2b610bccb1bbe34fb876f5a10836f040215a/kw-rtos/doc/qemu-smp.md#L66-L71)대로 `unset KW_QEMU_SMP` 후 저장소의 자동 빌드를 사용한다. 자동 빌드에서 Python이 실패한 경우에는 앞의 진단 로그를 먼저 확인한다.

근거 파일은 `logs/32-venv.log`, `48-abi.log`, `51~55`다.

## 4. IRQ 배정표만으로 실제 부하 분산을 판단하기 어려움

`native_mod`에서 전역 틱은 CPU 1, 콘솔 IRQ 0은 CPU 0, 전용 IPI는 각 CPU의 `224 + CPU 번호`다. 일반 장치용 IRQ 0~223은 [번호를 16으로 나눈 나머지](https://github.com/doogeol/kw-studio/blob/1aad2b610bccb1bbe34fb876f5a10836f040215a/kw-rtos/boards/qemu_m3_c16/kw_irq_affinity.h#L6-L9)에 따라 코어당 14개씩 배정된다. 이 224개 라인은 [소프트웨어로 pending을 걸어](https://github.com/doogeol/kw-studio/blob/1aad2b610bccb1bbe34fb876f5a10836f040215a/kw-rtos/tests/target/qemu_smp/irq.c#L40-L78) 지정된 코어의 실행을 확인한다.

실제 `native_mod` 장치 목록에는 콘솔 한 개만 등록돼 있다. [셸 `irqs`](https://github.com/doogeol/kw-studio/blob/1aad2b610bccb1bbe34fb876f5a10836f040215a/kw-rtos/samples/native/main.c#L26-L53)의 위쪽 표에는 미연결 라인도 포함된다. 아래쪽 마지막 `IRQs` 열은 [IPI 신호가 올라간 횟수](https://github.com/doogeol/kw-studio/blob/1aad2b610bccb1bbe34fb876f5a10836f040215a/kw-rtos/third_party/qemu-kw-emu-m3/files/hw/arm/kw-emu-m3.c#L236-L246)다. 이 수치로 장치별 ISR 처리 시간이나 전체 CPU 사용률을 계산할 수 없다.

**권고** — 서로 다른 코어로 연결한 두 개 이상의 주기적 장치 신호를 발생시킨다. 발생 횟수, 담당 코어, ISR 진입 횟수, 병합·누락 건수와 대기 시간 분포를 기록한다. 저부하에서는 한 번 발생시켜 완료를 확인한 후 다음 신호를 보낸다. 고부하에서는 신호 병합 규칙을 기준으로 대조한다. `irqs` 표에는 실제 연결 장치와 예약 라인을 구분하고 마지막 열을 `IPI_ASSERT`로 표시한다.

근거 파일은 `logs/00-context.log`와 `43-shell.log`다.

## 5. 실제 패킷 경로의 지연을 회귀 시험에 넣을 필요가 있음

[기존 벤치마크](https://github.com/doogeol/kw-studio/blob/1aad2b610bccb1bbe34fb876f5a10836f040215a/kw-rtos/tests/target/qemu_smp/bench.c#L112-L128)는 세마포어로 원격 스레드를 깨운다. [포화 시험](https://github.com/doogeol/kw-studio/blob/1aad2b610bccb1bbe34fb876f5a10836f040215a/kw-rtos/tests/target/qemu_smp/pressure.c#L14-L57)은 대기자가 없는 토큰을 보내 일반 스레드가 계속 실행되는지 확인한다. 기존 `smp_wake`와 `smp_slots`는 유효한 대기를 실제로 깨우지만 지연 분포를 검사하지 않는다. 현재 `samples/` C 코드에는 `kw_ipi_sleep`과 `kw_ipi_wake`를 직접 쓰는 예제도 없다.

### 코어 0에서 코어 7로 한 건씩 전송

같은 스레드가 대기에 들어간 것을 확인한 뒤 전송 API 직전부터 송신자가 상대의 실행 표시를 볼 때까지 측정했다. 토큰을 구하는 시간은 제외했다. 세마포어와 패킷은 서로 다른 기능이므로 호출을 일괄 교체할 근거로 사용하기 어렵다.

| 모드 | 경로 | 경로별 표본 | 중앙값 | p95 | p99 |
|---|---|---:|---:|---:|---:|
| `icount shift=3` | `kw_sem_give` | 512 | 24µs | 24µs | 27µs |
| `icount shift=3` | `kw_ipi_wake` | 512 | 17µs | 18µs | 24µs |
| `mt` 10회 합산 | `kw_sem_give` | 5,120 | 17µs | 43µs | 191µs |
| `mt` 10회 합산 | `kw_ipi_wake` | 5,120 | 15µs | 38µs | 193µs |

### 한 코어로 모을 때와 목적지별로 나눌 때

CPU 0이 매회 CPU 1~15에 고정된 스레드 15개를 깨웠다. **수신함만** CPU 7 한 곳 또는 각 스레드의 실행 코어로 바꾸고, 첫 전송부터 15개 모두의 실행 표시를 확인할 때까지 측정했다. 이 시험은 커널의 패킷 전달 경로를 비교한다. 주변장치 IRQ 부하는 별도 측정이 필요하다.

| 모드 | 수신함 | 경로별 묶음 수 | 중앙값 | p95 | p99 | 1ms 초과 |
|---|---|---:|---:|---:|---:|---:|
| `icount shift=3` | CPU 7 집중 | 128 | 225µs | 313µs | 1,311µs | 2 |
| `icount shift=3` | 실행 코어로 분산 | 128 | 264µs | 306µs | 312µs | 0 |
| `mt` 10회 합산 | CPU 7 집중 | 1,280 | 817µs | 1,224µs | 2,342µs | 220 |
| `mt` 10회 합산 | 실행 코어로 분산 | 1,280 | 677.5µs | 1,467µs | 2,465µs | 184 |

각 실행에서 전체 3,840건이 전달됐고 포화와 무효 처리는 0건이었다. `shift=3`에서 경로당 1,920건을 보냈을 때 IPI 신호 상승은 집중 2,310회, 분산 1,920회였다. 분산 시 약 16.9% 줄었다. 반면 동일 조건의 중앙값은 집중 경로가 낮았고, `mt`의 p99는 분산 경로가 더 높았다. **모든 부하에서 분산이 더 빠르다는 결론은 보류한다.** 1번 대조용 변경만 적용해도 `shift=3` 집중 경로의 p99가 1,311µs에서 324µs로 줄고 1ms 초과는 0회였다.

두 시험 모두 A→B→B→A 순서로 구성했다. 단건은 구간당 256건, 묶음은 구간당 64회다. `icount`는 같은 설정을 3회 반복했다. 표에 실은 `shift=3`의 최초 세 실행은 표본 배열이 일치해 첫 실행만 집계했다. 별도 복제본에서 전용 QEMU를 다시 빌드해 독립적으로 재현했을 때는 단건 세마포어의 p99가 26~27µs로 1µs 차이를 보였다. 이때도 패킷 단건 p99는 24µs, 집중·분산 묶음의 p99는 각각 1,311µs와 312µs였다. `mt`는 10회 전체 표본을 합쳤다. p95와 p99는 오름차순 표본의 해당 백분위 순위를 올림해 구했다. 128개 표본의 p99는 두 번째로 큰 값이어서 일부 지연에 민감하다.

**권고** — `review_cost`와 `review_fan`의 유효 토큰 경로를 정규 시험에 추가한다. `icount`에서는 전달 건수와 지연 기준을 관리하고 `mt`에서는 여러 실행의 분포를 기록한다. 예제에서는 수락, 완료, 포화 시 재시도와 만료를 따로 보여준다.

근거 파일은 `probes/review_cost.c`, `review_fan.c`, `logs/31-latency.log`, `35~41`, `summary.json`이다.

## 6. 16코어 회귀 시험이 PR에서 자동으로 실행되지 않음

기준 커밋의 `.github/workflows/`에 추적 파일이 0개다. [`ci/github/kw-rtos.yml`](https://github.com/doogeol/kw-studio/blob/1aad2b610bccb1bbe34fb876f5a10836f040215a/kw-rtos/ci/github/kw-rtos.yml#L1-L31)은 비활성 템플릿이며 액션 두 곳과 [툴체인 한 곳](https://github.com/doogeol/kw-studio/blob/1aad2b610bccb1bbe34fb876f5a10836f040215a/kw-rtos/ci/github/toolchain.sh#L11)에 `PIN-ME`가 남았다. 명시적인 `check-qemu` 단계도 없다. 저장소 밖의 별도 CI 운영 여부는 확인 범위에서 제외했다.

**권고** — PR마다 패킷 경로, IRQ 분산, 수면 기한과 셸을 검사한다. 병합 전 또는 정기 전체 검사에서는 35개 시험과 비교용 테스트를 실행한다. QEMU 소스 버전, 등록 패치, 머신 파일, 빌드 옵션과 호스트 환경을 캐시 키에 반영한다. 통과 기준은 관련 변경에서 검사 결과가 표시되고, 과거의 카운터 동작을 다시 넣은 시험 브랜치가 실패하는 것이다. 기존의 고의 실패용 `smp_planted` 계열은 원래 판정 규칙을 유지한다.

근거 파일은 `logs/00-context.log`, `47-host.log`와 `55-fresh-ctest.log`다.

## 7. 작은 데모의 코드 크기 예산이 빠듯함

| 이미지 | 현재 로드 크기 | 프로젝트 한도 | 남은 예산 | 대조용 변경 후 남는 예산 |
|---|---:|---:|---:|---:|
| `smp_demo` | 14,128 B | 14,336 B | 208 B | 188 B |
| `native` | 14,880 B | 15,360 B | 480 B | 460 B |
| `smp_demo_lto` | 12,824 B | 13,312 B | 488 B | 476 B |
| `native_mod` 셸 | 34,428 B | 114,688 B | 80,260 B | 80,240 B |

`smp_demo`는 [프로젝트 예산](https://github.com/doogeol/kw-studio/blob/1aad2b610bccb1bbe34fb876f5a10836f040215a/kw-rtos/boards/qemu_m3_c16/budgets.conf#L5-L7)의 98.55%를 사용한다. 해당 이미지의 실제 로드 가능 영역은 114,688바이트다. 셸을 실행하는 `native_mod`에는 여유가 있다. 공통 커널에 계측을 추가할 때에는 작은 이미지의 변화량도 보이게 하고, 상세 통계는 별도 빌드 옵션으로 분리하는 편이 좋다. 현재 예산은 그대로 유지했다.

근거 파일은 전체 56개 이미지의 `budgets.csv`다.

## 검증 범위와 재현

| 검사 | 결과 |
|---|---|
| 기준 커밋에서 16코어 펌웨어 전체 빌드 | `.bin` 56개 생성, 기존 작업 디렉터리의 동일 이름 파일과 56/56 일치 |
| 외부 인터럽트 벡터 | 패킷 이미지 49개 × 240, 기존 모드 2개 × 32로 11,824개 일치. 단일 코어 이미지 5개에 IPI 핸들러 없음 |
| QEMU 회귀 시험 | 사전 빌드된 전용 QEMU 35/35, 새로 빌드한 전용 QEMU 35/35, 대조용 커널 35/35 |
| 라우팅과 셸 | 서로 다른 CPU의 16 × 15 조합 240개 통과. `native_mod`에서 `irqs` 응답 후 프롬프트 복귀, `kw_irq_spurious = 0` |
| 관련 호스트 시험 | DT 모델 57, 생성기 9, QEMU 빌드 도구 5, doctor 9, 문서 12, CI 템플릿 7, 포트 검사 30으로 총 129/129 통과 |
| 빌드 환경 | macOS 27.2.1 arm64, Python 3.15.3, CMake 3.30.1, Ninja 1.13.2, Arm GNU 13.3.1, QEMU 11.2.0 |

신규 QEMU 빌드는 로컬에 보관한 공식 Git 커밋 `88504569ca0b866453260fbc01f7990bbbf40b47`과 4개 하위 프로젝트 소스를 사용했다. 새 빌드 디렉터리에서 가상환경을 만들고 이 저장소의 머신 소스와 패치를 적용했다. 8개 병렬 작업으로 첫 실행 36.323초, 직후 재사용 0.231초가 걸렸다. 네트워크 다운로드 시간을 제외한 한 호스트의 단일 측정이다. macOS 26.5 대상 빌드와 27.0용 라이브러리 사이에 링커 경고 11건이 있었고 현재 호스트에서 링크와 실행은 성공했다. 펌웨어 모듈 예제의 선택적 `demo_new_feature` 약한 참조 경고 2건도 남았다.

이번 범위는 16코어 QEMU·커널 경로 및 관련 호스트 시험이다. 실물 칩의 사이클, 다중 주변장치 부하, 전체 호스트 시험, ROM에서 BL1을 거치는 부팅 체인, 최초 원격 다운로드와 다른 운영체제는 새로 검증하지 않았다. 기존 [QEMU의 한계](https://github.com/doogeol/kw-studio/blob/1aad2b610bccb1bbe34fb876f5a10836f040215a/kw-rtos/doc/qemu-smp.md#L156-L165)도 함께 적용된다.

### 검증 순서

압축을 푼 `evidence.zip`의 최상위 디렉터리에서 실행한다. `--repo`에는 기준 커밋을 보유한 저장소 최상위 경로를, `--out`에는 아직 존재하지 않는 경로를 지정한다. 전용 QEMU와 Arm GNU, CMake, Ninja, Git, Python 3.11 이상, tar와 patch가 필요하다.

```sh
python3 -B measure.py
python3 -B replay.py --repo /path/to/kw-studio --out /tmp/kw16-quick
python3 -B replay.py --repo /path/to/kw-studio --out /tmp/kw16-full --full
```

첫 줄은 포함된 로그를 재집계한다. 두 번째 줄은 임시 디렉터리에서 기준 커밋과 대조용 커널을 각각 빌드해 1번을 확인한다. 마지막 줄은 전체 시험과 추가 부하·설정 시험을 수행한다. 구형 전용 QEMU 파일이 있다면 `--old /path/to/old-qemu-system-arm`을 추가해 속성 누락까지 확인할 수 있다. 재현 스크립트의 정상 종료는 관측한 차이가 재현됐다는 뜻이다. 비정상 설정 시험은 예상한 실패를 확인한다. 패키지의 빠른 재현과 전체 재현을 각각 실행해 검증했다. 두 번째 전체 측정 기록은 `replication/`에 별도로 뒀다.

먼저 1번의 짧은 대기 시험과 과부하 시험을 같은 변경에 넣고, 다음으로 2~3번의 실행 전 검사와 6번의 자동 검증을 연결한다. 이후 4~5번의 계측을 추가하면서 7번의 크기 예산을 함께 점검하는 순서를 권한다.
