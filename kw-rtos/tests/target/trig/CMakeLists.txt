# Triggers (kw/kw_trig.h) as machine code: on one core, and on the boards with several on two. The stub in front of the image
# and the runner are those of ../kernel.
# 트리거(kw/kw_trig.h)를 단일 코어에서 기계어로 실행하고 멀티코어 보드에서는 코어 두 개로도 실행한다. 이미지 앞의 스텁과 실행기는
# ../kernel의 것을 쓴다.
get_property(stub GLOBAL PROPERTY KW_EMU_STUB)
set(trig_hz 150000000)
set(trig_cpu KW_CFG_CPU_HZ=${trig_hz})

# trig_image(<name> <source> <number of cores> [<option>=<value>...])
# trig_image(<이름> <소스> <코어 수> [<옵션>=<값>...])
function(trig_image name source cores)
  if(cores EQUAL 1)                                  # an image for one core without a device has no lines: the overlay gives some
                                                     # 장치 없는 단일 코어 이미지에는 라인이 없어 오버레이로 추가한다
    set(more PIN ${KW_PINS_ONE_CORE} DT_OVERLAYS ${KW_ROOT}/tests/target/kernel/lines.overlay.dts)
  else()
    set(more PIN KW_CFG_NUM_CORES=${cores})
  endif()
  kw_add_image(${name} COMPONENTS kernel work trig arch arch_kernel arch_common soc boot libc crc SOURCES ${source}
    CONFIG KW_CFG_TRIG=1 KW_CFG_DRIVER_MODEL=0 KW_CFG_PRIO_LEVELS=16 ${trig_cpu} KW_CFG_HANDLER_STACK_SIZE=512 ${ARGN} ${more})
endfunction()

set(cores 1)
if(KW_BOARD MATCHES "^emu_m[03]$")
  list(APPEND cores 2)
endif()
foreach(n ${cores})
  trig_image(trig_list_${n} main.c ${n})
  add_test(NAME emu.trig_list_${n}
    COMMAND ${KW_PYTHON} -B ${KW_ROOT}/tests/emu/kernel/run_checks.py ${stub} $<TARGET_FILE:trig_list_${n}.elf>
            expect=failed_at:0,frames:200,steps:600,sem_runs:200,bits_runs:200,work_runs:200,reports:0)
  set_tests_properties(emu.trig_list_${n} PROPERTIES LABELS emu TIMEOUT 600)
  if(n EQUAL 1)
    trig_image(trig_jobs_1 jobs.c 1)
  else()
    trig_image(trig_jobs_${n} jobs.c ${n} KW_CFG_TRIG_HORIZON=65535)       # the largest value has to compile, too
        # 최댓값에서도 컴파일돼야 한다
  endif()
  add_test(NAME emu.trig_jobs_${n}
    COMMAND ${KW_PYTHON} -B ${KW_ROOT}/tests/emu/kernel/run_checks.py ${stub} $<TARGET_FILE:trig_jobs_${n}.elf>
            expect=failed_at:0,frames:300,first_runs:300,each_runs:300,third_runs:100,once_runs:150,sem_runs:150,late:300,removed:300,reports:0)
  set_tests_properties(emu.trig_jobs_${n} PROPERTIES LABELS emu TIMEOUT 600)
endforeach()

# ---- the soft stage, through the driver core
# soft_image(<name> <source> <number of cores> [<overlay>...] [CONFIG <option>=<value>...])
# 드라이버 코어를 거치는 소프트 단계용 soft_image(<이름> <소스> <코어 수> [<오버레이>...] [CONFIG <옵션>=<값>...])
function(soft_image name source cores)
  cmake_parse_arguments(PARSE_ARGV 3 A "" "" "CONFIG")
  if(cores EQUAL 1)
    set(pin ${KW_PINS_ONE_CORE})
  else()
    set(pin KW_CFG_NUM_CORES=${cores})
  endif()
  kw_add_image(${name} COMPONENTS kernel work trig arch arch_kernel arch_common soc boot libc crc SOURCES ${source}
    CONFIG KW_CFG_TRIG=1 KW_CFG_TRIG_SOFT=1 KW_CFG_PRIO_LEVELS=16 ${trig_cpu} KW_CFG_HANDLER_STACK_SIZE=1024 ${A_CONFIG}
    PIN ${pin} DT_OVERLAYS ${A_UNPARSED_ARGUMENTS})
endfunction()

set(least)
if(KW_BOARD STREQUAL "emu_m3_s")            # three bits of priority, and nobody uses the inter-processor interrupt
                                            # 우선순위는 3비트이고 프로세서 간 인터럽트는 쓰지 않는다
  set(least least.overlay.dts)
endif()
set(soft_steps 60000000)
set(expect failed_at:0,order_frames:100,sem_runs:100,nested:90,drops:90,lates:30,sets:60,overruns:90,wait_runs:100)
if(KW_BOARD MATCHES "^emu_m3")              # with a cycle counter
                                            # 사이클 카운터 포함
  # Three ticks per frame plus setup. In lockstep every core advances together.
  # 프레임당 최대 세 틱과 초기화 시간을 합산한다. 동기 실행에서 모든 코어가 함께 전진한다.
  math(EXPR soft_steps "(200 * 3 + 32) * (${trig_hz} / 1000)")
  string(APPEND expect ,tick_frames:200,ticks_held:+)
endif()
set(gaps 3000 4000 7000)                    # steps of all cores of the chip; below, two slow cores rarely start one entry of a frame in time
                                            # 칩의 모든 코어를 합한 스텝 수다. 이보다 적으면 느린 코어 두 개가 프레임 항목 하나도
                                            # 제때 시작하기 어렵다
if(KW_BOARD MATCHES "_s$")                  # a chip with one core
                                            # 코어가 하나인 칩
  set(gaps 1200 1800 2500)
elseif(KW_BOARD STREQUAL "emu_m3_c16")      # 16 cores share the steps, not two: from eight times as many up to what lets
                                            # 1500 frames fit into the 60 million steps of a run
                                            # 두 코어가 아니라 16개 코어가 스텝을 나누므로 8배부터 쓴다. 상한은 1500프레임이
                                            # 한 번의 실행 한도인 6000만 스텝에 들어가는 값이다
  set(gaps 24000 28000 36000)
endif()
foreach(n ${cores})
  soft_image(trig_soft_${n} soft.c ${n} trig.overlay.dts ${least})
  add_test(NAME emu.trig_soft_${n}
    COMMAND ${KW_PYTHON} -B ${KW_ROOT}/tests/emu/kernel/run_checks.py ${stub} $<TARGET_FILE:trig_soft_${n}.elf>
            steps=${soft_steps} expect=${expect})
  soft_image(trig_soft_any_${n} soft_any.c ${n} trig.overlay.dts ${least})
  foreach(gap ${gaps})
    add_test(NAME emu.trig_soft_any_${n}_${gap}
      COMMAND ${KW_PYTHON} -B ${KW_ROOT}/tests/emu/kernel/run_checks.py ${stub} $<TARGET_FILE:trig_soft_any_${n}.elf>
              schedule=random line=${gap} expect=failed_at:0,frames:1500,overruns:+,runs:+,late_runs:+,drops:+,sets:+,partly:+)
    set_tests_properties(emu.trig_soft_any_${n}_${gap} PROPERTIES LABELS emu TIMEOUT 600)
  endforeach()
  set_tests_properties(emu.trig_soft_${n} PROPERTIES LABELS emu TIMEOUT 600)
endforeach()

# ---- time
# On the chips with one core: the lock is nothing but masked interrupts there, and what is measured is the trigger. The
# paths of ../paths have it on several cores. Neither image has the checks and counters that change the code.
# 단일 코어 칩에서 시간을 잰다. 여기서는 인터럽트를 마스킹하기만 하면 잠기므로 트리거 자체를 측정한다. 여러 코어에서의 측정은
# ../paths에 있다. 두 이미지 모두 코드를 바꾸는 검사와 카운터를 뺐다.
if(KW_BOARD MATCHES "^emu_.*_s$")
  soft_image(trig_cost cost.c 1 trig.overlay.dts ${least} CONFIG KW_CFG_ARM_SYSTICK=0)
  soft_image(trig_rate rate.c 1 trig.overlay.dts ${least} CONFIG KW_CFG_TRIG_STATS=1)
  set(run ${KW_PYTHON} -B ${KW_ROOT}/tests/emu/run_trig.py)
  add_test(NAME emu.trig_cost COMMAND ${run} cost ${stub} $<TARGET_FILE:trig_cost.elf>)
  add_test(NAME emu.trig_rate COMMAND ${run} rate ${stub} $<TARGET_FILE:trig_rate.elf>)
  add_test(NAME emu.trig_rate_jitter COMMAND ${run} rate ${stub} $<TARGET_FILE:trig_rate.elf> --jitter 3000 --seed 2)
  set_tests_properties(emu.trig_cost emu.trig_rate emu.trig_rate_jitter PROPERTIES LABELS emu TIMEOUT 600)
endif()

# ---- a frame at any instruction between two soft entries: needs a cycle counter for the deadline
# 두 소프트 항목 사이의 임의 명령에서 프레임을 시작한다. 기한 확인에 사이클 카운터가 필요하다
if(KW_BOARD MATCHES "^emu_m3.*_s$")
  soft_image(trig_torn torn.c 1 trig.overlay.dts ${least})
  add_test(NAME emu.trig_torn COMMAND ${KW_PYTHON} -B ${KW_ROOT}/tests/emu/run_torn.py ${stub} $<TARGET_FILE:trig_torn.elf>)
  set_tests_properties(emu.trig_torn PROPERTIES LABELS emu TIMEOUT 600)
endif()

# ---- modules
# A component, because the export step has to find the header.
# 모듈의 내보내기 단계에서 헤더를 찾아야 하므로 구성 요소로 만든다.
kw_component(trigmod_app SOURCES trigmod.c INCLUDES ${CMAKE_CURRENT_SOURCE_DIR})
foreach(n ${cores})
  if(n EQUAL 1)
    set(pin ${KW_PINS_ONE_CORE})
  else()
    set(pin KW_CFG_NUM_CORES=${n})
  endif()
  kw_add_image(trigmod_${n} COMPONENTS kernel work trig arch arch_kernel arch_common soc boot libc libgcc crc module trigmod_app
    CONFIG KW_CFG_TRIG=1 KW_CFG_TRIG_SOFT=1 KW_CFG_MODULES=1 KW_CFG_PRIO_LEVELS=16 ${trig_cpu} KW_CFG_HANDLER_STACK_SIZE=1024
    PIN ${pin} DT_OVERLAYS trig.overlay.dts ${least} EXPORTS ALL)
endforeach()
# The module files are built once, for the firmware with one core, and loaded by both.
# 모듈 파일은 단일 코어 펌웨어용으로 한 번 빌드하고 두 펌웨어가 모두 로드한다.
foreach(name scene left)
  kw_add_module(trigmod_${name} FIRMWARE trigmod_1 SOURCES mod_${name}.c INCLUDES ${CMAKE_CURRENT_SOURCE_DIR})
  set_property(GLOBAL APPEND PROPERTY KW_EMU_TARGETS trigmod_${name})
endforeach()
foreach(n ${cores})
  add_test(NAME emu.trigmod_${n}
    COMMAND ${KW_PYTHON} -B ${KW_ROOT}/tests/emu/run_trigmod.py ${stub} $<TARGET_FILE:trigmod_${n}.elf> ${CMAKE_CURRENT_BINARY_DIR})
  set_tests_properties(emu.trigmod_${n} PROPERTIES LABELS emu TIMEOUT 600)
endforeach()
