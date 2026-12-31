# Host tests: the unchanged C files of the ROM run on this computer against models of the devices. KW_HOST_TEST sends every
# register access to host_rd() / host_wr() and every RAM address to host_ram() of the harness (include/kw/reg.h,
# harness/bus.c). Begin reading with harness/harness.h.
# 호스트 테스트에서는 ROM의 C 파일을 그대로 이 컴퓨터에서 장치 모델과 함께 실행한다. KW_HOST_TEST는 모든 레지스터 접근을 하네스의
# host_rd() / host_wr()로, 모든 RAM 주소를 host_ram()으로 보낸다(include/kw/reg.h, harness/bus.c). harness/harness.h부터 읽으면
# 된다.
#
# kw_host_rom(<name> <board> [SOC <soc>] [ENV] [OVERLAYS <file>...] [DEFINES <macro>...]) makes the object library <name>: the
# C files of the ROM of that board. SOC replaces the SoC of the board. The overlays, from harness/dts/, change its devicetree.
# ENV puts harness/env/ in front of the include path: the hooks of SoC and board are then settings of the tests. What links the
# library gets include path and macros from it.
# kw_host_rom(<name> <board> [SOC <soc>] [ENV] [OVERLAYS <file>...] [DEFINES <macro>...])은 해당 보드 ROM의 C 파일로 객체
# 라이브러리 <name>을 만든다. SOC는 보드의 SoC를 대체한다. harness/dts/ 아래의 오버레이가 devicetree를 변경한다. ENV를 쓰면
# harness/env/가 포함 경로 맨 앞에 오므로 테스트에서 SoC와 보드의 훅을 설정할 수 있다. 라이브러리를 링크하는 쪽은 포함 경로와
# 매크로도 함께 받는다.
#
# kw_host_tests(<name> <library> <test>...) makes the program host_<name>: harness, models and all tests, compiled for
# that ROM; and one ctest "host.<name>.<test>" for each test that means something for it. check-inventory.tsv says how many cases
# such a test had when it was listed; the program gets this number and fails when it runs fewer.
# kw_host_tests(<name> <library> <test>...)는 하네스, 모델과 모든 테스트를 해당 ROM용으로 컴파일해 프로그램 host_<name>을 만들고
# 그 ROM에 의미 있는 테스트마다 ctest "host.<name>.<test>"를 하나씩 만든다. check-inventory.tsv에는 처음 등록했을 때의 테스트별
# 사례 수가 있다. 프로그램은 이 수를 받아 실행한 사례가 적으면 실패한다.
option(KW_HOST_SANITIZE "Host tests: address and undefined-behaviour sanitizers" ON)
set(sanitize "")
if(KW_HOST_SANITIZE)
    set(sanitize -fsanitize=address,undefined -fno-sanitize-recover=all)
endif()

function(kw_host_rom name board)
    cmake_parse_arguments(PARSE_ARGV 2 X "ENV" "SOC" "OVERLAYS;DEFINES")
    kw_chain(ROM "${board}" ${X_SOC})
    set(gen "${CMAKE_CURRENT_BINARY_DIR}/gen_${name}")
    list(TRANSFORM X_OVERLAYS PREPEND "${CMAKE_CURRENT_SOURCE_DIR}/harness/dts/")
    kw_dts(ROM "${gen}" OVERLAYS ${X_OVERLAYS})
    kw_sources(sources ROM)
    set(env "")
    if(X_ENV)
        set(env "${CMAKE_CURRENT_SOURCE_DIR}/harness/env")
    endif()
    add_library(${name} OBJECT ${sources})
    set_target_properties(${name} PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
    target_include_directories(${name} PUBLIC ${env} "${gen}" ${ROM_INCLUDES})
    target_compile_definitions(${name} PUBLIC KW_HOST_TEST ${X_DEFINES})
    target_compile_options(${name} PUBLIC -g -O1 -fno-common ${KW_WARNINGS} ${sanitize})
    target_link_options(${name} PUBLIC ${sanitize})
endfunction()

# CRC and delay do not touch a register, so the harness must let their time go by: it wraps them (bus.c).
# CRC와 지연은 레지스터에 접근하지 않아 하네스가 두 함수를 감싸서 시간이 흐르게 한다(bus.c).
set_source_files_properties("${PROJECT_SOURCE_DIR}/lib/utils/kw_crc.c" PROPERTIES
    COMPILE_DEFINITIONS "kw_crc32=real_kw_crc32")
set_source_files_properties("${PROJECT_SOURCE_DIR}/lib/utils/kw_delay.c" PROPERTIES
    COMPILE_DEFINITIONS "kw_delay_ms=real_kw_delay_ms")

set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS check-inventory.tsv)
function(kw_host_tests name library)
    get_target_property(sources ${library} SOURCES)
    set(host sdhci)
    if("${PROJECT_SOURCE_DIR}/drivers/mmc/dw_mshc.c" IN_LIST sources)
        set(host dw)
    endif()
    add_executable(host_${name} harness/main.c harness/bus.c harness/mkimg.c harness/reference.c
        models/model_emmc.c models/model_${host}.c models/model_nor.c models/model_uart.c models/model_wdt.c
        subsys/test_vectors.c subsys/test_select.c subsys/test_image.c subsys/test_flow.c subsys/test_stream.c
        subsys/test_hook.c subsys/test_guard.c drivers/test_emmc.c drivers/test_nor.c drivers/test_wdt.c drivers/test_device.c)
    target_include_directories(host_${name} PRIVATE harness)
    set_target_properties(host_${name} PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
    target_link_libraries(host_${name} PRIVATE ${library})
    foreach(test IN LISTS ARGN)
        file(STRINGS check-inventory.tsv least REGEX "^host\thost\\.${name}\\.${test}\t")
        string(REGEX REPLACE "^.*\t([0-9]+) cases, .*$" "\\1" least "${least}")       # empty: not in the list
            # 비어 있으면 목록에 없다
        add_test(NAME host.${name}.${test} COMMAND host_${name} ${test} ${least})
        set_tests_properties(host.${name}.${test} PROPERTIES TIMEOUT 3000)      # wall clock; main.c limits CPU time
            # 실제 경과 시간이다. CPU 시간은 main.c가 제한한다.
    endforeach()
endfunction()

# The reference board with both kinds of eMMC layout, then the other host: every test that is not about hooks.
# 두 eMMC 배치를 적용한 참조 보드에 이어 다른 호스트도 시험한다. 훅과 무관한 모든 테스트가 대상이다.
kw_host_rom(rom_dw ref_m0 ENV)                  # DW MSHC, slots in the boot areas, then NOR, stream
                                                # DW MSHC와 부팅 영역의 slot을 사용하고 NOR, 스트림 순으로 이어진다
kw_host_rom(rom_dw_user ref_m0 ENV OVERLAYS user.overlay)       # the same with the slots in the user area
                                                                # 같은 구성이지만 slot은 사용자 영역에 있다
kw_host_rom(rom_sdhci ref_m0_h ENV)             # DWC_mshc
                                                # DWC_mshc 호스트
kw_host_rom(rom_sdhci_user ref_m0_h ENV OVERLAYS user.overlay)
kw_host_tests(dw rom_dw T1 T2 T3 T4 T5 T6 T7 T8 T9 T10 T12 T13 T14 T15)
kw_host_tests(dw_user rom_dw_user T4 T6 T8 T10 T12 T13)
kw_host_tests(sdhci rom_sdhci T2 T4 T6 T10 T12 T14 T15)
kw_host_tests(sdhci_user rom_sdhci_user T4 T6 T12)

# Derivatives: a chip with other addresses and less RAM on a board without eMMC; a silicon revision with an erratum.
# 파생 구성으로 eMMC 없는 보드에 주소가 다르고 RAM이 적은 칩을 쓰는 경우와 정오표가 있는 실리콘 리비전을 검사한다.
kw_host_rom(rom_derived ref_m0_s_n ENV)
kw_host_rom(rom_rev ref_m0_r2 ENV)
kw_host_tests(derived rom_derived T2 T3 T4 T5 T7 T8 T9 T12 T13 T14 T15)
kw_host_tests(rev rom_rev T6)

kw_host_rom(rom_clock ref_m0 SOC kwref_arm_t ENV)       # the same as "dw" at another reset clock
                                                        # 리셋 클럭만 다른 "dw" 구성
kw_host_tests(clock rom_clock T4 T7)

# Other numbers for every device: the drivers take them from the devicetree and hold none themselves.
# 모든 장치에 다른 수치를 쓴다. 드라이버는 devicetree에서 값을 가져오며 자체 값은 두지 않는다.
kw_host_rom(rom_moved ref_m0 ENV OVERLAYS moved.overlay)
kw_host_rom(rom_moved_sdhci ref_m0_h ENV OVERLAYS moved_sdhci.overlay)
kw_host_tests(moved rom_moved T4 T8 T14 T15)
kw_host_tests(moved_sdhci rom_moved_sdhci T4 T14 T15)

# ROMs with something added or left out.
# 일부 기능을 넣거나 뺀 ROM이다.
kw_host_rom(rom_plain ref_m0)                   # no ENV: exactly what the SoC and the board say, all hooks at default
                                                # ENV 없이 SoC와 보드 설정을 그대로 쓰며 모든 훅은 기본값이다
kw_host_rom(rom_lean ref_m0 ENV OVERLAYS lean.overlay)  # eMMC only
                                                        # eMMC만 사용
kw_host_rom(rom_hooks ref_m0 ENV OVERLAYS large_ram.overlay DEFINES KW_TEST_CHECK_HOOKS)        # signature check, floor
    # 서명 검사와 버전 하한
kw_host_tests(plain rom_plain T1 T4 T6 T7)
kw_host_tests(lean rom_lean T3 T4 T6 T12 T14 T15)
kw_host_tests(hooks rom_hooks T3 T9 T11)

# The guards of the storage code, each one taken out in turn: tools/test_guard_mutants.py. A file for each of host_dw and
# host_dw_user tells it how the program is built.
# tools/test_guard_mutants.py가 저장 장치 코드의 보호 검사를 하나씩 번갈아 제거한다. host_dw와 host_dw_user 각각의 파일에서
# 프로그램 빌드 방법을 읽는다.
set(sysroot "")
if(CMAKE_OSX_SYSROOT)
    set(sysroot "compile=-isysroot\ncompile=${CMAKE_OSX_SYSROOT}\nlink=-isysroot\nlink=${CMAKE_OSX_SYSROOT}\n")
endif()
foreach(name dw dw_user)
    file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/guard_mutants_${name}.txt" CONTENT "cc=${CMAKE_C_COMPILER}
${sysroot}compile=-std=c11
compile=-I${PROJECT_SOURCE_DIR}/subsys/boot
compile=$<JOIN:$<TARGET_PROPERTY:rom_${name},INTERFACE_COMPILE_OPTIONS>,
compile=>
compile=-D$<JOIN:$<TARGET_PROPERTY:rom_${name},INTERFACE_COMPILE_DEFINITIONS>,
compile=-D>
compile=-I$<JOIN:$<TARGET_PROPERTY:rom_${name},INTERFACE_INCLUDE_DIRECTORIES>,
compile=-I>
link=$<JOIN:$<TARGET_PROPERTY:rom_${name},INTERFACE_LINK_OPTIONS>,
link=>
object=$<JOIN:$<TARGET_OBJECTS:rom_${name}>,
object=>
object=$<JOIN:$<TARGET_OBJECTS:host_${name}>,
object=>
")
endforeach()
add_test(NAME tools.guard_mutants COMMAND ${KW_PYTHON} "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_guard_mutants.py"
    "${CMAKE_CURRENT_BINARY_DIR}/guard_mutants_dw.txt" "${CMAKE_CURRENT_BINARY_DIR}/guard_mutants_dw_user.txt")
set_tests_properties(tools.guard_mutants PROPERTIES TIMEOUT 3000)
