/* Host tests: which slot a ROM must start, computed from the text of contract 4.1 and 2.3. The tests compare the ROM
 * with this function instead of with a table of results.
 * 호스트 테스트에서 규약 4.1과 2.3의 설명으로 ROM이 시작해야 할 slot을 계산한다. 테스트는 결과표 대신 이 함수와 ROM을
 * 비교한다. */
#ifndef REFERENCE_H
#define REFERENCE_H
#include <stdint.h>

struct ref_slot {                       /* what is stored in a slot / slot에 저장된 내용 */
    uint32_t reject;                    /* first failing check of 0x10..0x1B, 0 = usable
                                         * 0x10..0x1B 중 첫 실패 검사다. 0이면 사용 가능하다. */
    uint32_t load;                      /* failure while loading, 0x20..0x22, 0 = passes
                                         * 로드 중 오류 0x20..0x22이며 0이면 통과 */
    int      confirmed;
    uint32_t version;
};
struct ref_result {
    uint32_t slot, how;                 /* 0, 0 = nothing on this medium starts / 0, 0이면 이 매체에서 아무것도 시작하지 않는다 */
    uint8_t  code[5];                   /* [1..4] reject codes afterwards / 처리 뒤 [1..4]의 거부 코드 */
};
/* s[1..4] = the slots of one medium, cmd = the request (0 = none).
 * s[1..4]는 한 매체의 slot이고 cmd는 요청이다. 0이면 요청이 없다. */
struct ref_result ref_select(const struct ref_slot s[5], uint32_t cmd);
#endif
