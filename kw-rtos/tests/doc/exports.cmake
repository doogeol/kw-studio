# Page doc/modules/symbols.md: a firmware that exports two functions, and a module that needs one of them.
# doc/modules/symbols.md에 나오는 함수 두 개를 내보내는 펌웨어와 그중 하나가 필요한 모듈이다.
if(NOT KW_BOARD MATCHES "^(emu_m0|emu_m0_s|ref_m3)$")
  return()
endif()
kw_component(doc_sensor SOURCES exports/sensor.c INCLUDES exports)
# doc:begin images
set(parts kernel work module arch arch_kernel arch_common soc board boot libc libgcc crc doc_sensor)
set(modules CONFIG KW_CFG_MODULES=1 KW_CFG_DRIVER_MODULES=1)

kw_add_image(doc_open    COMPONENTS ${parts} SOURCES exports/main.c ${modules} EXPORTS ALL)
kw_add_image(doc_product COMPONENTS ${parts} SOURCES exports/main.c ${modules} EXPORTS ALL EXPORTS_FOR doc_logger)
kw_add_module(doc_logger FIRMWARE doc_product SOURCES exports/logger.c)
# doc:end images
kw_add_module(doc_stranger FIRMWARE doc_open SOURCES exports/stranger.c)
set_property(GLOBAL APPEND PROPERTY KW_DOC_TARGETS doc_logger doc_stranger)
foreach(image doc_open doc_product)
  foreach(module doc_logger doc_stranger)
    if("emu_m0" IN_LIST KW_SOC_CHAIN)
      set(want 0)
      if(image STREQUAL "doc_product" AND module STREQUAL "doc_stranger")
        set(want -16)                                # KW_ENOSYM: the table of doc_product holds what doc_logger needs
                                                     # KW_ENOSYM이다. doc_product 테이블에는 doc_logger가 필요로 하는 항목이 있다.
      endif()
      add_test(NAME ${image}.${module} COMMAND ${KW_PYTHON} -B ${CMAKE_CURRENT_SOURCE_DIR}/exports/load.py ${KW_DOC_STUB}
        $<TARGET_FILE:${image}.elf> $<TARGET_PROPERTY:${module},KW_MODULE_FILE> ${want})
      set_tests_properties(${image}.${module} PROPERTIES LABELS emu TIMEOUT 300)
    endif()
  endforeach()
endforeach()
