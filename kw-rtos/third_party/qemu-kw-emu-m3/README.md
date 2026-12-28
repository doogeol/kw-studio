# 머신 kw-emu-m3을 더하는 QEMU 패치

**이 디렉터리의 라이선스는 GPL-2.0-or-later다. 저장소의 나머지(Apache-2.0)와 다르다.** `0001-hw-arm-kw-emu-m3.patch`는 QEMU의 파생 저작물이다. 전문은 QEMU 소스 트리의 `COPYING`에 있다. 펌웨어에는 이 디렉터리의 어떤 것도 들어가지 않고, Apache-2.0 코드는 완성된 QEMU를 별도 프로그램으로 실행할 뿐이다. 빌드한 QEMU를 남에게 주려면 GPL에 따라 소스와 이 패치도 함께 제공해야 한다.

| 항목 | 값 |
|------|-----|
| QEMU | 11.2.0. 다른 버전에는 맞지 않을 수 있어 빌드 스크립트가 거절한다 |
| 소스 | <https://download.qemu.org/qemu-11.2.0.tar.xz> |
| SHA-256 | `baae6eac4a6dbeffaff194e23f0fe7f72514480071bb2d0f0e9b70c3b4aaded5` |
| 더하는 파일 | `hw/arm/kw-emu-m3.c`(머신), `configs/devices/arm-softmmu/kw.mak`(빌드할 머신 목록) |
| 고치는 파일 | `hw/arm/Kconfig`, `hw/arm/meson.build`에 몇 줄. `target/arm`은 건드리지 않는다 |

빌드와 실행 방법: [doc/qemu-smp.md](../../doc/qemu-smp.md)
