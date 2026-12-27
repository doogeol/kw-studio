# Start from the information block. The component reads the RAM of boot_stub.c, for as many cores as the variant has.
set(list COMPONENTS kernel work arch arch_kernel arch_common soc boot crc)
set_property(SOURCE ${KW_ROOT}/subsys/boot/kw_boot.c PROPERTY COMPILE_OPTIONS -include ${CMAKE_CURRENT_SOURCE_DIR}/boot_stub.h)
kw_add_host_test(boot SOURCES test_boot.c boot_stub.c ${list} CONFIG KW_CFG_BOOT=1 KW_CFG_CPU_HZ=48000000)
# The reset clock of vectors I2 and I3, and a board that sets its clocks itself.
kw_add_host_test(boot_8mhz SOURCES test_boot.c boot_stub.c VARIANTS c01 c02 ${list} CONFIG KW_CFG_BOOT=1 KW_CFG_CPU_HZ=8000000)
kw_add_host_test(boot_hook SOURCES test_boot.c boot_stub.c VARIANTS c01 c02 c04 ${list}
  CONFIG KW_CFG_BOOT=1 KW_CFG_CPU_HZ=48000000 KW_CFG_BOARD_CLOCK_INIT=1)
# A chip with four cores, an image for one or two of them.
kw_add_host_test(boot_chip4 SOURCES test_boot.c boot_stub.c VARIANTS c01 c02 ${list} CONFIG KW_CFG_BOOT=1 KW_CFG_CPU_HZ=48000000
  DEFINES BOOT_STUB_CPUS=4)
# Storage devices are synced before a reset; the test has the function of the component storage.
kw_add_host_test(boot_storage SOURCES test_boot.c boot_stub.c VARIANTS c01 ${list}
  CONFIG KW_CFG_BOOT=1 KW_CFG_CPU_HZ=48000000 KW_CFG_STORAGE=1)
# A chip without such a stage: what kw/boot.h offers then.
kw_add_host_test(boot_off SOURCES test_boot_off.c VARIANTS c01 c04 ${list} CONFIG KW_CFG_BOOT=0)

# The updater, once per medium. The test compiles kw_update.c itself, so its object leaves the set. The chip is that of the
# contract's examples (section 9), with two CPU kinds.
set(spi ${KW_ROOT}/tests/drivers/spi)
set(models ${KW_ROOT}/tests/models)
set(nor ${models}/nor_chip_model.c ${spi}/spi_world.c ${models}/xspi_model.c ${models}/xqspi_model.c ${models}/kw_regfile.c)
set(chip KW_DT_CODE_RAM_BASE=0x10000000u KW_DT_CODE_RAM_SIZE=0x20000u KW_DT_LOADER_RAM_SIZE=0x4000u KW_BOOT_CHIP_ID=0x4B01
         KW_BOOT_BOARD_ID=1 KW_BOOT_CPU_ACCEPT=0xAu)
function(kw_add_update_test area)
  cmake_parse_arguments(A "" "SOURCE;EXPECT" "OVERLAYS;CONFIG;DEFINES;COMPONENTS" ${ARGN})
  set(rest)
  if(A_EXPECT)
    set(rest EXPECT ${A_EXPECT})
  endif()
  if(NOT A_SOURCE)
    set(A_SOURCE test_update.c)
  endif()
  set(emmc)
  list(GET A_OVERLAYS 0 first)
  if(first STREQUAL "update_nor.overlay.dts")
    set(world ${nor})
    set(overlays ${spi}/spi.overlay.dts)
  else()
    set(world)
    set(overlays)
    set(emmc KW_CFG_EMMC=1)
  endif()
  foreach(overlay ${A_OVERLAYS})
    list(APPEND overlays ${CMAKE_CURRENT_SOURCE_DIR}/${overlay})
  endforeach()
  kw_add_host_test(${area} VARIANTS c01 SOURCES ${A_SOURCE} boot_stub.c ${world} ${KW_TEST_STUB_KERNEL}
    COMPONENTS arch soc storage boot crc ${A_COMPONENTS} DTS full DT_OVERLAYS ${overlays} ${rest} DEFINES ${chip} ${A_DEFINES}
    CONFIG KW_CFG_BOOT=1 KW_CFG_STORAGE=1 KW_CFG_UPDATE=1 KW_CFG_CPU_HZ=48000000 KW_CFG_BOOT_VERSION=0x10002 ${emmc} ${A_CONFIG})
  target_include_directories(t_${area}_c01 PRIVATE ${spi})
  get_target_property(files host_${area}_c01.normal SOURCES)
  list(FILTER files EXCLUDE REGEX "/subsys/boot/kw_update[.]c$|/subsys/emmc/|/drivers/mmc/mmc_core[.]c$")
  set_property(TARGET host_${area}_c01.normal PROPERTY SOURCES ${files})
endfunction()
kw_add_update_test(update_nor  OVERLAYS update_nor.overlay.dts  CONFIG KW_CFG_BOOT_ROLLBACK=1)
kw_add_update_test(update_boot OVERLAYS update_boot.overlay.dts CONFIG KW_CFG_BOOT_ROLLBACK=1)
kw_add_update_test(update_user OVERLAYS update_user.overlay.dts)
# Another maker of the flash: no volatile write protection.
kw_add_update_test(update_nor_mx OVERLAYS update_nor.overlay.dts DEFINES UPDATE_NOR_PART="MX25L12833F")
# A board without a second BL1 slot, and with read-only ones.
kw_add_update_test(update_readonly OVERLAYS update_readonly.overlay.dts DEFINES UPDATE_READONLY=1)
# A chip whose RAM does not keep the request.
kw_add_update_test(update_nor_advance  OVERLAYS update_nor.overlay.dts  CONFIG KW_CFG_BOOT_NO_RETAINED_RAM=1)
kw_add_update_test(update_boot_advance OVERLAYS update_boot.overlay.dts CONFIG KW_CFG_BOOT_NO_RETAINED_RAM=1)

# The shell commands. An image without a file system: tests/target/boot.
kw_add_update_test(update_shell_nor SOURCE test_update_shell.c OVERLAYS update_nor.overlay.dts COMPONENTS shell fmt err fs littlefs
  CONFIG KW_CFG_SHELL=1 KW_CFG_UPDATE_SHELL=1 KW_CFG_FS=1)
kw_add_update_test(update_shell_boot SOURCE test_update_shell.c OVERLAYS update_boot.overlay.dts COMPONENTS shell fmt err fs littlefs
  CONFIG KW_CFG_SHELL=1 KW_CFG_UPDATE_SHELL=1 KW_CFG_FS=1)

# Power cuts at every write, program and erase. An eMMC block is written reliably (old or new after a cut) or plainly.
set(cut SOURCE test_update_cut.c)
kw_add_update_test(update_cut_nor         ${cut} OVERLAYS update_nor.overlay.dts)
kw_add_update_test(update_cut_nor_advance ${cut} OVERLAYS update_nor.overlay.dts CONFIG KW_CFG_BOOT_NO_RETAINED_RAM=1)
kw_add_update_test(update_cut_boot        ${cut} OVERLAYS update_boot.overlay.dts)
kw_add_update_test(update_cut_boot_plain  ${cut} OVERLAYS update_boot.overlay.dts CONFIG KW_CFG_EMMC_RELIABLE=0)
kw_add_update_test(update_cut_user        ${cut} OVERLAYS update_user.overlay.dts)
kw_add_update_test(update_cut_user_plain  ${cut} OVERLAYS update_user.overlay.dts CONFIG KW_CFG_EMMC_RELIABLE=0)
kw_add_update_test(update_cut_boot_advance ${cut} OVERLAYS update_boot.overlay.dts CONFIG KW_CFG_BOOT_NO_RETAINED_RAM=1
  KW_CFG_EMMC_RELIABLE=0)

# Negative controls: the updater with a planted defect must fail.
set(updater ${KW_ROOT}/subsys/boot/kw_update.c)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${updater})
function(kw_add_update_control area good bad)
  file(READ ${updater} text)
  string(REPLACE "${good}" "${bad}" defect "${text}")
  if(defect STREQUAL text)
    message(FATAL_ERROR "no text \"${good}\" in ${updater}: adapt the planted defect")
  endif()
  set(dir ${CMAKE_CURRENT_BINARY_DIR}/${area})
  file(CONFIGURE OUTPUT ${dir}/kw_update_defect.c CONTENT "${defect}" @ONLY)
  kw_add_update_test(${area} ${ARGN} DEFINES UPDATE_DEFECT=1 EXPECT FAIL)
  target_include_directories(t_${area}_c01 PRIVATE ${dir})
endfunction()
# Without the check of the slot, of the piece, of the closed areas (kw/guard.h).
foreach(layer UPDATE_L3 UPDATE_PIECE POLICY)
  string(TOLOWER ${layer} name)
  kw_add_update_test(update_no_${name}_control OVERLAYS update_nor.overlay.dts DEFINES "KW_GUARD_MUT=KW_GUARD_BIT(${layer})" EXPECT FAIL)
endforeach()
# It believes the payload without reading it back.
kw_add_update_control(update_control "if (r == KW_OK && crc != want)" "if (r == KW_OK && crc != want && want == 0u)"
  OVERLAYS update_boot.overlay.dts)
# It lets only the holder give up the open update.
kw_add_update_control(update_abort_control "if (u == NULL || upd.writer == u)" "if (upd.writer == u)"
  OVERLAYS update_boot.overlay.dts)
# It erases the head of the slot without having destroyed the header: an erase that is cut short leaves the header beside a state
# record that has forgotten a failed trial.
kw_add_update_control(update_cut_control "room_of(p->index) ? wipe(p) : KW_EINVAL" "room_of(p->index) ? KW_OK : KW_EINVAL" ${cut} OVERLAYS update_nor.overlay.dts)
# It leaves something in the write cache of an eMMC: the destroyed header, a state word, the new header, the record under it.
set(sync "        r = kw_part_sync(p);\n    if (r == KW_OK)\n")
set(cached ${cut} OVERLAYS update_boot.overlay.dts)
kw_add_update_control(update_cache_wipe_control "        r = kw_part_sync(p);\n    if (r != KW_OK)\n        return r;\n    r = slot_read"
  "        r = KW_OK;\n    if (r != KW_OK)\n        return r;\n    r = slot_read" ${cached})
kw_add_update_control(update_cache_word_control "${sync}        r = slot_read(p, STATE_AT" "        r = slot_read(p, STATE_AT" ${cached})
kw_add_update_control(update_cache_header_control "${sync}        r = slot_read(p, 0" "        r = slot_read(p, 0" ${cached})
foreach(advance 0 1)                                                # the word "trial" and the word "confirm" are lost
  kw_add_update_control(update_cache_record${advance}_control "        r = kw_part_sync(p);            /*" "        r = KW_OK;            /*" ${cached}
    CONFIG KW_CFG_BOOT_NO_RETAINED_RAM=${advance})
endforeach()
# It cannot confirm an image whose state record a power cut has left unreadable; and it takes a lost record for "was not confirmed".
kw_add_update_control(update_lost_record_control "if (r != KW_EIO || word != WORD_CONFIRM)" "if (r != KW_EIO || word != WORDS)"
  OVERLAYS update_boot.overlay.dts)
kw_add_update_control(update_tidy_control "if (s->reject == 0u && how(type)" "if (how(type)" OVERLAYS update_boot.overlay.dts)
# It installs without a word (contract 4.2): a complete header that nothing calls a trial.
kw_add_update_control(update_cut_word_control "can_try(u->slot) ? WORD_TRIAL : WORDS" "WORDS" ${cut} OVERLAYS update_boot.overlay.dts)
