# Prints "<bytes> <file>" for every file of a list.
#   cmake "-DFILES=<file>;<file>..." -P file_sizes.cmake
foreach(file IN LISTS FILES)
  file(SIZE ${file} size)
  execute_process(COMMAND ${CMAKE_COMMAND} -E echo "${size} ${file}")
endforeach()
