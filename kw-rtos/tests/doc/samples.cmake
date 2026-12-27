# Samples whose output stands in their folder, and in the page of the documentation that describes them.
# trig_vsync: on the computer for one core and for two, on the machines of QEMU the image of samples/, through its console.
# 출력이 폴더와 해당 문서 페이지에 있는 샘플이다. trig_vsync는 컴퓨터에서 코어 하나와 두 개로 각각 실행한다. QEMU 머신에서는
# samples/의 이미지를 콘솔을 통해 실행한다.
set(dir ${KW_ROOT}/samples/trig_vsync)
set(run ${KW_PYTHON} -B ${CMAKE_CURRENT_SOURCE_DIR}/run_snip.py ${dir}/expected.txt)
if(KW_ARCH STREQUAL "sim")
  foreach(cores 1 2)
    set(set sample_trig_vsync_${cores})
    kw_add_objects(${set} COMPONENTS ${KW_DOC_BASE} trig SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/trig_vsync_host.c ${dir}/vsync.c
      CONFIG KW_CFG_TRIG=1 KW_CFG_TRIG_SOFT=1 DTS full DT_OVERLAYS ${dir}/sim.overlay.dts
      PIN KW_CFG_NUM_CORES=${cores} KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_NATIVE)
    get_property(objects GLOBAL PROPERTY KW_SET_${set}_OBJECTS)
    add_executable(${set} ${objects})
    add_test(NAME doc.sample_trig_vsync.c0${cores} COMMAND ${run} $<TARGET_FILE:${set}>)
    set_tests_properties(doc.sample_trig_vsync.c0${cores} PROPERTIES LABELS doc RESOURCE_LOCK kw_host TIMEOUT 300)
    set_property(GLOBAL APPEND PROPERTY KW_DOC_TARGETS ${set})
  endforeach()
elseif(TARGET trig_vsync AND KW_RUNNER_RUN MATCHES "-M (mps2-[a-z0-9]+)")
  set(machine ${CMAKE_MATCH_1})
  find_program(KW_QEMU_ARM qemu-system-arm)
  if(KW_QEMU_ARM)
    add_test(NAME doc.sample_trig_vsync COMMAND ${run} --console ${machine} $<TARGET_FILE:trig_vsync.elf>)
    set_tests_properties(doc.sample_trig_vsync PROPERTIES LABELS qemu TIMEOUT 600 RESOURCE_LOCK kw_qemu)
  endif()
  if(TARGET check-qemu)               # a board may leave out the tests on QEMU
                                      # 보드에 따라 QEMU 테스트를 생략할 수 있다.
    add_dependencies(check-qemu trig_vsync)
  endif()
endif()
