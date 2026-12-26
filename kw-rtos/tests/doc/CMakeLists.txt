# The example programs of the documentation. Every page shows regions of these files; here they are built, run, and what they
# print is compared with the file that the page shows.
#
# kw_doc_snippet(<name> [CORES <n>] [CONFIG <NAME=VALUE>...] [COMPONENTS <component>...] [HOST_ONLY]
#                [SOURCES <file>...] [DT_OVERLAYS <file>...])
#   snip/<name>.c and snip/<name>.out. Host tree: test doc.<name>.c01 and .c02 (label doc). Tree of a board that runs on
#   scripts/kwemu or on QEMU: image doc_<name>, test doc.<name> (label emu or qemu). Another board has none of them: nothing
#   could run them there, and the compiler sees the same on a board with that CPU that has a machine.
#   CORES: only with this number of cores. COMPONENTS, SOURCES: besides the kernel, besides the example. DT_OVERLAYS: with
#   the devicetree of the board and these files, for examples with devices.
if(NOT KW_ARCH STREQUAL "sim" AND NOT "emu_m0" IN_LIST KW_SOC_CHAIN AND NOT "mps2" IN_LIST KW_SOC_CHAIN AND NOT KW_BOARD STREQUAL "ref_m3")
  return()                                           # ref_m3: only the images whose bytes the pages quote
endif()
set(KW_DOC_BASE kernel work arch arch_kernel arch_common soc fmt)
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
    set(emu KW_CFG_CPU_HZ=6000000)                   # a tick every 6000 cycles: the simulator is slower than a chip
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
  if(machine)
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
get_property(images GLOBAL PROPERTY KW_IMAGES)       # the tests above run with check-emu or check-qemu of this tree
list(REMOVE_ITEM images ${before})
get_property(more GLOBAL PROPERTY KW_DOC_TARGETS)     # what they need besides images
foreach(check check-emu check-qemu)
  if(TARGET ${check} AND NOT KW_ARCH STREQUAL "sim" AND images)
    add_dependencies(${check} ${images} ${more})
  endif()
endforeach()
