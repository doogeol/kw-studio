# The heap as firmware: the tests of the host with each engine; both engines side by side, two million operations (a TLSF
# block has 8k + 4 bytes on a 32-bit CPU only); kw_malloc() on all the RAM that an image leaves. Included by
# ../qemu/CMakeLists.txt, whose functions it uses.
# 힙을 펌웨어로 시험한다. 구현별 호스트 테스트, 두 구현을 나란히 놓고 200만 번의 연산 비교(TLSF 블록이 8k + 4바이트인 것은 32비트
# CPU에서만 해당), 이미지가 남긴 전체 RAM에서 kw_malloc()을 검사한다. ../qemu/CMakeLists.txt에서 이 파일을 포함하고 여기서는 그
# 파일의 함수를 쓴다.
set(engines list tlsf)
foreach(tlsf 0 1)
  list(GET engines ${tlsf} engine)
  if(kern_malloc_${engine} IN_LIST KW_BOARD_SKIP_IMAGES)         # code RAM that takes no module
      # 모듈을 로드할 수 없는 code RAM
    continue()
  endif()
  kw_add_image(kern_malloc_${engine} COMPONENTS ${components} libgcc module SOURCES ../heap/malloc.c ../heap/heap_app.c
    CONFIG KW_CFG_SYS_HEAP=1 KW_CFG_HEAP_TLSF=${tlsf} KW_CFG_MODULES=1 KW_CFG_DRIVER_MODEL=0
    PIN ${KW_PINS_ONE_CORE} EXPORTS ALL)
  get_property(image_dir GLOBAL PROPERTY KW_SET_kern_malloc_${engine}_DIR)
  foreach(module heap_drv heap_app)
    kw_add_module(${module}_${engine} FIRMWARE kern_malloc_${engine} SOURCES ../heap/${module}.c)
    add_dependencies(kern_malloc_${engine} ${module}_${engine})     # the program reads the file while it runs
        # 실행 중에 프로그램이 파일을 읽는다
    get_target_property(kwm ${module}_${engine} KW_MODULE_FILE)
    get_filename_component(file_${module} "${kwm}" NAME)
    file(RELATIVE_PATH path_${module} "${image_dir}" "${kwm}")
  endforeach()
  # Only basenames go into the firmware. The runners stage these two files in a private directory.
  # 펌웨어에는 파일 이름만 넣고 실행기가 두 모듈을 실행별 임시 폴더에 복사한다.
  file(GENERATE OUTPUT "${image_dir}/qemu-modules.txt" CONTENT "${path_heap_drv}\n${path_heap_app}\n")
  qemu_defines(kern_malloc_${engine} "DRIVER_FILE=\"${file_heap_drv}\"" "PROGRAM_FILE=\"${file_heap_app}\"")
  qemu_test(kern_malloc_${engine} kern_malloc_${engine} shift=5,6 expect=failed_at:0,loaded:4,heap_bytes:+)
endforeach()
if(KW_QEMU_HEAP_ONLY)                                # little RAM, as a chip has it: no room for the memory of the suites
                                                     # 칩처럼 RAM이 적어 테스트 모음용 메모리를 둘 공간이 없다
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
