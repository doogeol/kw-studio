# The conformance images of a port (doc/porting/CONTRACT.md), for every board, also one outside this tree: only kernel, chip
# and board, no driver that a board may lack. "kw port check BOARD" builds port_conf and compares the port with the contract.
# On a board of the simulator: kw run emu_m3 port_conf --timeout 60 -- --schedule cycles
set(conf_items port_conf.c port_boot.c port_core.c port_ctx.c port_lines.c port_smp.c port_run.c)
set(drv_items drv/port_drv.c port_run.c)
set(components kernel work arch arch_kernel arch_common soc board boot libc crc err mline diag)
if(KW_ARCH STREQUAL "sim")             # the host has no images, but it runs the items as tests
  include(host/host.cmake)
  return()
endif()

set(dir ${CMAKE_BINARY_DIR}/images/port_conf)
# A chip whose console is off by default has a file that switches it on. A board names two free interrupt lines in another one.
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
endif()

set_source_files_properties(${dir}/probe.c ${dir}/probe_asm.S PROPERTIES GENERATED TRUE)
kw_add_image(port_conf
  COMPONENTS ${components}
  SOURCES ${conf_items} port_main.c ${dir}/probe.c ${dir}/probe_asm.S
  ${overlays} ${config})

# The driver items of the board as it is, with its own devices and options. port_fixture.h of the board says what they may use.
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
  return()
endif()
target_include_directories(port_conf.normal PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(port_conf.normal PRIVATE PORT_BOARD="${KW_BOARD}" PORT_HAVE_LINES=$<BOOL:${lines}>
                                                          PORT_PROBED=1 ${use_fixture})

# probe.c uses every item of the contract that this image needs. It is compiled before everything else: then the first
# errors of a port that lacks something name the items, all of them at once.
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
if(KW_RUNNER_RUN STREQUAL "kwemu" AND TARGET port_drv.normal AND CMAKE_SOURCE_DIR STREQUAL KW_ROOT)
  add_test(NAME emu.port
    COMMAND ${KW_PYTHON} -B ${KW_ROOT}/tests/emu/test_port.py ${KW_BOARD} ${CMAKE_BINARY_DIR})
  set_tests_properties(emu.port PROPERTIES LABELS emu TIMEOUT 4000)
  if(TARGET check-emu)                 # declared before these images: it cannot have found them by itself
    add_dependencies(check-emu port_conf port_drv)
  endif()
endif()
