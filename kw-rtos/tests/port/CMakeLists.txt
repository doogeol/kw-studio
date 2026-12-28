# The conformance images of a port (doc/porting/CONTRACT.md), for every board, also one outside this tree: only kernel, chip
# and board, no driver that a board may lack. "kw port check BOARD" builds port_conf and compares the port with the contract.
# On a board of the simulator: kw run emu_m3 port_conf --timeout 60 -- --schedule cycles
# 트리 밖의 보드까지 모든 보드용 포트 적합성 이미지다(doc/porting/CONTRACT.md). 커널, 칩, 보드만 쓰며 일부 보드에 없을 수 있는
# 드라이버는 제외한다. "kw port check BOARD"는 port_conf를 빌드하고 포트를 규약과 비교한다. 시뮬레이터 보드에서는 kw run emu_m3
# port_conf --timeout 60 -- --schedule cycles로 실행한다.
set(conf_items port_conf.c port_boot.c port_core.c port_ctx.c port_lines.c port_smp.c port_run.c)
set(drv_items drv/port_drv.c port_run.c)
set(components kernel work arch arch_kernel arch_common soc board boot libc crc err mline diag)
if(KW_ARCH STREQUAL "sim")             # the host has no images, but it runs the items as tests
                                       # 호스트에는 이미지가 없지만 각 항목을 테스트로 실행한다.
  include(host/host.cmake)
  return()
endif()

set(dir ${CMAKE_BINARY_DIR}/images/port_conf)
# A chip whose console is off by default has a file that switches it on. A board names two free interrupt lines in another one.
# 기본적으로 콘솔이 꺼진 칩에는 켜는 파일이 있다. 보드는 다른 파일에서 빈 인터럽트 라인 두 개를 지정한다.
kw_chain_file(SOC console.overlay.dts console)
kw_chain_file(BOARD port_fixture.dtsi lines)
set(overlays)
if(console OR lines)
  set(overlays DT_OVERLAYS ${console} ${lines})
endif()
if(console)
  set(console DT_OVERLAYS ${console})
endif()
set(config PIN KW_CFG_IMAGE_INFO=1 KW_CFG_RECOVERY=0 KW_CFG_SUPERVISE=0 KW_CFG_LOG_LEVEL=0)
if(lines)
  list(APPEND config CONFIG KW_CFG_HANDLER_STACK_SIZE=1024)    # two priority levels
                                                               # 우선순위 두 단계
endif()

set_source_files_properties(${dir}/probe.c ${dir}/probe_asm.S PROPERTIES GENERATED TRUE)
kw_add_image(port_conf
  COMPONENTS ${components}
  SOURCES ${conf_items} port_main.c ${dir}/probe.c ${dir}/probe_asm.S
  ${overlays} ${config})

# The driver items of the board as it is, with its own devices and options. port_fixture.h of the board says what they may use.
# 보드 자체의 장치와 옵션으로 드라이버 항목을 실행한다. 사용할 수 있는 대상은 보드의 port_fixture.h에서 정한다.
kw_chain_file(BOARD port_fixture.h fixture)
set(use_fixture $<$<BOOL:${fixture}>:PORT_FIXTURE_H="${fixture}">)
set(storage)
if(fixture)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${fixture})
  file(STRINGS ${fixture} scratch REGEX "^#define PORT_FIX_(SCRATCH|FLASH|BLOCK|MMC)_INDEX")
  file(STRINGS ${fixture} emmc REGEX "^#define PORT_FIX_MMC_INDEX")
  if(scratch)
    list(APPEND storage KW_CFG_STORAGE=1)
  endif()
  if(emmc)
    list(APPEND storage KW_CFG_EMMC=1)
  endif()
endif()
kw_add_image(port_drv
  COMPONENTS ${components} storage
  SOURCES ${drv_items} port_main.c
  ${console} PIN KW_CFG_IMAGE_INFO=1 KW_CFG_RECOVERY=0 KW_CFG_SUPERVISE=0 KW_CFG_LOG_LEVEL=0 ${storage})
if(TARGET port_drv.normal)
  target_include_directories(port_drv.normal PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
  target_compile_definitions(port_drv.normal PRIVATE PORT_BOARD="${KW_BOARD}" ${use_fixture})
endif()

if(NOT TARGET port_conf.normal)      # KW_BOARD_SKIP_IMAGES names it
                                     # KW_BOARD_SKIP_IMAGES에 지정돼 있다.
  return()
endif()
target_include_directories(port_conf.normal PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(port_conf.normal PRIVATE PORT_BOARD="${KW_BOARD}" PORT_HAVE_LINES=$<BOOL:${lines}>
                                                          PORT_PROBED=1 ${use_fixture})

# probe.c uses every item of the contract that this image needs. It is compiled before everything else: then the first
# errors of a port that lacks something name the items, all of them at once.
# probe.c가 이 이미지에 필요한 모든 규약 항목을 사용한다. 가장 먼저 컴파일해 포트에 빠진 항목이 있으면 첫 오류에서 해당 이름을
# 모두 한꺼번에 보여 준다.
set(contract ${KW_ROOT}/scripts/kwcli/data/port_contract.json)
add_custom_command(OUTPUT ${dir}/probe.c ${dir}/probe_asm.S ${dir}/probe.map
  COMMAND ${KW_PYTHON} -B ${KW_ROOT}/scripts/kwcheck.py port-probe --contract ${contract} --config ${dir} --arch ${KW_ARCH} -o ${dir}
  COMMAND ${CMAKE_COMMAND} -E touch ${dir}/probe.c ${dir}/probe_asm.S ${dir}/probe.map
  DEPENDS ${contract} ${KW_ROOT}/scripts/kwport.py ${dir}/kw_autoconf.cmake ${dir}/gen/devicetree_facts.h
  COMMENT "Probe of the porting contract" VERBATIM)
add_library(port_probe OBJECT EXCLUDE_FROM_ALL ${dir}/probe.c ${dir}/probe_asm.S)
get_property(flags GLOBAL PROPERTY KW_SET_port_conf_FLAGS)
get_property(includes GLOBAL PROPERTY KW_SET_port_conf_INCLUDES)
list(FILTER flags EXCLUDE REGEX "^-(std|W)")
target_compile_options(port_probe PRIVATE ${flags} "$<$<COMPILE_LANGUAGE:C>:${KW_C_FLAGS}>")
target_include_directories(port_probe PRIVATE ${includes} ${CMAKE_CURRENT_SOURCE_DIR})
if(TARGET kw_source_id)
  add_dependencies(port_probe kw_source_id)
endif()
add_dependencies(port_conf.normal port_probe)

# A board of the simulator runs both images.
# 시뮬레이터 보드는 두 이미지를 모두 실행한다.
# With more than 4 cores only by hand: every core adds 10000 times under one lock, which takes the simulator far too long.
# 코어가 4개를 넘으면 직접 실행한다. 모든 코어가 잠금 하나로 10000번씩 더하는 항목이 시뮬레이터에서 너무 오래 걸린다.
kw_get_config(port_conf KW_CFG_NUM_CORES cores)
if(cores LESS_EQUAL 4 AND KW_RUNNER_RUN STREQUAL "kwemu" AND TARGET port_drv.normal AND CMAKE_SOURCE_DIR STREQUAL KW_ROOT)
  add_test(NAME emu.port
    COMMAND ${KW_PYTHON} -B ${KW_ROOT}/tests/emu/test_port.py ${KW_BOARD} ${CMAKE_BINARY_DIR})
  set_tests_properties(emu.port PROPERTIES LABELS emu TIMEOUT 4000)
  if(TARGET check-emu)                 # declared before these images: it cannot have found them by itself
                                       # 이미지보다 먼저 선언했으므로 스스로 이미지를 찾을 수 없었다.
    add_dependencies(check-emu port_conf port_drv)
  endif()
endif()
