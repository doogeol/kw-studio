# Needs the components crc and kernel in the same set, and work, shell, fs and littlefs where their options are 1. The export
# table comes from EXPORTS of kw_add_image().
# 같은 구성에 crc와 kernel 구성 요소가 필요하며 해당 옵션이 1이면 work, shell, fs와 littlefs도 필요하다. 내보내기 테이블은
# kw_add_image()의 EXPORTS에서 만든다.
kw_component(module SOURCES kw_module.c kw_export.c kw_module_shell.c ENABLE KW_CFG_MODULES)
