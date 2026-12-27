# The eMMC subsystem with each host driver as machine code on scripts/kwemu: the loops that move the data, the handler, the
# stacks. The stub that starts it is that of ../kernel. emmc_<host>[_dma]_<cores>.
# scripts/kwemu에서 eMMC 서브시스템과 각 호스트 드라이버를 기계어로 실행해 데이터 이동 루프, 핸들러, 스택을 시험한다. ../kernel의
# 시동 스텁을 쓴다. 이름은 emmc_<host>[_dma]_<cores>다.
set(kinds)
if(KW_BOARD STREQUAL "emu_m0")
  set(kinds dw,1 dw,2 dw_dma,1 dw_dma,2 sdhci,1 sdhci,2 sdhci_dma,1 sdhci_dma,2)
elseif(KW_BOARD STREQUAL "emu_m3")
  set(kinds dw,1 dw_dma,2 sdhci,1 sdhci_dma,2)
endif()
foreach(kind ${kinds})
  string(REPLACE "," ";" kind ${kind})
  list(GET kind 0 host)
  list(GET kind 1 cores)
  set(name emmc_${host}_${cores})
  set(dma 0)
  if(host MATCHES "_dma$")
    set(dma 1)
  endif()
  string(REPLACE "_dma" "" host ${host})
  if(cores EQUAL 1)
    set(pin ${KW_PINS_ONE_CORE})
  else()
    set(pin KW_CFG_NUM_CORES=2)
  endif()
  kw_add_image(${name} COMPONENTS kernel work arch arch_kernel arch_common soc boot libc crc SOURCES app.c
               DT_OVERLAYS ${host}.overlay.dts
               CONFIG KW_CFG_PRIO_LEVELS=16 KW_CFG_CPU_HZ=6000000 KW_CFG_HANDLER_STACK_SIZE=1024
               PIN KW_CFG_EMMC=1 KW_CFG_MMC_DMA=${dma} ${pin})
  add_test(NAME emu.${name}
    COMMAND ${KW_PYTHON} -B ${KW_ROOT}/tests/emu/kernel/run_emmc.py ${CMAKE_BINARY_DIR}/tests/target/kernel/stub.elf
            $<TARGET_FILE:${name}.elf> --out ${CMAKE_CURRENT_BINARY_DIR}/models --cc ${CMAKE_C_COMPILER})
  set_tests_properties(emu.${name} PROPERTIES LABELS emu TIMEOUT 600 SKIP_RETURN_CODE 77)
endforeach()

# samples/emmc_fs: as it is built by default it writes nothing on a medium that it cannot mount; with the option it formats it.
# samples/emmc_fs는 기본 빌드에서 마운트할 수 없는 매체에 아무것도 쓰지 않고, 옵션을 켜면 포맷한다.
if(KW_BOARD STREQUAL "emu_m3")
  foreach(image emmc_fs_keep emmc_fs_format)
    set(source ${KW_ROOT}/samples/emmc_fs/main.c)
    if(image STREQUAL "emmc_fs_format")
      set(source fs_format.c)
    endif()
    kw_add_image(${image} COMPONENTS kernel work arch arch_kernel arch_common soc board boot libc crc storage fs littlefs
                 SOURCES ${source} DT_OVERLAYS dw.overlay.dts fs.overlay.dts ${KW_ROOT}/soc/emu_m0/console.overlay.dts
                 CONFIG KW_CFG_CPU_HZ=6000000 KW_CFG_FS=1 KW_CFG_STORAGE=1 KW_CFG_FS_CACHE=512
                 PIN KW_CFG_EMMC=1 KW_CFG_MMC_DMA=0 ${KW_PINS_ONE_CORE})
  endforeach()
  add_test(NAME emu.emmc_fs
    COMMAND ${KW_PYTHON} -B ${KW_ROOT}/tests/emu/kernel/run_emmc_fs.py ${CMAKE_BINARY_DIR}/tests/target/kernel/stub.elf
            $<TARGET_FILE:emmc_fs_keep.elf> $<TARGET_FILE:emmc_fs_format.elf> --out ${CMAKE_CURRENT_BINARY_DIR}/models_fs)
  set_tests_properties(emu.emmc_fs PROPERTIES LABELS emu TIMEOUT 600 SKIP_RETURN_CODE 77)
endif()
