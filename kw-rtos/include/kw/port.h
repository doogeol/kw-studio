/* kw-rtos: the mark of an unfinished part of a port. */
#ifndef KW_PORT_H
#define KW_PORT_H

#include <kw/kw_config.h>

/* KW_PORT_TODO("soc.core_release"): inside a function or at file scope, followed by a semicolon. id: a string literal, the
 * name of the open item or free text. 0 bytes in the image: the string goes into the section .kw_todo of the ELF file, which is
 * not loaded and which tools list. */
#if KW_CFG_SIM_BUS                  /* the object format of a host may have no such section names */
#define KW_PORT_TODO(id) _Static_assert(1, id)
#else
#define KW_PORT_TODO_(id, n) \
    static const char kw_port_todo_##n[] __attribute__((section(".kw_todo"), used)) = id
#define KW_PORT_TODO__(id, n) KW_PORT_TODO_(id, n)
/* A counter, not the line: a header and the source that includes it may hold marks on equal line numbers. */
#define KW_PORT_TODO(id) KW_PORT_TODO__(id, __COUNTER__)
#endif

#endif /* KW_PORT_H */
