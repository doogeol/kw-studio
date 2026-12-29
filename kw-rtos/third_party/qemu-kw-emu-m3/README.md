# QEMU 머신 kw-emu-m3

**이 디렉터리의 라이선스는 GPL-2.0-or-later다. 저장소의 나머지(Apache-2.0)와 다르다.** 이곳의 머신 소스와 패치는 QEMU의 파생 저작물이다. 전문은 QEMU 소스 트리의 `COPYING`에 있다. 펌웨어에는 이 디렉터리의 어떤 것도 들어가지 않고, Apache-2.0 코드는 완성된 QEMU를 별도 프로그램으로 실행할 뿐이다. 빌드한 QEMU를 남에게 주려면 GPL에 따라 소스와 이 패치도 함께 제공해야 한다.

| 항목 | 값 |
|------|-----|
| QEMU | 11.2.0. 다른 버전에는 맞지 않을 수 있어 빌드 스크립트가 거절한다 |
| Git | <https://gitlab.com/qemu-project/qemu.git>, `v11.2.0` (커밋 `88504569ca0b866453260fbc01f7990bbbf40b47`) |
| 선택 사항인 압축 파일 | <https://download.qemu.org/qemu-11.2.0.tar.xz> |
| SHA-256 | `baae6eac4a6dbeffaff194e23f0fe7f72514480071bb2d0f0e9b70c3b4aaded5` |
| 더하는 파일 | `hw/arm/kw-emu-m3.c`(머신), `configs/devices/arm-softmmu/kw.mak`(빌드할 머신 목록) |
| 고치는 파일 | `hw/arm/Kconfig`, `hw/arm/meson.build`에 머신을 등록한다. `hw/intc/armv7m_nvic.c`에서 ICTR을 계산할 때 마지막 32개 미만의 라인도 한 그룹으로 센다. 외부 라인 240개면 8그룹이다 |

`target/arm/cpu.h`와 `target/arm/tcg/`의 패치는 `kw-emu-m3`가 요청한 CPU에서만 멀티스레드 `YIELD`를 호스트 스레드 양보로 변환한다. `mt-yield=off`로 끌 수 있다. 단일 스레드 실행과 다른 보드는 기존 경로를 따른다.

## 수정과 추가

1. [머신 코드](files/hw/arm/kw-emu-m3.c)와 [빌드할 기계 목록](files/configs/devices/arm-softmmu/kw.mak)을 직접 편집한다.
2. 새 파일은 `files/` 아래에 QEMU와 같은 상대 경로로 추가한다. 빌드 스크립트가 QEMU 작업 트리에 심볼릭 링크를 만든다. upstream 파일과 경로가 겹치면 덮어쓰지 않고 멈춘다.
3. 기존 QEMU 파일을 바꿀 때는 `kw-rtos/build/kwqemu/src/qemu-11.2.0`에서 편집하고 `git diff`로 확인한다. 다른 환경에서도 재현하려면 [등록 패치](0001-hw-arm-kw-emu-m3.patch)에 해당 변경을 포함한다. 패치를 고칠 때는 적용된 작업 트리를 그대로 두고 저장소의 패치만 편집하거나 별도 트리에서 diff를 만든다. 다음 빌드에서 이전 패치를 되돌린 뒤 새 패치를 적용한다.
4. `kw-rtos`에서 `python3 scripts/kw run qemu_m3_c16 smp_stress_swlock`으로 다시 실행한다. 커밋할 파일은 이 디렉터리의 소스와 패치다.

[빌드와 실행 방법](../../doc/qemu-smp.md)
