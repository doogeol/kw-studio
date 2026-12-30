# The example programs of the documentation. Every page shows regions of these files; here they are built, run, and what they
# print is compared with the file that the page shows.
# 문서의 예제 프로그램이다. 각 페이지에 이 파일들의 일부를 보여 준다. 여기서 빌드하고 실행한 다음 출력을 페이지에 표시한 파일과
# 비교한다.
#
# kw_doc_snippet(<name> [CORES <n>] [CONFIG <NAME=VALUE>...] [COMPONENTS <component>...] [HOST_ONLY]
#                [SOURCES <file>...] [DT_OVERLAYS <file>...])
#   snip/<name>.c and snip/<name>.out. Host tree: test doc.<name>.c01 and .c02 (label doc). Tree of a board that runs on
#   scripts/kwemu or on QEMU: image doc_<name>, test doc.<name> (label emu or qemu). Another board has none of them: nothing
#   could run them there, and the compiler sees the same on a board with that CPU that has a machine.
#   CORES: only with this number of cores. COMPONENTS, SOURCES: besides the kernel, besides the example. DT_OVERLAYS: with
#   the devicetree of the board and these files, for examples with devices.
# kw_doc_snippet(<name> [CORES <n>] [CONFIG <NAME=VALUE>...] [COMPONENTS <component>...] [HOST_ONLY] [SOURCES <file>...]
# [DT_OVERLAYS <file>...])은 snip/<name>.c와 snip/<name>.out을 쓴다. 호스트 트리에서는 doc.<name>.c01과 .c02 테스트(doc 레이블)를
# 만든다. scripts/kwemu나 QEMU에서 실행되는 보드 트리에서는 doc_<name> 이미지와 doc.<name> 테스트(emu 또는 qemu 레이블)를 만든다.
# 다른 보드는 실행 환경이 없고 같은 CPU에 실행 환경이 있는 보드에서 컴파일러가 같은 코드를 보므로 생략한다. CORES는 지정한 코어
# 수에서만 실행한다. COMPONENTS와 SOURCES는 커널과 예제 외에 추가할 항목이다. 장치를 쓰는 예제는 DT_OVERLAYS의 파일을 보드
# devicetree와 함께 쓴다.
if(NOT KW_ARCH STREQUAL "sim" AND NOT "emu_m0" IN_LIST KW_SOC_CHAIN AND NOT "mps2" IN_LIST KW_SOC_CHAIN AND NOT KW_BOARD STREQUAL "ref_m3")
  return()                                           # ref_m3: only the images whose bytes the pages quote
                                                     # ref_m3에서는 페이지에 바이트 수가 나오는 이미지만 쓴다.
endif()
set(KW_DOC_BASE kernel work arch arch_kernel arch_common soc fmt)
if(KW_RUNNER_RUN MATCHES "run_qemu_smp[.]py")
  set(KW_DOC_QEMU_SMP ON)
endif()
function(kw_doc_snippet name)
  cmake_parse_arguments(A "HOST_ONLY" "CORES" "CONFIG;COMPONENTS;SOURCES;DT_OVERLAYS" ${ARGN})
  set(sources ${CMAKE_CURRENT_SOURCE_DIR}/snip/${name}.c ${CMAKE_CURRENT_SOURCE_DIR}/doc_snip.c ${A_SOURCES})
  set(dt)
  if(A_DT_OVERLAYS)
    set(dt DTS full DT_OVERLAYS ${A_DT_OVERLAYS})
  endif()
  set(expected ${CMAKE_CURRENT_SOURCE_DIR}/snip/${name}.out)
  set(run ${KW_PYTHON} -B ${CMAKE_CURRENT_SOURCE_DIR}/run_snip.py ${expected})
  if(KW_ARCH STREQUAL "sim")
    set(numbers 1 2)
    if(A_CORES)
      set(numbers ${A_CORES})
    endif()
    foreach(cores ${numbers})
      set(set doc_${name}_c0${cores})
      kw_add_objects(${set} COMPONENTS ${KW_DOC_BASE} ${A_COMPONENTS} SOURCES ${sources}
        CONFIG ${A_CONFIG} ${dt} PIN KW_CFG_NUM_CORES=${cores} KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_NATIVE)
      get_property(objects GLOBAL PROPERTY KW_SET_${set}_OBJECTS)
      add_executable(${set} ${objects})
      get_property(targets GLOBAL PROPERTY KW_SET_${set}_TARGETS)
      foreach(target ${targets})
        target_include_directories(${target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
      endforeach()
      add_test(NAME doc.${name}.c0${cores} COMMAND ${run} $<TARGET_FILE:${set}>)
      set_tests_properties(doc.${name}.c0${cores} PROPERTIES LABELS doc RESOURCE_LOCK kw_host TIMEOUT 300)
      set_property(GLOBAL APPEND PROPERTY KW_DOC_TARGETS ${set})                 # check-all builds them (cmake/nested.cmake)
          # check-all이 빌드한다(cmake/nested.cmake).
    endforeach()
    return()
  endif()
  if(A_HOST_ONLY)
    return()
  endif()
  set(image doc_${name})
  set(emu)
  set(pin)
  if(A_CORES EQUAL 1)
    set(pin PIN ${KW_PINS_ONE_CORE})
  endif()
  if("emu_m0" IN_LIST KW_SOC_CHAIN)
    set(emu KW_CFG_CPU_HZ=150000000)                 # 150000 cycles per tick / 1틱당 150000사이클
  elseif(KW_RUNNER_RUN MATCHES "-M (mps2-[a-z0-9]+)")
    set(machine ${CMAKE_MATCH_1})
  else()
    return()
  endif()
  kw_add_image(${image} COMPONENTS ${KW_DOC_BASE} board boot libc crc ${A_COMPONENTS} SOURCES ${sources} CONFIG ${emu} ${A_CONFIG}
    ${pin} ${dt})
  get_property(targets GLOBAL PROPERTY KW_SET_${image}_TARGETS)
  foreach(target ${targets})
    target_include_directories(${target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
  endforeach()
  if(KW_DOC_QEMU_SMP)
    # A packet IPI image needs the QEMU mailbox even though its base SoC also runs on kwemu.
    # 기반 SoC는 kwemu에서도 실행되지만 패킷 IPI를 사용하는 이미지에는 QEMU 메일박스가 필요하다.
    add_test(NAME doc.${name} COMMAND ${run} --qemu-smp ${KW_DOC_STUB} $<TARGET_FILE:${image}.elf>)
    set_tests_properties(doc.${name} PROPERTIES LABELS qemu TIMEOUT 600 RUN_SERIAL ON RESOURCE_LOCK kw_qemu)
  elseif(machine)
    find_program(KW_QEMU_ARM qemu-system-arm)
    if(KW_QEMU_ARM)
      add_test(NAME doc.${name} COMMAND ${run} --qemu ${machine} $<TARGET_FILE:${image}.elf>)
      set_tests_properties(doc.${name} PROPERTIES LABELS qemu TIMEOUT 600 RESOURCE_LOCK kw_qemu)
    endif()
  elseif(emu)
    add_test(NAME doc.${name} COMMAND ${run} --emu ${KW_DOC_STUB} $<TARGET_FILE:${image}.elf>)
    set_tests_properties(doc.${name} PROPERTIES LABELS emu TIMEOUT 600)
  endif()
endfunction()

if("emu_m0" IN_LIST KW_SOC_CHAIN)
  set(KW_DOC_STUB ${CMAKE_CURRENT_BINARY_DIR}/stub.elf)
  add_custom_command(OUTPUT ${KW_DOC_STUB}
    COMMAND ${CMAKE_C_COMPILER} -mcpu=cortex-m0 -mthumb -nostdlib -Wl,-Ttext=0,--entry=0,--fatal-warnings
            -o ${KW_DOC_STUB} ${KW_ROOT}/tests/target/kernel/stub.S
    DEPENDS ${KW_ROOT}/tests/target/kernel/stub.S
    COMMENT "Stub that starts the examples of the documentation" VERBATIM)
  add_custom_target(doc_stub ALL DEPENDS ${KW_DOC_STUB})
  set_property(GLOBAL APPEND PROPERTY KW_DOC_TARGETS doc_stub)
endif()

include(${KW_ROOT}/cmake/subdirs.cmake)
get_property(before GLOBAL PROPERTY KW_IMAGES)
kw_include_lists()                                   # *.cmake: one list of examples per group of pages
                                                     # *.cmake에는 페이지 그룹마다 예제 목록이 하나씩 있다.
get_property(images GLOBAL PROPERTY KW_IMAGES)       # the tests above run with check-emu or check-qemu of this tree
                                                     # 위 테스트들은 이 트리의 check-emu나 check-qemu에서 실행한다.
list(REMOVE_ITEM images ${before})
get_property(more GLOBAL PROPERTY KW_DOC_TARGETS)     # what they need besides images
                                                      # 이미지 외에 필요한 항목
foreach(check check-emu check-qemu)
  if(TARGET ${check} AND NOT KW_ARCH STREQUAL "sim" AND images)
    add_dependencies(${check} ${images} ${more})
  endif()
endforeach()
