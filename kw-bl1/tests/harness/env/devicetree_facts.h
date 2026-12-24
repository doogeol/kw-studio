/* kw-bl1 host tests: the facts of the board under test. This directory is the first one of the include path, so #include_next
 * finds the file the build has generated. Unless T_SHIPPED is set, the base of code RAM, the board id and the media become
 * variables (options.h). Facts that only take another number come from harness/dts/all.overlay. */
#ifndef T_FACTS_H
#define T_FACTS_H
#include_next <devicetree_facts.h>
#ifndef T_SHIPPED
#include "options.h"
#undef  KW_DT_CODE_RAM_BASE
#define KW_DT_CODE_RAM_BASE  t_opt.code_base
#undef  KW_DT_BOARD_ID
#define KW_DT_BOARD_ID       t_opt.board_id
#undef  KW_DT_BOOT_EMMC
#define KW_DT_BOOT_EMMC      t_opt.emmc
#undef  KW_DT_BOOT_NOR
#define KW_DT_BOOT_NOR       t_opt.nor
#undef  KW_DT_BOOT_STREAM
#define KW_DT_BOOT_STREAM    t_opt.stream
#endif
#endif
