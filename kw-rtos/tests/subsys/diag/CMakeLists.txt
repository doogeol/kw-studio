# Component mline, and component diag in three ways: switched off, all of it on, and the calls of the kernel into it.
# mline 구성 요소와 diag 구성 요소를 검사한다. diag는 비활성화, 전체 활성화, 커널에서의 호출 세 가지로 나눈다.
kw_add_host_test(mline SOURCES test_mline.c)
kw_add_host_test(diag SOURCES test_diag_off.c)
set(on KW_CFG_IMAGE_INFO=1 KW_CFG_LOG_LEVEL=4 KW_CFG_COUNTERS=1 KW_CFG_CRASH_RECORD=1 KW_CFG_SUPERVISE=1 KW_CFG_RECOVERY=1
       KW_CFG_DIAG_SHELL=1 KW_CFG_XFER=1 KW_CFG_BOOT=1)
kw_add_host_test(diag_on SOURCES test_diag_on.c ${KW_TEST_POOL} COMPONENTS ${KW_TEST_COMPONENTS}
  WITHOUT KW_CFG_SYS_WORKQ_STACK_SIZE CONFIG ${on} KW_CFG_SYS_WORKQ_STACK_SIZE=2304)     # what recovery and files need
      # 복구와 파일에 필요한 기능
# Without the component: the test brings the functions that the kernel calls.
# 구성 요소 없이 테스트에서 커널이 호출할 함수를 제공한다.
kw_add_host_test(diag_calls SOURCES test_diag_calls.c COMPONENTS kernel work arch arch_kernel arch_common soc
  CONFIG KW_CFG_IMAGE_INFO=1 KW_CFG_LOG_LEVEL=1 KW_CFG_CRASH_RECORD=1)
# The identity block and the command version.
# 식별 블록과 version 명령.
kw_add_host_test(ident SOURCES test_ident.c VARIANTS c01 COMPONENTS ${KW_TEST_COMPONENTS}
  CONFIG KW_CFG_IMAGE_INFO=1 KW_CFG_DIAG_SHELL=1 KW_CFG_BOOT_VERSION=0xFEDCBA98)
# The command status. The test stands in for the crash record, supervision and the boot information: their sources are taken
# out of the set. module.overlay.dts brings a device without a driver.
# status 명령을 검사한다. 테스트에서 크래시 기록, 감시 기능, 부트 정보를 대신하므로 해당 소스는 목록에서 뺀다.
# module.overlay.dts가 드라이버 없는 장치를 추가한다.
kw_add_host_test(status SOURCES test_status.c ${KW_TEST_POOL} VARIANTS c01 c02 c04 c02-swlock COMPONENTS ${KW_TEST_COMPONENTS} boot
  DTS full DT_OVERLAYS ${KW_ROOT}/tests/subsys/module/module.overlay.dts DT_MODULES moddev
  CONFIG KW_CFG_IMAGE_INFO=1 KW_CFG_DIAG_SHELL=1 KW_CFG_COUNTERS=1 KW_CFG_MEM_STATS=1 KW_CFG_SUPERVISE=1 KW_CFG_CRASH_RECORD=1
         KW_CFG_SYS_HEAP=1 KW_CFG_BOOT=1 KW_CFG_DRIVER_MODULES=1)
foreach(kw_variant c01 c02 c04 c02_swlock)
  get_target_property(kw_files host_status_${kw_variant}.normal SOURCES)
  list(FILTER kw_files EXCLUDE REGEX "/(kw_sup|kw_crash|kw_boot)[.]c$")
  set_property(TARGET host_status_${kw_variant}.normal PROPERTY SOURCES ${kw_files})
endforeach()
# The crash record, supervision and recovery. A test compiles the source that it is about itself and stands in for what that
# calls: crash_env.h. So the sources are taken out of the sets.
# 크래시 기록, 감시, 복구를 검사한다. 테스트마다 대상 소스를 직접 컴파일하고 호출 대상은 crash_env.h로 대체한다. 따라서 해당
# 소스는 목록에서 뺀다.
function(kw_diag_part_test area leave_out)
  kw_add_host_test(${area} COMPONENTS kernel work arch arch_kernel arch_common soc crc err fmt mline shell diag ${ARGN})
  get_property(kw_sets GLOBAL PROPERTY KW_SETS)
  foreach(kw_set ${kw_sets})
    if(kw_set MATCHES "^host_${area}_c[0-9]")
      get_target_property(kw_files ${kw_set}.normal SOURCES)
      list(FILTER kw_files EXCLUDE REGEX "/(${leave_out})[.]c$")
      set_property(TARGET ${kw_set}.normal PROPERTY SOURCES ${kw_files})
    endif()
  endforeach()
endfunction()
set_source_files_properties(crash_big.c PROPERTIES COMPILE_DEFINITIONS KW_CFG_CRASH_SIZE=512)
set(kw_crash_on CONFIG KW_CFG_IMAGE_INFO=1 KW_CFG_DIAG_SHELL=1 KW_CFG_CRASH_RECORD=1 KW_CFG_CRASH_SAVE=1 KW_CFG_STORAGE=1
    KW_CFG_BOOT=1)
kw_diag_part_test(crash kw_crash SOURCES test_crash.c crash_big.c DEFINES KW_DT_PART_CRASH_INDEX=9 ${kw_crash_on})
set(kw_recovery_on KW_CFG_IMAGE_INFO=1 KW_CFG_CRASH_RECORD=1 KW_CFG_RECOVERY=1 KW_CFG_BOOT=1 KW_CFG_SYS_WORKQ_STACK_SIZE=2304)
kw_diag_part_test(recovery kw_crash|kw_recovery SOURCES test_recovery.c crash_policy.c WITHOUT KW_CFG_SYS_WORKQ_STACK_SIZE
  CONFIG ${kw_recovery_on})
# Supervision with the model of the watchdog.
# 워치독 모델을 이용한 감시 기능 검사.
set(kw_wdt ${KW_ROOT}/tests/drivers/watchdog)
set(kw_models ${KW_ROOT}/tests/models)
set(kw_supervise COMPONENTS kernel work arch arch_kernel arch_common soc DTS full DT_OVERLAYS ${kw_wdt}/wdt.overlay.dts
    SOURCES test_sup.c ${kw_models}/xwdt_model.c ${kw_models}/clk_reg_model.c ${kw_models}/kw_regfile.c ${KW_TEST_POOL}
    WITHOUT KW_CFG_SYS_WORKQ_STACK_SIZE CONFIG ${kw_recovery_on} KW_CFG_SUPERVISE=1)
kw_add_host_test(supervise ${kw_supervise})

# Negative controls. A source with a defect in the place of the real one, by the name that the test includes.
# 음성 대조군으로 테스트에서 포함하는 파일 이름에 맞춰 실제 소스 대신 결함이 있는 소스를 쓴다.
function(kw_diag_defect name file good bad)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${KW_ROOT}/subsys/diag/${file})
  file(READ ${KW_ROOT}/subsys/diag/${file} text)
  string(REPLACE "${good}" "${bad}" defect "${text}")
  if(defect STREQUAL text)
    message(FATAL_ERROR "${name}: no text \"${good}\" in ${file}: adapt the planted defect")
  endif()
  string(REPLACE "\"diag.h\"" "\"${KW_ROOT}/subsys/diag/diag.h\"" defect "${defect}")
  file(CONFIGURE OUTPUT ${name}.c CONTENT "${defect}" @ONLY)
endfunction()
# Two cores that crash at once both write; the record says nothing of it, for each is whole.
# 동시에 크래시가 난 두 코어가 모두 기록한다. 각 기록이 온전하므로 기록만 봐서는 이 사실을 알 수 없다.
kw_diag_defect(crash_no_claim kw_crash.c "if (j < me || verdict[j] == OWNER) {" "if (0) {")
kw_diag_part_test(crash_control kw_crash VARIANTS c02 SOURCES test_crash.c crash_big.c DEFINES KW_DT_PART_CRASH_INDEX=9
  "KW_TEST_CRASH_SOURCE=\"${CMAKE_CURRENT_BINARY_DIR}/crash_no_claim.c\"" ${kw_crash_on} EXPECT FAIL)
# What was read back replaces the record of a crash that was sealed during the read.
# 읽는 도중 확정된 크래시 기록을 다시 읽은 내용으로 덮어쓴다.
kw_diag_defect(crash_load_blind kw_crash.c "        if (saving) {\n            memcpy(AREA" "        if (1) {\n            memcpy(AREA")
kw_diag_part_test(crash_load_control kw_crash VARIANTS c01 SOURCES test_crash.c crash_big.c DEFINES KW_DT_PART_CRASH_INDEX=9
  "KW_TEST_CRASH_SOURCE=\"${CMAKE_CURRENT_BINARY_DIR}/crash_load_blind.c\"" ${kw_crash_on} EXPECT FAIL)
# A run that ends without a record is not counted.
# 기록 없이 끝난 실행을 횟수에서 누락한다.
kw_diag_defect(crash_no_count kw_crash.c "            count_run();\n" "            (void)count_run;\n")
kw_diag_part_test(recovery_count_control kw_crash|kw_recovery VARIANTS c01 SOURCES test_recovery.c crash_policy.c
  WITHOUT KW_CFG_SYS_WORKQ_STACK_SIZE DEFINES "KW_TEST_CRASH_SOURCE=\"${CMAKE_CURRENT_BINARY_DIR}/crash_no_count.c\""
  CONFIG ${kw_recovery_on} EXPECT FAIL)
# A thread that holds a mutex is ended all the same.
# mutex를 보유한 스레드까지 종료한다.
kw_diag_defect(recovery_mutex kw_recovery.c " && !kw_thread_holds_mutex(info->thread)" "")
kw_diag_part_test(recovery_control kw_crash|kw_recovery VARIANTS c01 SOURCES test_recovery.c crash_policy.c
  WITHOUT KW_CFG_SYS_WORKQ_STACK_SIZE DEFINES "KW_TEST_RECOVERY_SOURCE=\"${CMAKE_CURRENT_BINARY_DIR}/recovery_mutex.c\""
  CONFIG ${kw_recovery_on} EXPECT FAIL)
# The watchdog is fed on although a client is late.
# 클라이언트가 늦어도 워치독을 계속 갱신한다.
kw_diag_defect(sup_feeds kw_sup.c "    if (sup.tripped)\n        return;\n" "")
kw_add_host_test(supervise_control VARIANTS c01 ${kw_supervise}
  DEFINES "KW_TEST_SUP_SOURCE=\"${CMAKE_CURRENT_BINARY_DIR}/sup_feeds.c\"" EXPECT FAIL)

# The log. log_bare: without the work queue, so nothing is output unless somebody asks for it, and with the smallest ring.
# log_keep: the source of the log is part of the test.
# 로그 테스트다. log_bare는 가장 작은 링을 쓰고 작업 큐가 없어 요청해야만 출력한다. log_keep은 로그 소스를 테스트에 포함한다.
kw_add_host_test(log SOURCES test_log.c ${KW_TEST_POOL} VARIANTS c01 c02 c04 c01t c04t c01-up c02-swlock c04-swlock
  COMPONENTS ${KW_TEST_COMPONENTS} CONFIG KW_CFG_LOG_LEVEL=4)
set(small COMPONENTS kernel arch arch_kernel arch_common soc crc mline diag
  WITHOUT KW_CFG_WORKQ KW_CFG_SYS_WORKQ_STACK_SIZE KW_CFG_MODULES KW_CFG_FS KW_CFG_SHELL KW_CFG_FW)
set(off KW_CFG_WORKQ=0 KW_CFG_MODULES=0 KW_CFG_FS=0 KW_CFG_SHELL=0 KW_CFG_FW=0)
kw_add_host_test(log_bare SOURCES test_log.c ${KW_TEST_POOL} VARIANTS c01 c04 ${small}
  CONFIG ${off} KW_CFG_LOG_LEVEL=4 KW_CFG_LOG_RING=128)
kw_add_host_test(log_keep SOURCES test_log_keep.c VARIANTS c01 ${small}
  CONFIG ${off} KW_CFG_LOG_LEVEL=4 KW_CFG_LOG_KEEP=1 KW_CFG_IMAGE_INFO=1 KW_CFG_LOG_RING=256)
get_target_property(kw_files host_log_keep_c01.normal SOURCES)
list(FILTER kw_files EXCLUDE REGEX "/kw_log[.]c$")
set_property(TARGET host_log_keep_c01.normal PROPERTY SOURCES ${kw_files})
# The log with the module loader, output by the work queue or by the threads that log, and on the model of a UART.
# 모듈 로더와 함께 로그를 검사한다. 작업 큐나 로그를 남기는 스레드가 출력하는 경우와 UART 모델을 쓰는 경우를 다룬다.
foreach(kw_sync 0 1)
  kw_add_host_test(log_module_${kw_sync} SOURCES test_log_module.c log_stop.c ${KW_TEST_POOL} VARIANTS c01 c02 c02-swlock
    COMPONENTS ${KW_TEST_COMPONENTS} CONFIG KW_CFG_LOG_LEVEL=3 KW_CFG_LOG_SYNC=${kw_sync} KW_CFG_SYS_HEAP=1)
  foreach(kw_variant c01 c02 c02_swlock)            # log_stop.c brings the source of the log
                                                    # log_stop.c가 로그 소스를 포함한다
    get_target_property(kw_files host_log_module_${kw_sync}_${kw_variant}.normal SOURCES)
    list(FILTER kw_files EXCLUDE REGEX "/kw_log[.]c$")
    set_property(TARGET host_log_module_${kw_sync}_${kw_variant}.normal PROPERTY SOURCES ${kw_files})
  endforeach()
endforeach()
kw_add_host_test(log_serial VARIANTS c01 c04
  SOURCES test_log_serial.c ${KW_TEST_POOL} ${KW_ROOT}/tests/models/xuart_model.c ${KW_ROOT}/tests/models/kw_regfile.c
  COMPONENTS ${KW_TEST_COMPONENTS} DTS full DT_OVERLAYS ${KW_ROOT}/tests/drivers/serial/serial.overlay.dts
  CONFIG KW_CFG_LOG_LEVEL=3 KW_CFG_LOG_RING=4096 KW_CFG_DIAG_SHELL=1 KW_CFG_IMAGE_INFO=1 KW_CFG_SERIAL_RX_RING=64 KW_CFG_SERIAL_TX_RING=16)
# The checked transfer. The same program is the device of tests/tools/test_xfer_host.py: real code at the other end of a pipe.
# 검증 기능이 있는 전송이다. 같은 프로그램이 tests/tools/test_xfer_host.py의 장치 역할도 한다. 파이프 반대편에서 실제 코드가
# 실행된다.
kw_add_host_test(xfer SOURCES test_xfer.c COMPONENTS kernel work arch arch_kernel arch_common soc crc fmt err mline shell diag
  WITHOUT KW_CFG_MODULES KW_CFG_FS CONFIG KW_CFG_SHELL=1 KW_CFG_XFER=1 KW_CFG_MODULES=0 KW_CFG_FS=0)
add_test(NAME xfer.link COMMAND ${KW_PYTHON} -B ${KW_ROOT}/tests/tools/test_xfer_host.py --program $<TARGET_FILE:t_xfer_c01>)
set_tests_properties(xfer.link PROPERTIES LABELS area-xfer RESOURCE_LOCK kw_host TIMEOUT 2400)
