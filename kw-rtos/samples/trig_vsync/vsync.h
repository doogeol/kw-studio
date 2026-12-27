/* The sample trig_vsync without its main(): see vsync.c.
 * main()을 제외한 trig_vsync 샘플이다. vsync.c를 참조한다. */
#ifndef VSYNC_H
#define VSYNC_H

/* Creates the trigger, the threads and the display. Boot, after kw_kernel_init(); the frames start with the scheduler.
 * 트리거, 스레드와 디스플레이를 만든다. 부팅 중 kw_kernel_init() 뒤에 호출하며 스케줄러와 함께 프레임을 시작한다. */
void vsync_start(void);
/* 1 when the last line is printed. The threads have nothing more to do then. Any context.
 * 마지막 줄을 출력하면 1이다. 그때는 스레드가 할 일이 더 없다. 모든 문맥에서 쓴다. */
int vsync_ended(void);

#endif /* VSYNC_H / VSYNC_H 끝 */
