# Pages of doc/drivers/. The binding and the driver of the example lie in tests/drivers/doc: the build looks for the bindings of
# tests there.
kw_doc_snippet(model HOST_ONLY SOURCES ${KW_ROOT}/tests/models/kw_regfile.c
  DT_OVERLAYS ${CMAKE_CURRENT_SOURCE_DIR}/snip/model.overlay.dts)
if(KW_ARCH STREQUAL "sim")                            # the small tree dt/ of the devicetree pages
  add_test(NAME doc.dt COMMAND ${KW_PYTHON} -B ${CMAKE_CURRENT_SOURCE_DIR}/dt/check.py ${CMAKE_C_COMPILER})
  set_tests_properties(doc.dt PROPERTIES LABELS doc TIMEOUT 120)
endif()
