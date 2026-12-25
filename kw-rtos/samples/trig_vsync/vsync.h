/* The sample trig_vsync without its main(): see vsync.c. */
#ifndef VSYNC_H
#define VSYNC_H

/* Creates the trigger, the threads and the display. Boot, after kw_kernel_init(); the frames start with the scheduler. */
void vsync_start(void);
/* 1 when the last line is printed. The threads have nothing more to do then. Any context. */
int vsync_ended(void);

#endif /* VSYNC_H */
