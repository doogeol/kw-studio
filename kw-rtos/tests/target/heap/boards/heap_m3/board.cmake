# For tests/tools/test_heap_boards.py: the machine of qemu_m3 as if its chip had little RAM, in separate pieces. The suites
# of the kernel need more, and they are not built for this board (KW_QEMU_HEAP_ONLY).
# tests/tools/test_heap_boards.py에서 qemu_m3 장비의 칩에 여러 조각으로 나뉜 작은 RAM이 있는 것처럼 쓴다. 커널 테스트 모음은 더
# 많은 공간이 필요해 이 보드용으로 빌드하지 않는다(KW_QEMU_HEAP_ONLY).
set(KW_BOARD_BASE qemu_m3)
set(KW_BOARD_BOOT_BOARD_ID 0x0031)
set(KW_BOARD_SKIP_IMAGES modhost kern_suite_kernel kern_suite_ipc kern_suite_sched
    kern_heap_list kern_heap_tlsf kern_heap_engines kern_heap_model kern_ranges)
# As doc/heap.md advises for TLSF: the heap alone is compiled for speed. Derived boards inherit it.
# doc/heap.md의 TLSF 권장 사항에 따라 힙만 속도 위주로 컴파일한다. 파생 보드도 이 설정을 상속한다.
set_property(GLOBAL APPEND PROPERTY KW_FILE_OPTIONS_${KW_ROOT}/kernel/kw_heap.c -O2)
