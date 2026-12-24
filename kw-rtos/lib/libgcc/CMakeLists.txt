# Export lines of compiler helpers, no code. kw_libgcc64.c and kw_libgcc64s.c belong to no component: kw_add_image() adds
# them to an image that names the group libgcc64 or libgcc64s in EXPORTS.
kw_component(libgcc SOURCES kw_libgcc.c TARGET_ONLY ENABLE KW_CFG_MODULES)
