# Runs the worked example of doc/drivers.md, in the form in which the document prints it, against a model of its
# invented hardware.
# doc/drivers.md의 예제를 문서에 나온 그대로 가상 하드웨어 모델에서 실행한다.
set(doc ${KW_ROOT}/doc/drivers.md)
set(dir ${CMAKE_CURRENT_BINARY_DIR}/doc)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${doc} ${KW_ROOT}/tests/drivers/docblocks.py)
execute_process(COMMAND ${KW_PYTHON} -B ${CMAKE_CURRENT_SOURCE_DIR}/../docblocks.py ${doc} ${dir} RESULT_VARIABLE rc)
if(rc)
  message(FATAL_ERROR "The files printed in ${doc} cannot be read")
endif()
# The set of the test has no devicetree: its own devicetree_generated.h is empty and must not be the one that is found.
# 테스트의 객체 집합에 devicetree가 없어 자체 devicetree_generated.h가 비어 있다. 이 파일이 검색되면 안 된다.
configure_file(stub/devicetree_generated.h ${dir}/devicetree/devicetree_generated.h COPYONLY)
kw_add_host_test(drivers_example SOURCES test_drv_example.c ${KW_TEST_POOL} VARIANTS c01 c02 c04)
foreach(name c01 c02 c04)
  target_include_directories(t_drivers_example_${name} PRIVATE ${dir}/include ${dir}/drivers ${dir})
  # the two export groups that the document tells the author of a class to add to kw/kw_export.h
  # 문서에서 클래스 작성자에게 kw/kw_export.h에 추가하라고 한 내보내기 그룹 두 개
  target_compile_definitions(t_drivers_example_${name} PRIVATE KW_XG_digest=1 KW_XG_digest_drv=1)
  target_include_directories(t_drivers_example_${name} BEFORE PRIVATE ${dir}/devicetree)
endforeach()
