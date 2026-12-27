# For the *.cmake files of this directory: include(${CMAKE_CURRENT_LIST_DIR}/dma.inc).
# An area of the common suite, for a controller with bench_<ip>.c and test_<ip>.c (see dma_bench.h):
# 이 디렉터리의 *.cmake 파일에서 include(${CMAKE_CURRENT_LIST_DIR}/dma.inc)로 포함한다. bench_<ip>.c와 test_<ip>.c를 쓰는
# 컨트롤러용 공통 테스트 영역이다(dma_bench.h 참조).
#
#   kw_add_host_test(dma_<ip> ${dma_suite} bench_<ip>.c test_<ip>.c ${dma_models}/<ip>_model.c
#                    ${dma_args} <ip>.overlay.dts CONFIG KW_CFG_...)
# 호출 형식은 kw_add_host_test(dma_<ip> ${dma_suite} bench_<ip>.c test_<ip>.c ${dma_models}/<ip>_model.c ${dma_args}
# <ip>.overlay.dts CONFIG KW_CFG_...)이다.
#
# dma_bench is for a test with a main() of its own; on the real kernel it also leaves out the stand-in for the kernel.
# dma_bench는 자체 main()이 있는 테스트용이다. 실제 커널에서 실행하면 커널 대역도 제외한다.
set(dma_models ${KW_ROOT}/tests/models)
set(dma_bench dma_bench.c ${dma_models}/dmadev_model.c ${dma_models}/ram_model.c)
set(dma_suite SOURCES dma_suite.c ${KW_TEST_STUB_KERNEL} ${dma_bench})
set(dma_args VARIANTS c01 COMPONENTS arch soc DTS full DT_OVERLAYS ${CMAKE_CURRENT_LIST_DIR}/dmatest.overlay.dts)

# kw_dma_control(<area> <file> <good> <bad> <arguments of kw_add_host_test>...): a negative control. The area runs with a
# copy of <file>, a source of the class or of a driver, in which the text <good> has become <bad>, and must fail. It has one
# variant.
# kw_dma_control(<area> <file> <good> <bad> <kw_add_host_test의 인수>...)은 음성 대조군이다. 클래스나 드라이버의 소스 <file>에서
# <good>을 <bad>로 바꾼 사본으로 해당 영역을 실행한다. 반드시 실패해야 한다. 변형은 하나다.
function(kw_dma_control area file good bad)
  kw_add_host_test(${area} ${ARGN} EXPECT FAIL)
  file(READ ${file} text)
  string(REPLACE "${good}" "${bad}" defect "${text}")
  if(defect STREQUAL text)
    message(FATAL_ERROR "no text \"${good}\" in ${file}: adapt the planted defect of ${area}")
  endif()
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${file})
  file(CONFIGURE OUTPUT ${area}.c CONTENT "${defect}" @ONLY)
  list(FIND ARGN VARIANTS at)
  math(EXPR at "${at} + 1")
  list(GET ARGN ${at} variant)
  set(target host_${area}_${variant}.normal)
  get_target_property(files ${target} SOURCES)
  set(kept)
  foreach(source ${files})
    get_filename_component(path ${source} ABSOLUTE)         # a binding names a source of the tests as drivers/../tests/...
                                                            # 바인딩에서 테스트 소스를 drivers/../tests/... 형태로 지정한다.
    if(NOT path STREQUAL file)
      list(APPEND kept ${source})
    endif()
  endforeach()
  if(kept STREQUAL files)
    message(FATAL_ERROR "${area}: ${file} is no source of the driver set")
  endif()
  set_property(TARGET ${target} PROPERTY SOURCES ${kept} ${CMAKE_CURRENT_BINARY_DIR}/${area}.c)
  get_filename_component(dir ${file} DIRECTORY)
  target_include_directories(${target} PRIVATE ${dir})
endfunction()
