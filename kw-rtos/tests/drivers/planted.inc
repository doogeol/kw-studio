# kw_planted_defect(<set> <source> <good> <bad> [<good> <bad>]...): in the set of objects <set> the file <source>, relative
# to the root of the tree, gives way to a copy in which each <bad> stands for every <good>. For negative controls.
# kw_planted_defect(<set> <source> <good> <bad> [<good> <bad>]...)는 음성 대조군을 만든다. 오브젝트 집합 <set>에서 트리 루트 기준
# 파일 <source>를 각 <good>을 모두 해당 <bad>로 바꾼 사본으로 대체한다.
function(kw_planted_defect set source)
  set(source ${KW_ROOT}/${source})
  cmake_path(NORMAL_PATH source OUTPUT_VARIABLE input)   # Ninja: one spelling of each file; the list of sources has its own
                                                         # Ninja: 파일마다 표기는 하나. 소스 목록은 자기 것이 따로 있다
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${input})
  file(READ ${source} text)
  set(i 2)
  while(i LESS ARGC)
    math(EXPR next "${i} + 1")
    string(REPLACE "${ARGV${i}}" "${ARGV${next}}" defect "${text}")
    if(defect STREQUAL text)
      message(FATAL_ERROR "${set}: no text \"${ARGV${i}}\" in ${source}: adapt the planted defect")
    endif()
    set(text "${defect}")
    math(EXPR i "${i} + 2")
  endwhile()
  get_filename_component(name ${source} NAME_WE)
  file(CONFIGURE OUTPUT ${set}_${name}.c CONTENT "${defect}" @ONLY)
  get_target_property(files ${set}.normal SOURCES)
  if(NOT source IN_LIST files)
    message(FATAL_ERROR "${set}: no source ${source}")
  endif()
  list(REMOVE_ITEM files ${source})
  set_property(TARGET ${set}.normal PROPERTY SOURCES ${files} ${CMAKE_CURRENT_BINARY_DIR}/${set}_${name}.c)
endfunction()
