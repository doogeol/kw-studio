# Applications (kw/app.h). The source of an application is the same in every form.
# 애플리케이션(kw/app.h)은 어떤 형태로 빌드해도 소스가 같다.
set(components kernel work arch arch_kernel arch_common soc board boot libc crc fmt print err)

# 1. Built into the firmware: one more file in SOURCES.
# 1. 펌웨어에 내장할 때는 SOURCES에 파일 하나를 추가한다.
kw_add_image(native COMPONENTS ${components} SOURCES main.c hello.c)

# 2. A program file for a firmware that loads programs. EXPORTS: the groups of calls that programs may use. The files come
# through a shell, so the board needs a console.
# 2. 프로그램을 로드하는 펌웨어용 프로그램 파일이다. EXPORTS는 프로그램이 쓸 수 있는 호출 그룹이다. 셸을 통해 파일을 받으므로
# 보드에 콘솔이 필요하다.
set(console)
if(TARGET native)
  get_property(dir GLOBAL PROPERTY KW_SET_native_DIR)
  file(STRINGS ${dir}/gen/devicetree_generated.h console REGEX "^#define KW_DT_CONSOLE ")
endif()
if(console AND KW_ARCH STREQUAL "arm" AND CMAKE_C_COMPILER_ID STREQUAL "GNU")
  set(shell_options)
  if(KW_BOARD STREQUAL "qemu_m3_c16")
    set(shell_options KW_CFG_TICK_CORE=1 KW_CFG_SERIAL_RX_RING=256
        DT_OVERLAYS ${KW_ROOT}/boards/qemu_m3_c16/console-irq.overlay.dts)
  endif()
  kw_add_image(native_mod COMPONENTS ${components} module shell libgcc SOURCES main.c
    CONFIG KW_CFG_MODULES=1 KW_CFG_SHELL=1 ${shell_options}
    EXPORTS kernel ipc libc device serial text module)
  kw_add_module(hello_app FIRMWARE native_mod SOURCES hello.c)
endif()
