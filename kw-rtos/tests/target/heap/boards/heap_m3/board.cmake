# For tests/tools/test_heap_boards.py: the machine of qemu_m3 as if its chip had little RAM, in separate pieces. The suites
# of the kernel need more, and they are not built for this board (KW_QEMU_HEAP_ONLY).
set(KW_BOARD_BASE qemu_m3)
set(KW_BOARD_BOOT_BOARD_ID 0x0031)
set(KW_BOARD_SKIP_IMAGES modhost kern_suite_kernel kern_suite_ipc kern_suite_sched
    kern_heap_list kern_heap_tlsf kern_heap_engines kern_heap_model kern_ranges)
# As doc/heap.md advises for TLSF: the heap alone is compiled for speed. Derived boards inherit it.
set_property(GLOBAL APPEND PROPERTY KW_FILE_OPTIONS_${KW_ROOT}/kernel/kw_heap.c -O2)
