# The heap as firmware: the tests of the host with each engine; both engines side by side, two million operations (a TLSF
# block has 8k + 4 bytes on a 32-bit CPU only); kw_malloc() on all the RAM that an image leaves. Included by
# ../qemu/CMakeLists.txt, whose functions it uses.
set(engines list tlsf)
foreach(tlsf 0 1)
  list(GET engines ${tlsf} engine)
  if(kern_malloc_${engine} IN_LIST KW_BOARD_SKIP_IMAGES)         # code RAM that takes no module
    continue()
  endif()
  kw_add_image(kern_malloc_${engine} COMPONENTS ${components} libgcc module SOURCES ../heap/malloc.c ../heap/heap_app.c
    CONFIG KW_CFG_SYS_HEAP=1 KW_CFG_HEAP_TLSF=${tlsf} KW_CFG_MODULES=1 KW_CFG_DRIVER_MODEL=0
    PIN ${KW_PINS_ONE_CORE} EXPORTS ALL)
  foreach(module heap_drv heap_app)
    kw_add_module(${module}_${engine} FIRMWARE kern_malloc_${engine} SOURCES ../heap/${module}.c)
    add_dependencies(kern_malloc_${engine} ${module}_${engine})     # the program reads the file while it runs
    get_target_property(file_${module} ${module}_${engine} KW_MODULE_FILE)
  endforeach()
  qemu_defines(kern_malloc_${engine} "DRIVER_FILE=\"${file_heap_drv}\"" "PROGRAM_FILE=\"${file_heap_app}\"")
  qemu_test(kern_malloc_${engine} kern_malloc_${engine} shift=5,6 expect=failed_at:0,loaded:4,heap_bytes:+)
endforeach()
if(KW_QEMU_HEAP_ONLY)                                # little RAM, as a chip has it: no room for the memory of the suites
  return()
endif()

set(tests ${KW_ROOT}/tests/kernel)
set(heap_config ${suite} KW_CFG_DRIVER_MODEL=0 KW_CFG_HANDLER_STACK_SIZE=1024 KW_CFG_MEM_STATS=1)
foreach(tlsf 0 1)
  list(GET engines ${tlsf} engine)
  suite_image(kern_heap_${engine} ${tests}/test_heap.c ${KW_ROOT}/tests/harness/kw_test_pool.c
    CONFIG ${heap_config} KW_CFG_HEAP_TLSF=${tlsf})
  suite_test(kern_heap_${engine} 9)
endforeach()
set_source_files_properties(${tests}/heap_engine_tlsf.c PROPERTIES COMPILE_OPTIONS -I${KW_ROOT}/third_party/tlsf/libc)
suite_image(kern_heap_engines ${tests}/test_heap_engines.c ${tests}/heap_engine_list.c ${tests}/heap_engine_tlsf.c
  CONFIG ${heap_config})
qemu_defines(kern_heap_engines OPERATIONS=2000000u CHECK_EVERY=500u)
qemu_test(kern_heap_engines kern_heap_engines shift=5 limit=120
          expect=kw_test_failures:0,kw_test_checks:>4000,tests_run:3,done_ops:2000000)
suite_image(kern_heap_model ${tests}/test_heap_model.c ${tests}/heap_engine_list.c ${tests}/heap_engine_tlsf.c
  CONFIG ${heap_config})
qemu_defines(kern_heap_model DEPTH=4u LAYOUTS=500u)
qemu_test(kern_heap_model kern_heap_model shift=5 limit=120
          expect=kw_test_failures:0,kw_test_checks:>1000,tests_run:2,done_ops:>250000)
