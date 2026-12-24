# Needs the components crc and kernel in the same set, and work, shell, fs and littlefs where their options are 1. The export
# table comes from EXPORTS of kw_add_image().
kw_component(module SOURCES kw_module.c kw_export.c kw_module_shell.c ENABLE KW_CFG_MODULES)
