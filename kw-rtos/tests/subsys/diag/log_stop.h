/* See log_stop.c.
 * log_stop.c 참조. */
#ifndef LOG_STOP_H
#define LOG_STOP_H

/* In the test: called by the thread that is about to read `text`.
 * 테스트에서 `text`를 읽기 직전인 스레드가 호출한다. */
void before_text(const char *text);
/* The thread in kw_log_flush(), or with dumps = 1 the one that reads for kw_log_dump(); NULL: none.
 * kw_log_flush() 안에 있는 스레드다. dumps = 1이면 kw_log_dump()를 위해 읽는 스레드다. 없으면 NULL이다. */
const void *log_who(int dumps);

#endif /* LOG_STOP_H / LOG_STOP_H 끝 */
