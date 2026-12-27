# Firmware with a device of every class, with most options off and with them on: for its size, for the list of exported names and
# for programs that use the classes; and the same description without the driver model. Built and checked, run by nobody.
# 각 클래스의 장치를 하나씩 넣은 펌웨어를 대부분의 옵션을 끈 경우와 켠 경우로 나눠 빌드한다. 크기, 내보낸 이름 목록, 클래스를 쓰는
# 프로그램을 검사한다. 같은 구성을 드라이버 모델 없이도 빌드한다. 빌드와 검사만 하고 실행하지 않는다.
if(NOT KW_BOARD MATCHES "^emu_m[03]$")
  return()
endif()
set(components kernel work arch arch_kernel arch_common soc boot libc libgcc crc storage)
set(off KW_CFG_STORAGE=1 KW_CFG_EMMC=1 KW_CFG_HANDLER_STACK_SIZE=1024)
set(target KW_CFG_I2C_TARGET=1 KW_CFG_I2C_MAP=1)
set(on ${off} KW_CFG_WDT_SERVICE=1 KW_CFG_SERIAL_RX_RING=64 KW_CFG_SERIAL_TX_RING=64
    KW_CFG_DMA_CYCLIC=1 KW_CFG_PL080_LLI=4 KW_CFG_MMC_DMA=1 KW_CFG_EMMC_CACHE=1 KW_CFG_EMMC_SLEEP=1 KW_CFG_EMMC_ERASE=1
    KW_CFG_EMMC_RELIABLE=1 KW_CFG_EMMC_POWER_OFF_NOTIFY=1)
set(dts DT_OVERLAYS classes.overlay.dts)

# With the target role of I2C, which has names for drivers and for programs, and the DMA of the eMMC hosts, which has one for drivers.
# 드라이버와 프로그램용 이름이 있는 I2C 타깃 역할과 드라이버용 이름이 하나 있는 eMMC 호스트 DMA를 넣는다.
kw_add_image(classes         COMPONENTS ${components} module SOURCES main.c ${dts}
             CONFIG ${off} ${target} KW_CFG_MMC_DMA=1 KW_CFG_MODULES=1 KW_CFG_DRIVER_MODULES=1 EXPORTS ALL)
# Programs only, no loadable drivers; what a derived board may change in the classes is changed.
# 로드 가능한 드라이버 없이 프로그램만 쓴다. 파생 보드가 바꿀 수 있는 클래스 설정을 변경한다.
kw_add_image(classes_options COMPONENTS ${components} module SOURCES main.c ${dts}
             CONFIG ${on} KW_CFG_MODULES=1 EXPORTS ALL)
# The options of the classes have no effect without the driver model, and nothing of a driver is left.
# 드라이버 모델이 없으면 클래스 옵션은 효과가 없고 드라이버 코드도 남지 않는다.
kw_add_image(classes_none    COMPONENTS ${components} SOURCES main.c ${dts} CONFIG ${on} ${target} KW_CFG_DRIVER_MODEL=0)

# Programs that are built for the first firmware.
# 첫 번째 펌웨어용으로 빌드하는 프로그램.
kw_add_module(class_user FIRMWARE classes SOURCES user.c)
kw_add_module(class_gate FIRMWARE classes SOURCES gate.c)
set_property(GLOBAL APPEND PROPERTY KW_EMU_TARGETS class_user class_gate classes.sdk classes_options.sdk)
add_test(NAME emu.classes COMMAND ${KW_PYTHON} -B ${CMAKE_CURRENT_SOURCE_DIR}/check.py ${KW_ROOT} ${CMAKE_BINARY_DIR}/images
         ${CMAKE_CURRENT_BINARY_DIR})
set_tests_properties(emu.classes PROPERTIES LABELS emu TIMEOUT 120)
