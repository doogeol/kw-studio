# Applications (kw/app.h) on the first UART of the machine: the same sources in the firmware and as program
# files, and what the print functions cost. Runner: tests/emu/qemu/native_apps.py.
# 장비의 첫 UART에서 애플리케이션(kw/app.h)을 실행한다. 같은 소스를 펌웨어와 프로그램 파일로 쓰고 출력 함수 비용도 측정한다.
# 실행기는 tests/emu/qemu/native_apps.py다.
set(parts ${components} fmt err print)
set(console PIN ${KW_PINS_ONE_CORE})
if(MPS2)
  list(PREPEND console DT_OVERLAYS native/console.overlay.dts)
endif()
set(hello ${KW_ROOT}/samples/native/hello.c)

kw_add_image(native_builtin COMPONENTS ${parts} SOURCES native/builtin.c ${hello} native/quitter.c ${console}
  CONFIG ${small} KW_CFG_HANDLER_STACK_SIZE=1024 KW_CFG_CPU_HZ=${clock_hz})
if(MPS2)                                                # the rest loads modules, or counts with a timer of the CMSDK
                                                        # 나머지는 모듈을 로드하거나 CMSDK 타이머로 카운트한다.
  kw_add_image(native_loader COMPONENTS ${parts} module fs littlefs libgcc SOURCES native/loader.c ${console}
    CONFIG KW_CFG_MODULES=1 KW_CFG_FS=1 KW_CFG_CPU_HZ=25000000 KW_CFG_TIME_SLICE_TICKS=1
    EXPORTS kernel ipc libc device serial text module fs)
  if(machine STREQUAL "mps2-an500")
    set(psram 0x60000000u)                                # Arm DAI 0500, memory map; as in tests/emu/qemu/run_qemu.py
                                                          # tests/emu/qemu/run_qemu.py와 같은 Arm DAI 0500의 메모리 맵
  else()
    set(psram 0x21000000u)                                # Arm DAI 0385D, table 3-1
                                                          # Arm DAI 0385D의 표 3-1
  endif()
  set_source_files_properties(native/loader.c PROPERTIES COMPILE_DEFINITIONS PSRAM=${psram})
  kw_add_image(native_cost COMPONENTS ${parts} SOURCES native/cost.c PIN ${KW_PINS_ONE_CORE}
    DT_OVERLAYS native/console.overlay.dts native/timer0.overlay.dts CONFIG KW_CFG_CPU_HZ=25000000 KW_CFG_HANDLER_STACK_SIZE=1024)
  kw_add_module(native_hello   FIRMWARE native_loader SOURCES ${hello})
  kw_add_module(native_quitter FIRMWARE native_loader SOURCES native/quitter.c)
  kw_add_module(native_holder  FIRMWARE native_loader SOURCES native/holder.c)
  kw_add_module(native_talker  FIRMWARE native_loader SOURCES native/talker.c)
  kw_add_module(native_crasher FIRMWARE native_loader SOURCES native/crasher.c)
  set(modules)
  foreach(name hello quitter holder talker crasher)
    list(APPEND modules $<TARGET_PROPERTY:native_${name},KW_MODULE_FILE>)
  endforeach()
endif()

# The options of a program file, for the sources that the test compiles itself.
# 테스트가 직접 컴파일하는 소스에 적용할 프로그램 파일의 옵션
set(kinds builtin)
set(program)
if(MPS2)
  set(flags ${CMAKE_CURRENT_BINARY_DIR}/native_hello.flags)
  set(options "$<TARGET_PROPERTY:native_hello.obj,COMPILE_OPTIONS>")
  set(folders "$<TARGET_PROPERTY:native_hello.obj,INCLUDE_DIRECTORIES>")
  file(GENERATE OUTPUT ${flags} CONTENT "$<JOIN:${options},\n>\n-I$<JOIN:${folders},\n-I>\n")
  set(kinds names builtin loader cost)
  set(program --modules ${modules})
else()
  set(flags none)
endif()

# names: no POSIX name in images, export table, SDK and program files. Needs no QEMU.
# names는 이미지, 내보내기 표, SDK, 프로그램 파일에 POSIX 이름이 없는지 검사한다. QEMU는 필요 없다.
foreach(kind ${kinds})
  set(more --kind ${kind})
  if(NOT kind STREQUAL "names")
    list(APPEND more --machine ${machine})
    if(NOT KW_QEMU_ARM)
      continue()
    endif()
  endif()
  add_test(NAME qemu.native_${kind}
    COMMAND ${KW_PYTHON} -B ${KW_ROOT}/tests/emu/qemu/native_apps.py ${more} --images ${CMAKE_BINARY_DIR}/images
            --cc ${CMAKE_C_COMPILER} --cpu ${KW_CPU} --flags ${flags} ${program})
  set_tests_properties(qemu.native_${kind} PROPERTIES LABELS qemu TIMEOUT 1200 SKIP_RETURN_CODE 77 RESOURCE_LOCK kw_qemu)
endforeach()
set_property(GLOBAL APPEND PROPERTY KW_QEMU_IMAGES native_builtin)
if(MPS2)
  set_property(GLOBAL APPEND PROPERTY KW_QEMU_IMAGES native_loader native_cost native_hello native_quitter native_holder native_talker native_crasher)
endif()
