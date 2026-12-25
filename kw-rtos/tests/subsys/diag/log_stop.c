/* The source of the log for test_log_module.c, which can stop a thread just before that reads the text of a record, and asks who
 * outputs and who dumps. */
#include <kw/mline.h>
#include "log_stop.h"
#define kw_mline_str(m, text, max) (before_text(text), kw_mline_str(m, text, max))
#include "../../../subsys/diag/kw_log.c"

const void *log_who(int dumps) { return dumps ? log_dumper : log_drainer; }
