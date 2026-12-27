# The partition layer (component storage) on classes flash, block and mmc.
# flash, block, mmc 클래스 위의 파티션 계층(storage 구성 요소).
set(dir ${CMAKE_CURRENT_SOURCE_DIR})
set(models ${KW_ROOT}/tests/models)
set(spi ${KW_ROOT}/tests/drivers/spi)
set(nor ${models}/nor_chip_model.c ${spi}/spi_world.c ${models}/xspi_model.c ${models}/xqspi_model.c ${models}/kw_regfile.c)

# Partitions on NOR and RAM disk, file systems on them: the real kernel. A RAM disk needs whole blocks in the cache of a file
# system; with the small one of the other tests, mounting on it is refused.
# 실제 커널에서 NOR와 RAM 디스크의 파티션 및 그 위의 파일 시스템을 시험한다. RAM 디스크는 파일 시스템 캐시에 블록 전체가 들어가야
# 한다. 다른 테스트의 작은 캐시를 쓰면 마운트가 거부된다.
set(kernel SOURCES test_storage.c ${nor} ${KW_TEST_POOL}
  COMPONENTS kernel work arch arch_kernel arch_common soc fs littlefs storage
  DTS full DT_OVERLAYS ${spi}/spi.overlay.dts ${dir}/partitions.overlay.dts
  CONFIG KW_CFG_STORAGE=1 KW_CFG_RAMDISK_BYTES=20480)
kw_add_host_test(storage VARIANTS c01 c04 ${kernel} KW_CFG_FS_CACHE=512 WITHOUT KW_CFG_SHELL KW_CFG_FS_CACHE)
kw_add_host_test(storage_small_cache VARIANTS c01 ${kernel} WITHOUT KW_CFG_SHELL)

# Images without a partition, and kw_storage_sync_all(): the kernel stand-in.
# 파티션이 없는 이미지와 kw_storage_sync_all()에는 커널 대체 구현을 쓴다.
function(kw_add_sync_test area)
  cmake_parse_arguments(A "" "" "MORE;OVERLAYS;CONFIG" ${ARGN})
  set(overlays)
  if(A_OVERLAYS)
    set(overlays DT_OVERLAYS ${A_OVERLAYS})
  endif()
  kw_add_host_test(${area} VARIANTS c01 SOURCES test_storage_sync.c ${A_MORE} ${KW_TEST_STUB_KERNEL}
                   COMPONENTS arch soc storage DTS full ${overlays} CONFIG ${A_CONFIG})
  target_include_directories(t_${area}_c01 PRIVATE ${spi} ${KW_ROOT}/tests/drivers/block)
endfunction()
set(with_nor ${spi}/spi.overlay.dts ${dir}/nor.overlay.dts)
kw_add_sync_test(storage_sync     MORE ${nor} OVERLAYS ${with_nor} ${dir}/blocks.overlay.dts CONFIG KW_CFG_STORAGE=1)
kw_add_sync_test(storage_sync_off MORE ${nor} OVERLAYS ${with_nor} ${dir}/blocks.overlay.dts CONFIG KW_CFG_STORAGE=0)
kw_add_sync_test(storage_sync_nor MORE ${nor} OVERLAYS ${with_nor} CONFIG KW_CFG_STORAGE=1)
kw_add_sync_test(storage_sync_none CONFIG KW_CFG_STORAGE=1)
foreach(variant c01 c04)
  target_include_directories(t_storage_${variant} PRIVATE ${spi})
endforeach()
target_include_directories(t_storage_small_cache_c01 PRIVATE ${spi})

# Class mmc: the test takes the place of the eMMC subsystem, so its sources leave the set.
# mmc 클래스 테스트가 eMMC 서브시스템을 대신하므로 해당 소스는 목록에서 뺀다.
kw_add_host_test(storage_mmc VARIANTS c01 SOURCES test_storage_mmc.c ${KW_TEST_STUB_KERNEL} COMPONENTS arch soc storage
  DTS full DT_OVERLAYS ${dir}/mmc.overlay.dts CONFIG KW_CFG_STORAGE=1 KW_CFG_EMMC=1)
target_include_directories(t_storage_mmc_c01 PRIVATE ${KW_ROOT}/tests/drivers/block)
get_target_property(files host_storage_mmc_c01.normal SOURCES)
list(FILTER files EXCLUDE REGEX "/subsys/emmc/|/drivers/mmc/mmc_core[.]c$")
set_property(TARGET host_storage_mmc_c01.normal PROPERTY SOURCES ${files})

# Requests that leave a partition or its block device, on the kernel stand-in; and the same without each check of the layer. The test
# compiles the layer itself, to reach the checks behind the first one.
# 커널 대체 구현으로 파티션이나 블록 장치의 범위를 벗어나는 요청을 시험한다. 계층의 각 검사를 하나씩 뺀 경우도 반복한다. 첫 검사
# 뒤의 검사까지 접근하도록 테스트에서 계층을 직접 컴파일한다.
include(${KW_ROOT}/tests/harness/guard_controls.inc)
function(kw_leave_out regex)
  foreach(area ${ARGN})
    get_target_property(files host_${area}_c01.normal SOURCES)
    list(FILTER files EXCLUDE REGEX "${regex}")
    set_property(TARGET host_${area}_c01.normal PROPERTY SOURCES ${files})
  endforeach()
endfunction()
set(sweep VARIANTS c01 SOURCES test_storage_sweep.c ${KW_TEST_STUB_KERNEL} COMPONENTS arch soc storage
    DTS full DT_OVERLAYS ${dir}/sweep.overlay.dts CONFIG KW_CFG_STORAGE=1 KW_CFG_RAMDISK_BYTES=20480)
kw_add_host_test(storage_sweep ${sweep})
kw_guard_controls(storage_sweep LAYERS PART_L1 PART_L3 PART_L4 PB_L3 PB_L4 PATH PART_L3 PART_L4 PB_L3 PB_L4 TEST ${sweep})
set(areas storage_sweep storage_sweep_blind_control)
foreach(layer part_l1 part_l3 part_l4 pb_l3 pb_l4)
  list(APPEND areas storage_sweep_no_${layer}_control)
endforeach()
foreach(area ${areas})
  target_include_directories(t_${area}_c01 PRIVATE ${KW_ROOT}/drivers)
endforeach()
kw_leave_out("/subsys/storage/kw_storage[.]c$" ${areas})

# Areas that are closed for writing, by every way to them. The test says itself how the system was started. Without the check they
# are written: nothing else is there for that but the protection of a flash chip.
# 모든 경로로 쓰기 금지 영역에 접근해 본다. 시스템 시동 방식은 테스트가 직접 지정한다. 검사를 빼면 플래시 칩 자체의 보호 외에 쓸
# 수 없게 막는 장치가 없어 쓰기가 일어난다.
set(policy VARIANTS c01 SOURCES test_storage_guard.c ${nor} ${KW_TEST_STUB_KERNEL} COMPONENTS arch soc storage fs littlefs
    DTS full DT_OVERLAYS ${spi}/spi.overlay.dts ${dir}/policy.overlay.dts
    WITHOUT KW_CFG_SHELL CONFIG KW_CFG_BOOT=1 KW_CFG_CPU_HZ=48000000 KW_CFG_STORAGE=1 KW_CFG_RAMDISK_BYTES=20480)
kw_add_host_test(storage_policy ${policy})
kw_add_host_test(storage_policy_small ${policy} KW_CFG_STORAGE_GUARD=1)
kw_guard_controls(storage_policy ALONE POLICY TEST ${policy})
# kw_flash_cmd() with the address of an erase as data, behind a byte too many or on other lines: the check of the area would look
# elsewhere. Without the entry check of the form the last check of the driver has to stop it.
# kw_flash_cmd()에서 지우기 주소를 데이터로 보내거나, 바이트 하나를 더 넣은 뒤 보내거나, 다른 라인으로 보내면 영역 검사가 엉뚱한
# 위치를 살핀다. 진입 시 형식 검사를 빼도 드라이버의 마지막 검사가 막아야 한다.
include(${KW_ROOT}/tests/drivers/dma/dma.inc)        # kw_dma_control()
                                                     # kw_dma_control() 호출
kw_dma_control(storage_policy_hidden_control ${KW_ROOT}/drivers/flash/spi_nor.c "(row == NULL || c.addr_len == row[1]) && (c.flags & NOR_LINES) == (row != NULL ? row[2] : 0u)" "cmd != 0u"
               ${policy} DEFINES KW_SWEEP_MUTANT=1)
foreach(area storage_policy storage_policy_small storage_policy_no_policy_control storage_policy_hidden_control)
  target_include_directories(t_${area}_c01 PRIVATE ${spi} ${KW_ROOT}/drivers)
endforeach()
