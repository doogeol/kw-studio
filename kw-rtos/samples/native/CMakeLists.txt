# Applications (kw/app.h). The source of an application is the same in every form.
set(components kernel work arch arch_kernel arch_common soc board boot libc crc fmt print err)

# 1. Built into the firmware: one more file in SOURCES.
kw_add_image(native COMPONENTS ${components} SOURCES main.c hello.c)

# 2. A program file for a firmware that loads programs. EXPORTS: the groups of calls that programs may use. The files come
# through a shell, so the board needs a console.
set(console)
if(TARGET native)
  get_property(dir GLOBAL PROPERTY KW_SET_native_DIR)
  file(STRINGS ${dir}/gen/devicetree_generated.h console REGEX "^#define KW_DT_CONSOLE ")
endif()
if(console AND KW_ARCH STREQUAL "arm" AND CMAKE_C_COMPILER_ID STREQUAL "GNU")
  kw_add_image(native_mod COMPONENTS ${components} module shell libgcc SOURCES main.c
    CONFIG KW_CFG_MODULES=1 KW_CFG_SHELL=1
    EXPORTS kernel ipc libc device serial text module)
  kw_add_module(hello_app FIRMWARE native_mod SOURCES hello.c)
endif()
