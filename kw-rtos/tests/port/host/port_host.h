/* A chip for the runner of the conformance images on the host: its console, its reset and its information block.
 * 호스트의 적합성 이미지 실행기를 위한 칩이다. 콘솔과 리셋, 정보 블록을 제공한다. */
#ifndef PORT_HOST_H
#define PORT_HOST_H
#include "../port.h"
#include <kw/boot.h>

struct host_item {
    char name[24];
    uint32_t level, code;
    char result;                        /* 'p', 'f' or 's' / 'p', 'f', 's' 중 하나 */
};
extern struct {
    struct host_item item[PORT_MAX_TESTS];  /* of the last start / 마지막 기동의 값 */
    uint32_t items, resets, bad_lines;
    uint32_t board, identity, ended;        /* lines of this kind in the last start / 마지막 기동에서 이 종류의 줄 수 */
    char end[32];                           /* the fields of the last one of the kind "end" / 마지막 "end" 줄의 필드 */
} host;
/* The information block; version 0: there is none.
 * 정보 블록이다. 버전이 0이면 없다. */
extern struct kw_boot_info host_info;

/* Runs the table of the image through every reset that it asks for, `most` at most. keep_ram: whether the chip keeps its RAM. The
 * hook, which may be NULL, is called once per tick and says whether a watchdog has reset the chip since the last call.
 * 이미지의 테이블을 실행하며 요청에 따라 최대 most번 리셋한다. keep_ram은 칩의 RAM 유지 여부다. 훅은 NULL일 수 있다. 틱마다 한
 * 번 호출하며 지난 호출 이후 워치독이 칩을 리셋했는지 알려 준다. */
void host_run(int keep_ram, uint32_t most, int (*watchdog)(void));
/* The result of an item in the last start, 'p', 'f', 's' or 0 without one; *code, which may be NULL: its code.
 * 마지막 기동의 항목 결과는 'p', 'f', 's' 중 하나이며 결과가 없으면 0이다. code가 NULL이 아니면 *code에 해당 코드를 넣는다. */
char host_result(const char *name, uint32_t *code);
/* Every item has a line, none failed, and exactly the items of `skips`, "name:code name:code ...", were skipped.
 * 모든 항목에 출력 줄이 있고 실패가 없으며 skips에 "name:code name:code ..."로 지정한 항목만 정확히 건너뛰었다. */
void host_expect(const char *skips);

#endif /* PORT_HOST_H / PORT_HOST_H 헤더 가드 */
