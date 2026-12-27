# The cost of the ways that a program goes most often (paths.c, module.c), measured on the simulator and compared with
# tests/emu/paths/budgets.tsv. Every board that has rows there gets the image and the test: one with one core, one with
# several cores and the software lock between them, for each CPU.
# 프로그램이 가장 자주 거치는 경로(paths.c, module.c)의 비용을 시뮬레이터에서 측정해 tests/emu/paths/budgets.tsv와 비교한다. 표에
# 있는 모든 보드에 이미지와 테스트를 추가한다. CPU마다 단일 코어 보드 하나와 코어 간 소프트웨어 잠금을 쓰는 멀티코어 보드 하나가
# 있다.
set(runner ${KW_ROOT}/tests/emu/paths)
get_property(stub GLOBAL PROPERTY KW_EMU_STUB)
set(rows)
if(EXISTS ${runner}/budgets.tsv)                       # a copy of the tree may lack the runners
                                                       # 트리 사본에 실행기가 없을 수 있다
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${runner}/budgets.tsv)
  file(STRINGS ${runner}/budgets.tsv rows REGEX "^${KW_BOARD}\t")
endif()
if(NOT rows)
  return()
endif()

# The triggers are without their soft stage, which would add its line to the dispatch of all others (../trig measures it).
# No tick: nothing but the measured call runs. Without lock statistics and checks, which change the forms.
# A component, because the export step and the module have to find the two headers.
# 트리거의 소프트 단계 라인이 다른 모든 라인의 디스패치에 추가되므로 소프트 단계는 뺀다(../trig에서 측정한다). 틱 없이 측정 대상
# 호출만 실행한다. 구현 형태가 바뀌므로 잠금 통계와 검사도 끈다. 내보내기 단계와 모듈이 헤더 두 개를 찾아야 하므로 구성 요소로
# 만든다.
kw_component(paths_app SOURCES paths.c INCLUDES ${CMAKE_CURRENT_SOURCE_DIR})
kw_add_image(paths COMPONENTS kernel work trig arch arch_kernel arch_common soc boot libc crc module storage paths_app
             CONFIG KW_CFG_PRIO_LEVELS=16 KW_CFG_CPU_HZ=6000000 KW_CFG_ARM_SYSTICK=0 KW_CFG_MODULES=1
                    KW_CFG_STORAGE=1 KW_CFG_EMMC=1 KW_CFG_SERIAL_RX_RING=64 KW_CFG_TRIG=1
             PIN KW_CFG_LOCK_STATS=0 KW_CFG_LOCK_DEBUG=0
             DT_OVERLAYS paths.overlay.dts EXPORTS kernel device serial flash watchdog app)
kw_add_module(paths_module FIRMWARE paths SOURCES module.c KIND app STACK 512 PRIO 2)
set_property(GLOBAL APPEND PROPERTY KW_EMU_TARGETS paths_module)
set(module ${CMAKE_CURRENT_BINARY_DIR}/paths_module)
set(run ${KW_PYTHON} -B ${runner}/test_paths.py ${KW_BOARD} ${stub} $<TARGET_FILE:paths.elf> ${module} --cc ${CMAKE_C_COMPILER})
add_test(NAME emu.paths COMMAND ${run})
add_test(NAME emu.paths_planted
         COMMAND ${KW_PYTHON} -B ${runner}/planted_paths.py ${KW_BOARD} ${stub} ${module} ${CMAKE_BINARY_DIR} ${CMAKE_C_COMPILER})
set_tests_properties(emu.paths emu.paths_planted PROPERTIES LABELS emu TIMEOUT 600 SKIP_RETURN_CODE 77)
# No function that only calls another one: in this image and in that of a complete firmware.
# 이 이미지와 전체 펌웨어 이미지 모두 다른 함수를 호출만 하는 함수가 없어야 한다.
foreach(image paths smp_demo)
  add_test(NAME emu.thin_${image} COMMAND ${KW_PYTHON} -B ${KW_ROOT}/scripts/kwlint.py $<TARGET_FILE:${image}.elf>
           --isa ${KW_CPU_ISA} --cpu ${KW_CPU} --thin ${KW_ROOT}/tests/thin-allow.txt)
  set_tests_properties(emu.thin_${image} PROPERTIES LABELS emu TIMEOUT 60)
endforeach()
# The measurements as a table, and as the file from which target doc-paths of the host tree makes doc/generated/paths.md.
# 측정값을 표와 파일로 만든다. 호스트 트리의 doc-paths 타깃이 이 파일로 doc/generated/paths.md를 생성한다.
add_custom_target(path-report COMMAND ${run} --table --json ${CMAKE_BINARY_DIR}/paths.json --cpu ${KW_CPU} USES_TERMINAL VERBATIM)
add_dependencies(path-report paths paths_module kern_stub)
