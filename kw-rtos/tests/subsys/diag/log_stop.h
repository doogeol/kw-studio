/* See log_stop.c. */
#ifndef LOG_STOP_H
#define LOG_STOP_H

/* In the test: called by the thread that is about to read `text`. */
void before_text(const char *text);
/* The thread in kw_log_flush(), or with dumps = 1 the one that reads for kw_log_dump(); NULL: none. */
const void *log_who(int dumps);

#endif /* LOG_STOP_H */
