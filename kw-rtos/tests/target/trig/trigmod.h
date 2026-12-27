/* What the test firmware trigmod offers to its module files: a place where their functions report.
 * 테스트 펌웨어 trigmod가 모듈 파일에 함수 실행을 보고할 곳을 제공한다. */
#ifndef TRIGMOD_H
#define TRIGMOD_H

#include <stdint.h>

/* Who reports.
 * 보고하는 주체. */
enum { TRIGMOD_LUT, TRIGMOD_GAIN, TRIGMOD_LEFT, TRIGMOD_LIST, TRIGMOD_OWN, TRIGMOD_WHO };

/* A function of a frame has run. frame: its number. late: that of the context. Any context.
 * 프레임의 함수가 실행됐다. frame은 해당 프레임 번호이고 late는 문맥의 late 값이다. 모든 문맥에서 호출할 수 있다. */
void trigmod_note(uint32_t who, uint32_t frame, uint32_t late);
/* The frame for which a module has posted its first work. Thread.
 * 모듈이 첫 작업을 등록한 프레임이다. 스레드에서 호출한다. */
void trigmod_from(uint32_t frame);

#endif /* TRIGMOD_H / TRIGMOD_H 끝 */
