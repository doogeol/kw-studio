# The partition layer (component storage) on classes flash, block and mmc.
set(dir ${CMAKE_CURRENT_SOURCE_DIR})
set(models ${KW_ROOT}/tests/models)
set(spi ${KW_ROOT}/tests/drivers/spi)
set(nor ${models}/nor_chip_model.c ${spi}/spi_world.c ${models}/xspi_model.c ${models}/xqspi_model.c ${models}/kw_regfile.c)

# Partitions on NOR and RAM disk, file systems on them: the real kernel. A RAM disk needs whole blocks in the cache of a file
# system; with the small one of the other tests, mounting on it is refused.
set(kernel SOURCES test_storage.c ${nor} ${KW_TEST_POOL}
  COMPONENTS kernel work arch arch_kernel arch_common soc fs littlefs storage
  DTS full DT_OVERLAYS ${spi}/spi.overlay.dts ${dir}/partitions.overlay.dts
  CONFIG KW_CFG_STORAGE=1 KW_CFG_RAMDISK_BYTES=20480)
kw_add_host_test(storage VARIANTS c01 c04 ${kernel} KW_CFG_FS_CACHE=512 WITHOUT KW_CFG_SHELL KW_CFG_FS_CACHE)
kw_add_host_test(storage_small_cache VARIANTS c01 ${kernel} WITHOUT KW_CFG_SHELL)

# Images without a partition, and kw_storage_sync_all(): the kernel stand-in.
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
kw_add_host_test(storage_mmc VARIANTS c01 SOURCES test_storage_mmc.c ${KW_TEST_STUB_KERNEL} COMPONENTS arch soc storage
  DTS full DT_OVERLAYS ${dir}/mmc.overlay.dts CONFIG KW_CFG_STORAGE=1 KW_CFG_EMMC=1)
target_include_directories(t_storage_mmc_c01 PRIVATE ${KW_ROOT}/tests/drivers/block)
get_target_property(files host_storage_mmc_c01.normal SOURCES)
list(FILTER files EXCLUDE REGEX "/subsys/emmc/|/drivers/mmc/mmc_core[.]c$")
set_property(TARGET host_storage_mmc_c01.normal PROPERTY SOURCES ${files})

# Requests that leave a partition or its block device, on the kernel stand-in; and the same without the check of the block device,
# whose block numbers can wrap to another block of the partition.
include(${KW_ROOT}/tests/drivers/dma/dma.inc)        # kw_dma_control()
set(sweep VARIANTS c01 SOURCES test_storage_sweep.c ${KW_TEST_STUB_KERNEL} COMPONENTS arch soc storage
    DTS full DT_OVERLAYS ${dir}/sweep.overlay.dts CONFIG KW_CFG_STORAGE=1 KW_CFG_RAMDISK_BYTES=20480)
kw_add_host_test(storage_sweep ${sweep})
kw_dma_control(storage_sweep_control ${KW_ROOT}/subsys/storage/kw_storage.c "    return block >= pb->bd.block_count || off > "
               "    return block == 0xFFFFFFFEu || off > " ${sweep} DEFINES KW_SWEEP_MUTANT=2)
foreach(area storage_sweep storage_sweep_control)
  target_include_directories(t_${area}_c01 PRIVATE ${KW_ROOT}/drivers)
endforeach()
