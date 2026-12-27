# The suites of the eMMC subsystem on the two controllers of Synopsys, each with its driver, its register model and the device
# model: the same test files as on the host without registers (fake.cmake).
# Synopsys 컨트롤러 두 개에 각각 드라이버, 레지스터 모델, 장치 모델을 붙여 eMMC 서브시스템 테스트 모음을 실행한다. 레지스터 없는
# 호스트(fake.cmake)와 같은 테스트 파일을 쓴다.
#
# _time: on the one-thread stand-in, whose virtual time reaches a limit of a minute. The others: on the real kernel, with the
# file system.
# _time은 가상 시간으로 1분 한도까지 갈 수 있는 단일 스레드 대역에서, 나머지는 파일 시스템을 포함한 실제 커널에서 실행한다.
include(${CMAKE_CURRENT_LIST_DIR}/../dma/dma.inc)               # kw_dma_control()
                                                                # kw_dma_control() 호출
set(dir ${CMAKE_CURRENT_LIST_DIR})
set(models ${KW_ROOT}/tests/models)
set(options KW_CFG_EMMC_CACHE=1 KW_CFG_EMMC_ERASE=1 KW_CFG_EMMC_RELIABLE=1 KW_CFG_EMMC_SLEEP=1 KW_CFG_EMMC_POWER_OFF_NOTIFY=1)
set(dw dw_suites.c mmc_shell.c ${models}/dw_mshc_model.c ${models}/kw_regfile.c)
set(dw_board ${dir}/dw.overlay.dts)
set(dw_dma ${dir}/dw_dma.overlay.dts)
set(sdhci sdhci_suites.c mmc_shell.c ${models}/dwcmshc_model.c ${models}/clk_reg_model.c)
set(sdhci_board ${dir}/sdhci.overlay.dts)
set(sdhci_dma ${dir}/sdhci_dma.overlay.dts)

# mmc_suites(<area> <variant> dw|sdhci [STAND_IN [TICK_HZ n]] [SOURCES ...] [BOARD <overlay>...] [DEFINES ...] [CONFIG ...] [CONTROL <file> <good> <bad>])
# BOARD: overlays between that of the host and that of the partitions: a derived board. A list that has that of the host is complete.
# mmc_suites(<area> <variant> dw|sdhci [STAND_IN [TICK_HZ n]] [SOURCES ...] [BOARD <overlay>...] [DEFINES ...] [CONFIG ...]
# [CONTROL <file> <good> <bad>]) 호출에서 BOARD는 호스트와 파티션 오버레이 사이에 적용하는 파생 보드용 오버레이다. 목록에 호스트
# 오버레이가 있으면 이미 완전한 목록이다.
function(mmc_suites area variant host)
  cmake_parse_arguments(A "STAND_IN" "TICK_HZ" "SOURCES;BOARD;DEFINES;CONFIG;CONTROL" ${ARGN})
  set(common mmc_fixture.c test_emmc_core.c test_emmc_errors.c test_emmc_pm.c test_emmc_board.c ${A_SOURCES} ${${host}} ${models}/emmc_card_model.c)
  if(NOT A_BOARD MATCHES "${host}[.]overlay")
    list(PREPEND A_BOARD ${${host}_board})
  endif()
  set(board DTS full DT_OVERLAYS ${A_BOARD} ${dir}/${host}_suites.overlay.dts)
  set(on KW_CFG_EMMC=1 KW_CFG_STORAGE=1 ${A_CONFIG})
  set(without)
  if(A_TICK_HZ)
    set(without WITHOUT KW_CFG_TICK_HZ)
    list(APPEND on KW_CFG_TICK_HZ=${A_TICK_HZ})
  endif()
  if(A_STAND_IN)
    set(test VARIANTS ${variant} SOURCES ${common} ${KW_TEST_STUB_KERNEL} COMPONENTS arch soc storage ${board}
             DEFINES MMC_STAND_IN=1 ${A_DEFINES} ${without} CONFIG ${on})
  else()
    set(test VARIANTS ${variant} SOURCES ${common} test_emmc_fs.c ${KW_TEST_POOL}
             COMPONENTS kernel work arch arch_kernel arch_common soc fs littlefs storage ${board}
             DEFINES MMC_WITH_FS=1 ${A_DEFINES} WITHOUT KW_CFG_SHELL KW_CFG_FS_CACHE CONFIG ${on} KW_CFG_FS_CACHE=512)
  endif()
  if(A_CONTROL)
    list(GET A_CONTROL 0 file)
    list(GET A_CONTROL 1 good)
    set(bad)
    list(LENGTH A_CONTROL n)
    if(n GREATER 2)
      list(GET A_CONTROL 2 bad)
    endif()
    kw_dma_control(${area} ${file} "${good}" "${bad}" ${test})
  else()
    kw_add_host_test(${area} ${test})
  endif()
  target_include_directories(t_${area}_${variant} PRIVATE ${KW_ROOT}/tests/drivers/block)
endfunction()

foreach(host dw sdhci)
  mmc_suites(drv_mmc_${host}_suites_time c01 ${host} STAND_IN)
  mmc_suites(drv_mmc_${host}_suites_dma_time c01 ${host} STAND_IN BOARD ${${host}_dma} CONFIG KW_CFG_MMC_DMA=1 ${options})
  mmc_suites(drv_mmc_${host}_suites c04 ${host})
  mmc_suites(drv_mmc_${host}_suites_dma c02 ${host} BOARD ${${host}_dma} CONFIG KW_CFG_MMC_DMA=1 ${options})
  # The controller fails behind every single register access. A slow tick: a wait of a minute takes fewer steps.
  # 모든 레지스터 접근 직후를 돌아가며 컨트롤러를 실패시킨다. 틱을 느리게 해 1분 대기에 필요한 단계 수를 줄인다.
  mmc_suites(drv_mmc_sweep_${host} c01 ${host} STAND_IN SOURCES test_mmc_sweep.c DEFINES MMC_SWEEP=1 CONFIG KW_CFG_EMMC_RETRIES=1 TICK_HZ 100)
  mmc_suites(drv_mmc_sweep_${host}_dma c01 ${host} STAND_IN SOURCES test_mmc_sweep.c BOARD ${${host}_dma}
             DEFINES MMC_SWEEP=1 CONFIG KW_CFG_MMC_DMA=1 KW_CFG_EMMC_RETRIES=1 TICK_HZ 100)
  # The internal DMA does not confirm its stop: with a bus clock that can be switched off, on a chip where it cannot, and with the
  # handler on another core.
  # 내부 DMA가 정지를 확인하지 않는 경우를 시험한다. 버스 클록을 끌 수 있을 때, 끌 수 없는 칩, 핸들러가 다른 코어에 있을 때를
  # 다룬다.
  set(stuck SOURCES test_mmc_stuck.c DEFINES MMC_SWEEP=2 CONFIG KW_CFG_MMC_DMA=1 KW_CFG_EMMC_RETRIES=1)
  mmc_suites(drv_mmc_stuck_${host} c01 ${host} STAND_IN BOARD ${${host}_dma} ${stuck} TICK_HZ 100)
  mmc_suites(drv_mmc_stuck_${host}_fixed c01 ${host} STAND_IN BOARD ${${host}_dma} ${dir}/${host}_fixed.overlay.dts ${stuck} TICK_HZ 100)
  mmc_suites(drv_mmc_stuck_${host}_kernel c02 ${host} BOARD ${${host}_dma} ${stuck})
endforeach()

# Negative controls, each with one defect: an event of the FIFO that is not cleared behind its service; a clock that counts as set
# although the controller has died; a transfer that hangs and is left to the next command; a reset that counts as confirmed by a
# controller that does not answer any more.
# 음성 대조군마다 결함 하나를 넣는다. 처리한 FIFO 이벤트를 지우지 않거나 컨트롤러가 멈췄는데도 클록을 설정했다고 본다. 멈춘 전송을
# 다음 명령까지 남겨 두거나 더는 응답하지 않는 컨트롤러가 리셋을 확인했다고 본다.
set(driver ${KW_ROOT}/drivers/mmc/dw_mshc.c)
mmc_suites(drv_mmc_dw_suites_event_control c01 dw STAND_IN CONTROL ${driver}
           "    kw_reg_write32(b + DW_RINTSTS, st & (DW_INT_RXDR | DW_INT_TXDR))" "(void)b")
mmc_suites(drv_mmc_sweep_dw_control c01 dw STAND_IN SOURCES test_mmc_sweep.c DEFINES MMC_SWEEP=1 CONFIG KW_CFG_EMMC_RETRIES=1
           TICK_HZ 100 CONTROL ${driver} "if (kw_reg_read32(b + DW_CLKDIV) != div || kw_reg_read32(b + DW_CLKENA) != 1u)" "if (0)")
mmc_suites(drv_mmc_sweep_sdhci_control c01 sdhci STAND_IN SOURCES test_mmc_sweep.c DEFINES MMC_SWEEP=1
           CONFIG KW_CFG_EMMC_RETRIES=1 TICK_HZ 100 CONTROL ${KW_ROOT}/drivers/mmc/dwcmshc.c
           "if ((kw_reg_read32(b + SDH_PSTATE) & (SDH_PS_INHIBIT_CMD | SDH_PS_INHIBIT_DAT)) != 0u)" "if (0)")

mmc_suites(drv_mmc_stuck_dw_control c01 dw STAND_IN BOARD ${dw_dma} ${stuck} TICK_HZ 100 CONTROL ${driver}
           "return v + 1u > 1u ? r : KW_ETIMEOUT" "return v != 0xFFFFFFFFu ? r : KW_ETIMEOUT")
mmc_suites(drv_mmc_stuck_sdhci_control c01 sdhci STAND_IN BOARD ${sdhci_dma} ${stuck} TICK_HZ 100 CONTROL ${KW_ROOT}/drivers/mmc/dwcmshc.c
           "return v != 0u && v != 0xFFFFu ? r : KW_ETIMEOUT" "return v != 0xFFFFu ? r : KW_ETIMEOUT")

# ---- Derived boards: the same C files, only the description differs ----------------------------------------------------------
# 파생 보드는 같은 C 파일을 쓰고 구성 설명만 다르다.
set(derived ${dir}/derived)
# mmc_sources(<area> <regular expression> <regular expression>): the driver set of the area has a source that matches the first
# one and none that matches the second.
# mmc_sources(<area> <정규식> <정규식>)는 해당 영역의 드라이버 집합에 첫 정규식과 일치하는 소스가 있고 둘째와 일치하는 소스가
# 없는지 확인한다.
function(mmc_sources area has lacks)
  get_target_property(files host_${area}_c01.normal SOURCES)
  if(NOT files MATCHES "${has}" OR files MATCHES "${lacks}")
    message(FATAL_ERROR "${area}: its sources are not those of its devicetree: ${files}")
  endif()
endfunction()

mmc_suites(drv_mmc_derived_moved c01 dw STAND_IN BOARD ${derived}/moved.overlay.dts)
# The other controller under the alias of the first.
# 첫 컨트롤러의 별칭에 다른 컨트롤러를 연결한다.
mmc_suites(drv_mmc_derived_other_host c01 sdhci STAND_IN
           BOARD ${dw_board} ${dir}/dw_suites.overlay.dts ${sdhci_board} ${derived}/other_host.overlay.dts)
mmc_sources(drv_mmc_derived_other_host "mmc/dwcmshc" "mmc/dw_mshc")
# An older controller with a FIFO smaller than a block, 4 lines, no high speed, a device with byte addresses; and the second
# controller with a clock controller that divides, no card-detect pin, a vendor area at another place without the reset pin.
# 구형 컨트롤러에는 한 블록보다 작은 FIFO, 선 4개와 바이트 주소 장치가 있고 고속 모드는 없다. 두 번째 컨트롤러에서는 클록
# 컨트롤러가 분주하고 카드 감지 핀이 없으며 벤더 영역이 다른 위치에 있고 리셋 핀이 없다.
set(slow BOARD_PART='B' BOARD_WIDTH=4u BOARD_HS=0u BOARD_HZ=26000000u BOARD_RST=0u)
mmc_suites(drv_mmc_derived_small c01 dw STAND_IN BOARD ${derived}/dw_small.overlay.dts
           DEFINES MMC_BOARD_ONLY=1 ${slow} BOARD_DW_VERID=0x5342210Au)
mmc_suites(drv_mmc_derived_tc c01 sdhci STAND_IN BOARD ${dir}/sdhci_soc.overlay.dts DEFINES MMC_BOARD_ONLY=1 ${slow} BOARD_SDHCI_SOC=1)
# A board that switches the node off, and one derived from it that switches it on again.
# 노드를 끄는 보드와 그 보드에서 파생되어 노드를 다시 켜는 보드
mmc_suites(drv_mmc_derived_added c01 dw STAND_IN BOARD ${derived}/off.overlay.dts ${derived}/added.overlay.dts)
foreach(option 0 1)
  kw_add_host_test(drv_mmc_derived_none${option} VARIANTS c01 SOURCES test_emmc_none.c ${KW_TEST_STUB_KERNEL}
                   COMPONENTS arch soc storage DTS full DT_OVERLAYS ${dw_board} ${derived}/off.overlay.dts
                   CONFIG KW_CFG_STORAGE=1 KW_CFG_EMMC=${option})
  mmc_sources(drv_mmc_derived_none${option} "mmcclk" "/mmc/dw|mmc_core|subsys/emmc")
endforeach()
