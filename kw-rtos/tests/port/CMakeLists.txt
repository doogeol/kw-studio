# The conformance images of a port (doc/porting/CONTRACT.md), for every board, also one outside this tree: only kernel, chip
# and board, no driver that a board may lack. "kw port check BOARD" builds port_conf and compares the port with the contract.
if(KW_ARCH STREQUAL "sim")             # tests/CMakeLists.txt includes this directory, too: the host has no images
  return()
endif()

set(dir ${CMAKE_BINARY_DIR}/images/port_conf)
# A chip whose console is off by default has a file that switches it on.
kw_chain_file(SOC console.overlay.dts console)
set(config KW_CFG_IMAGE_INFO=1 KW_CFG_RECOVERY=0 KW_CFG_SUPERVISE=0 KW_CFG_LOG_LEVEL=0)
set_source_files_properties(${dir}/probe.c ${dir}/probe_asm.S PROPERTIES GENERATED TRUE)
kw_add_image(port_conf
  COMPONENTS kernel work arch arch_kernel arch_common soc board boot libc crc err
  SOURCES port_main.c ${dir}/probe.c ${dir}/probe_asm.S
  DT_OVERLAYS ${console}
  PIN ${config})
if(NOT TARGET port_conf.normal)      # KW_BOARD_SKIP_IMAGES names it
  return()
endif()
target_include_directories(port_conf.normal PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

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
