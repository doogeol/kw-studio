/* The source of the log for test_log_module.c, which can stop a thread just before that reads the text of a record, and asks who
 * outputs and who dumps.
 * test_log_module.c에서 쓰는 로그 소스다. 스레드가 기록의 텍스트를 읽기 직전에 멈추고 어느 스레드가 출력하거나 덤프하는지
 * 확인할 수 있다. */
#include <kw/mline.h>
#include "log_stop.h"
#define kw_mline_str(m, text, max) (before_text(text), kw_mline_str(m, text, max))
#include "../../../subsys/diag/kw_log.c"

const void *log_who(int dumps) { return dumps ? log_dumper : log_drainer; }
