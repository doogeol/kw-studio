# Cortex-M3 16코어 검증 자료

먼저 [수정 결과와 남은 한계](VERIFICATION.md)를 확인한다. [요약 PDF](kw-rtos-qemu16-verification.pdf)에서는 측정값과 전후 차이를, [검증 자료](verification.zip)에서는 개별 기록과 재현 방법을 볼 수 있다.

| 항목 | 확인할 내용 |
|---|---|
| 직접 부팅 | [전체 빌드와 셸](https://github.com/doogeol/kw-studio/wiki/Start-QEMU-SMP)에서 `cores`, `irqs`, `ps`로 16코어 동작 확인 |
| 스케줄러 | [RR과 긴급 선점](https://github.com/doogeol/kw-studio/wiki/Kernel-Scheduler-SMP), 첫 실행, 고정 배치, 코어별 IPI |
| 화면 설정 | [120·240Hz VSYNC](https://github.com/doogeol/kw-studio/wiki/Kernel-VSync), 5·10% 구간과 경계 시각, 예약 깊이 |
| 플래시 | [앱 예제](../../../kw-rtos/doc/examples/flash_read.c)와 [다른 NOR 거부](https://github.com/doogeol/kw-studio/wiki/Dev-Flash-NOR#module-nor) |
| 수정 전 | [2026년 12월 29일 첫 점검](REPORT.md) · [당시 PDF](kw-rtos-qemu16-review.pdf) · [당시 측정 자료](evidence.zip) |

첫 점검은 [`1aad2b6`](https://github.com/doogeol/kw-studio/commit/1aad2b610bccb1bbe34fb876f5a10836f040215a)을 기준으로 당시의 문제와 수정 기준을 정리했다. 수정 전후 파일을 구분해 보관했다. ZIP 두 개는 서로 다른 디렉터리에 풀어야 한다.

## 검증 자료 확인

`verification.zip`을 풀고 그 디렉터리에서 실행한다.

```sh
python3 -B verify_evidence.py
```

Python 3.11 이상에서 표준 라이브러리만 사용해 파일 해시와 측정값을 대조한다. 실제 빌드와 재실행은 ZIP 안의 `README.md`를 따른다.

16코어 QEMU, 가상 SPI NOR가 연결된 M0·M3 시뮬레이터, 실물은 서로 다른 환경이다. 특히 240Hz의 5% 블랭킹은 약 208.33µs로, 긴급 실행의 2ms 상한보다 짧다. 실제 제품에서는 패널 타이밍과 버스 전송 시간을 다시 측정해야 한다.
