# Pages of doc/drivers/. The binding and the driver of the example lie in tests/drivers/doc: the build looks for the bindings of
# tests there.
# doc/drivers/의 페이지다. 빌드가 테스트 바인딩을 찾는 tests/drivers/doc에 예제 바인딩과 드라이버가 있다.
kw_doc_snippet(model HOST_ONLY SOURCES ${KW_ROOT}/tests/models/kw_regfile.c
  DT_OVERLAYS ${CMAKE_CURRENT_SOURCE_DIR}/snip/model.overlay.dts)
if(KW_ARCH STREQUAL "sim")                            # the small tree dt/ of the devicetree pages
                                                      # devicetree 문서의 작은 dt/ 트리
  add_test(NAME doc.dt COMMAND ${KW_PYTHON} -B ${CMAKE_CURRENT_SOURCE_DIR}/dt/check.py ${CMAKE_C_COMPILER})
  set_tests_properties(doc.dt PROPERTIES LABELS doc TIMEOUT 120)
endif()
