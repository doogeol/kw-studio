# The build ID of a module host firmware, for its two-pass link.
#   cmake -DPYTHON=<python> -DKWMOD=<kwmod_v1.py> -DELF=<elf>
#         (-DWRITE=<file> | -DCHECK=<file>) -P build_id.cmake
# WRITE: store the linker option that defines the ID symbol in <file>.
# CHECK: fail unless <file> holds the ID of <elf>; print the ID.
execute_process(COMMAND ${PYTHON} -B ${KWMOD} buildid ${ELF}
                OUTPUT_VARIABLE id OUTPUT_STRIP_TRAILING_WHITESPACE
                RESULT_VARIABLE result)
if(NOT result EQUAL 0)
  message(FATAL_ERROR "'${PYTHON} ${KWMOD} buildid' failed: ${result}\n"
                      "KW_PYTHON chooses the Python interpreter.")
endif()
set(option "-Wl,--defsym=kw_build_id_sym=${id}")

if(WRITE)
  file(WRITE ${WRITE} "${option}\n")
else()
  file(STRINGS ${CHECK} expected)
  if(NOT option STREQUAL expected)
    message(FATAL_ERROR "build ID changed between link passes")
  endif()
  execute_process(COMMAND ${CMAKE_COMMAND} -E echo "kernel build ID ${id}")
endif()
