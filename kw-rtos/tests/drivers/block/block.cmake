# Class block and driver ramdev, on the real kernel. The driver tblk comes at run time, as from a module.
# 실제 커널에서 block 클래스와 ramdev 드라이버를 검사한다. tblk 드라이버는 모듈처럼 실행 중에 들어온다.
set(args SOURCES test_block.c tblk.c ${KW_TEST_POOL} COMPONENTS kernel work arch arch_kernel arch_common soc
  DTS full DT_OVERLAYS ${CMAKE_CURRENT_SOURCE_DIR}/block.overlay.dts DT_MODULES tblk
  CONFIG KW_CFG_RAMDISK_BYTES=16384 KW_CFG_DRIVER_MODULES=1)
kw_add_host_test(drivers_block VARIANTS c01 c04 c04-swlock ${args})

# Negative control: a bounds check whose sum wraps around. The test has to find it by its results; the defect leaves the
# memory of the device alone, so that the program ends by itself.
# 음성 대조군이다. 범위 검사에서 덧셈 결과가 넘쳐 처음으로 돌아간다. 테스트가 반환 결과로 이를 찾아내야 한다. 이 결함은 장치
# 메모리를 건드리지 않아 프로그램이 스스로 끝난다.
set(driver ${KW_ROOT}/drivers/block/ramdev.c)
set(good "return buf == NULL || !KW_GUARD_CHECK(RAMDEV_L2, kw_span_ok(block, count, BLOCKS)) ? KW_EINVAL : KW_OK;")
file(READ ${driver} text)
string(REPLACE "${good}" "return buf == NULL || block + count > BLOCKS ? KW_EINVAL : block < BLOCKS && count <= BLOCKS ? KW_OK : KW_ENOTSUP;" defect "${text}")
if(defect STREQUAL text)
  message(FATAL_ERROR "no text \"${good}\" in ${driver}: adapt the planted defect")
endif()
file(CONFIGURE OUTPUT ramdev_defect.c CONTENT "${defect}" @ONLY)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${driver})
kw_add_host_test(drivers_block_control VARIANTS c01 ${args} EXPECT FAIL)
get_target_property(files host_drivers_block_control_c01.normal SOURCES)
list(FILTER files EXCLUDE REGEX "/drivers/block/ramdev[.]c$")
set_property(TARGET host_drivers_block_control_c01.normal PROPERTY SOURCES ${files} ${CMAKE_CURRENT_BINARY_DIR}/ramdev_defect.c)
