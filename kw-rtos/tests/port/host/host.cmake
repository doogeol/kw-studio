# The conformance images as host tests: the same items and the same runner on simulated cores, with a test main() that plays the
# reset of the chip and reads the lines (host/port_host.c).
# 적합성 이미지를 호스트 테스트로 실행한다. 같은 항목과 실행기를 가상 코어에 두고 테스트 main()이 칩 리셋을 흉내 내고 출력 줄을
# 읽는다(host/port_host.c).
include(${KW_ROOT}/tests/drivers/planted.inc)          # kw_planted_defect()
                                                       # kw_planted_defect() 호출
set(models ${KW_ROOT}/tests/models)
set(host ${CMAKE_CURRENT_LIST_DIR})
set(named DEFINES PORT_BOARD="sim" KW_BOOT_CHIP_ID=0x51u KW_BOOT_BOARD_ID=0x52u)
set(pin WITHOUT KW_CFG_MODULES KW_CFG_FS KW_CFG_SHELL KW_CFG_FW
  PIN KW_CFG_BOOT=1 KW_CFG_IMAGE_INFO=1 KW_CFG_LOG_LEVEL=0 KW_CFG_MODULES=0 KW_CFG_FS=0 KW_CFG_SHELL=0 KW_CFG_FW=0)
# port_host.c is the information block, the request bits and the reset.
# port_host.c가 정보 블록, 요청 비트, 리셋 역할을 맡는다.
set(host_components ${components})
list(REMOVE_ITEM host_components boot)

set(conf SOURCES ${conf_items} host/test_port.c host/port_host.c COMPONENTS ${host_components} ${pin})
set(lines DTS full DT_OVERLAYS ${host}/lines.overlay.dts)
kw_add_host_test(port VARIANTS c01 c02 c04 c01t c04t c02-swlock c04-synclock ${conf} ${lines} ${named} PORT_HAVE_LINES=1)
kw_add_host_test(port_bare VARIANTS c01 c02 c04 ${conf} DTS full ${named} PORT_HAVE_LINES=0)    # no test device
    # 테스트 장치가 없다.

set(drv SOURCES ${drv_items} host/test_port_drv.c host/port_host.c
  ${models}/clk_reg_model.c ${models}/dw_mshc_model.c ${models}/emmc_card_model.c ${models}/i2c_regdev_model.c ${models}/kw_regfile.c
  ${models}/nor_chip_model.c ${models}/pl080_model.c ${models}/spmi_bus_model.c ${models}/xi2c_model.c ${models}/xspi_model.c
  ${models}/xspmi_model.c ${models}/xtimer_model.c ${models}/xuart_model.c ${models}/xwdt_model.c
  COMPONENTS ${host_components} storage DTS full DT_OVERLAYS ${host}/drv.overlay.dts
  ${pin} CONFIG KW_CFG_STORAGE=1 KW_CFG_EMMC=1 KW_CFG_RAMDISK_BYTES=4096)
set(fixture PORT_FIXTURE_H="${host}/port_fixture.h")
kw_add_host_test(port_drv VARIANTS c01 c02 c04 ${drv} ${named} ${fixture})

# Negative controls: a runner that does not notice that its record is gone would reset the chip for ever, and a mutex that
# everybody gets at once is found by the items.
# 음성 대조군이다. 기록이 사라진 것을 감지하지 못하는 실행기는 칩을 계속 리셋하게 된다. 모두가 동시에 획득하는 mutex는 검사 항목이
# 찾아낸다.
file(READ port_run.c text)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS port_run.c)
string(REPLACE "run.lost = 1;" "run.lost = 0;" defect "${text}")
if(defect STREQUAL text)
  message(FATAL_ERROR "tests/port/port_run.c does not note a lost record as it did: adapt the planted defect")
endif()
file(CONFIGURE OUTPUT port_run_defect.c CONTENT "${defect}" @ONLY)
list(TRANSFORM drv REPLACE "^port_run[.]c$" ${CMAKE_CURRENT_BINARY_DIR}/port_run_defect.c)
kw_add_host_test(port_drv_control VARIANTS c01 ${drv} ${named} ${fixture} EXPECT FAIL)
target_include_directories(t_port_drv_control_c01 PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
kw_add_host_test(port_control VARIANTS c02 ${conf} ${lines} ${named} PORT_HAVE_LINES=1 EXPECT FAIL)
kw_planted_defect(host_port_control_c02 kernel/kw_sync.c "} else if (m->owner == cur) {" "} else if (m->owner != NULL) {")
