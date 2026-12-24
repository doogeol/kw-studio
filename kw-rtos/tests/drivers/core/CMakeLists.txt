# The driver core and a synthetic driver on the simulated bus, with a stand-in for the kernel: one host thread, virtual
# time. The overlay describes the devices; test_drv_core.c holds the small drivers and arrives through their bindings.
set(models ${KW_ROOT}/tests/models)
set(args VARIANTS c01
  SOURCES     ${KW_TEST_STUB_KERNEL} ${models}/regtest_model.c ${models}/busmaster_model.c ${models}/kw_regfile.c
  COMPONENTS  arch soc
  DTS         full
  DT_OVERLAYS ${CMAKE_CURRENT_SOURCE_DIR}/drvtest.overlay.dts
  DT_MODULES  rtmod rtbad rtline
  CONFIG      KW_CFG_DRIVER_MODULES=1 KW_CFG_DRIVER_DEBUG=1)
kw_add_host_test(drivers_core ${args})
kw_add_host_test(drivers_core_line32 ${args} KW_CFG_DMA_CACHE_LINE=32)      # the alignment rule of a data cache

# A board without devices, with and without loadable drivers.
set(empty VARIANTS c01 SOURCES test_empty.c ${KW_TEST_STUB_KERNEL} COMPONENTS arch soc DTS none)
kw_add_host_test(drivers_empty ${empty} CONFIG KW_CFG_DRIVER_MODULES=1)
kw_add_host_test(drivers_empty_builtin ${empty} CONFIG KW_CFG_DRIVER_MODULES=0)

# What modules hold and leave behind, with drivers in modules and without. The test brings the cores of the classes that
# keep callbacks (their real ones, or the stand-ins, are taken out of the object set), and "modules" of its own.
set(holds VARIANTS c01 SOURCES ${KW_TEST_STUB_KERNEL} COMPONENTS arch soc DTS full)
set(dts ${CMAKE_CURRENT_SOURCE_DIR}/holds.overlay.dts)
kw_add_host_test(drivers_holds ${holds} DT_OVERLAYS ${dts} ${CMAKE_CURRENT_SOURCE_DIR}/holds_mod.overlay.dts DT_MODULES hotmod
                 CONFIG KW_CFG_DRIVER_MODULES=1 KW_CFG_I2C_TARGET=1)
kw_add_host_test(drivers_holds_builtin ${holds} DT_OVERLAYS ${dts} CONFIG KW_CFG_DRIVER_MODULES=0 KW_CFG_I2C_TARGET=1)
kw_add_host_test(drivers_holds_control ${holds} DT_OVERLAYS ${dts} CONFIG KW_CFG_DRIVER_MODULES=0 KW_CFG_I2C_TARGET=1 EXPECT FAIL)     # see below
foreach(area drivers_holds drivers_holds_builtin drivers_holds_control)
  get_target_property(files host_${area}_c01.normal SOURCES)
  list(FILTER files EXCLUDE REGEX "/drivers/(timer|serial|i2c|dma)/[^/]*$")
  set_property(TARGET host_${area}_c01.normal PROPERTY SOURCES ${files})
endforeach()

# The driver core used by several host threads at once. The test brings the kernel calls itself.
set(core ${KW_ROOT}/drivers/core/kw_device.c)
set(race VARIANTS c02
  SOURCES     test_drv_race.c ${models}/regtest_model.c ${models}/kw_regfile.c
  COMPONENTS  arch soc
  DTS         full
  DT_OVERLAYS ${CMAKE_CURRENT_SOURCE_DIR}/drvtest.overlay.dts ${CMAKE_CURRENT_SOURCE_DIR}/race.overlay.dts
  DT_MODULES  rtmod rtbad rtline
  CONFIG      KW_CFG_DRIVER_MODULES=1)
kw_add_host_test(drivers_race ${race})
# Its negative control: the loser of core_enter() stores the flag, too. The store can overtake the holder's, which clears
# the flag without the lock, and the core stays busy for ever.
kw_add_host_test(drivers_race_control ${race} EXPECT FAIL)

# A copy of a source of the tree with a planted defect: <name>_<out>.c in the build directory. `good`: the text that `bad`
# replaces.
function(kw_plant_defect out source good bad)
  file(READ ${source} text)
  string(REPLACE "${good}" "${bad}" defect "${text}")
  if(defect STREQUAL text)
    message(FATAL_ERROR "no text \"${good}\" in ${source}: adapt the planted defect")
  endif()
  get_filename_component(name ${source} NAME_WE)
  file(CONFIGURE OUTPUT ${name}_${out}.c CONTENT "${defect}" @ONLY)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${source})
  set(${out} ${CMAKE_CURRENT_BINARY_DIR}/${name}_${out}.c PARENT_SCOPE)
endfunction()
# In a set of objects a source gives way to such a copy, or to nothing: the test compiles it itself.
function(kw_replace_source set source)
  get_target_property(names ${set}.normal SOURCES)
  set(files)
  foreach(name ${names})
    get_filename_component(name ${name} ABSOLUTE)       # the bindings of this directory say ../tests/drivers/core/...
    list(APPEND files ${name})
  endforeach()
  if(NOT source IN_LIST files)
    message(FATAL_ERROR "${set}: no source ${source}")
  endif()
  list(REMOVE_ITEM files ${source})
  set_property(TARGET ${set}.normal PROPERTY SOURCES ${files} ${ARGN})
  get_filename_component(dir ${source} DIRECTORY)
  target_include_directories(${set}.normal PRIVATE ${dir})                    # the headers beside it
endfunction()
kw_plant_defect(two_owners ${core} "    if (!busy)  " "    if (1)      ")
kw_replace_source(host_drivers_race_control_c02 ${core} ${two_owners})
# The negative control of drivers_holds: the core takes the return address of the call for the module, not what it is told.
kw_plant_defect(by_return ${core} "kw_mod_base(self)" "kw_mod_base(self != NULL ? __builtin_return_address(0) : NULL)")
kw_replace_source(host_drivers_holds_control_c01 ${core} ${by_return})

# The driver core and drivers on the real kernel. The test compiles kw_drv_wait.c itself, to hold a handler inside it.
set(kernel
  SOURCES     test_drv_kernel.c ${KW_TEST_POOL} ${models}/regtest_model.c ${models}/kw_regfile.c
  COMPONENTS  kernel work arch arch_kernel arch_common soc
  DTS         full
  DT_OVERLAYS ${CMAKE_CURRENT_SOURCE_DIR}/drvtest.overlay.dts ${CMAKE_CURRENT_SOURCE_DIR}/race.overlay.dts
  DT_MODULES  rtmod rtbad rtline
  CONFIG      KW_CFG_DRIVER_MODULES=1)
set(wait ${KW_ROOT}/drivers/core/kw_drv_wait.c)
set(names c01 c02 c04 c01t c04t c01-up c02-swlock c03-swlock c04-swlock c04t-swlock c02-synclock c04-synclock)
kw_add_host_test(drivers_kernel VARIANTS ${names} ${kernel})
foreach(name ${names})
  string(REPLACE "-" "_" name ${name})
  kw_replace_source(host_drivers_kernel_${name} ${wait})
endforeach()
# Its negative controls, each with one defect and the one test that must find it: the defect above; a driver whose handler
# does not hold the lock of driver rule 5; a wait that does not look at the end mark of the wake-up; a core that creates
# the lock of a class in every probe(); one that does not wait for the last user of that lock.
kw_add_host_test(drivers_kernel_busy_control VARIANTS c02 c04 ${kernel} EXPECT FAIL DEFINES DRV_KERNEL_ONLY=SEQUENCES)
kw_add_host_test(drivers_kernel_stale_control VARIANTS c02 ${kernel} EXPECT FAIL DEFINES DRV_KERNEL_ONLY=STALE)
kw_add_host_test(drivers_kernel_wake_control VARIANTS c02 ${kernel} EXPECT FAIL DEFINES DRV_KERNEL_ONLY=WAKE)
kw_add_host_test(drivers_kernel_lock_control VARIANTS c02 ${kernel} EXPECT FAIL DEFINES DRV_KERNEL_ONLY=LOCK)
kw_add_host_test(drivers_kernel_held_control VARIANTS c02 ${kernel} EXPECT FAIL DEFINES DRV_KERNEL_ONLY=HELD)
foreach(set busy_control_c02 busy_control_c04 stale_control_c02 wake_control_c02 lock_control_c02 held_control_c02)
  kw_replace_source(host_drivers_kernel_${set} ${wait})
endforeach()
kw_replace_source(host_drivers_kernel_busy_control_c02 ${core} ${two_owners})
kw_replace_source(host_drivers_kernel_busy_control_c04 ${core} ${two_owners})
kw_plant_defect(lock_again ${core} "if (class_part[u].bytes != 0u)" "if (class_part[u].bytes != 0u && dev == NULL)")
kw_replace_source(host_drivers_kernel_lock_control_c02 ${core} ${lock_again})
kw_plant_defect(no_wait ${core} "!kw_mutex_idle(class_part[u].lock)" "start == 0u")
kw_replace_source(host_drivers_kernel_held_control_c02 ${core} ${no_wait})
set(driver ${CMAKE_CURRENT_SOURCE_DIR}/regtest_drv.c)
kw_plant_defect(no_lock ${driver} "kw_drv_spin_lock(&d->irq_lock)" "kw_irq_lock()")
kw_replace_source(host_drivers_kernel_stale_control_c02 ${driver} ${no_lock})
kw_plant_defect(no_mark ${wait} "while (w->done == 1u)" "while (0)")
target_include_directories(t_drivers_kernel_wake_control_c02 PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
