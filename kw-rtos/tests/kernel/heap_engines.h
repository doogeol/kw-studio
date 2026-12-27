/* The two engines of the heap side by side in one program, without locks and without a kernel. kernel/kw_heap_list.h and
 * kernel/kw_heap_tlsf.h have functions of the same names, so each is a part of its own source: heap_engine_list.c,
 * heap_engine_tlsf.c, both with heap_engine.inc.
 * 커널과 잠금 없이 두 힙 구현을 한 프로그램에 함께 넣는다. kernel/kw_heap_list.h와 kernel/kw_heap_tlsf.h에 같은 이름의 함수가
 * 있으므로 각각 heap_engine_list.c와 heap_engine_tlsf.c에 따로 포함한다. 둘 다 heap_engine.inc도 포함한다. */
#ifndef HEAP_ENGINES_H
#define HEAP_ENGINES_H

#include <kw/kw.h>

struct heap_engine {
    const char *name;
    uint32_t block;                     /* bytes of administration per block / 블록당 관리용 바이트 수 */
    uint32_t overhead;                  /* KW_HEAP_OVERHEAD of an image with it / 이 구현을 넣은 이미지의 KW_HEAP_OVERHEAD */
    /* A region of the bytes from the first to the last multiple of 8. The caller keeps to the rules of kw_heap_add().
     * 처음 8의 배수부터 마지막 8의 배수까지의 바이트 영역이다. 호출자는 kw_heap_add() 규칙을 따른다. */
    void (*add)(kw_heap_t *h, void *mem, uint32_t size);
    void *(*alloc)(kw_heap_t *h, uint32_t size);
    void *(*aligned)(kw_heap_t *h, uint32_t align, uint32_t size);      /* align: above 8 / align은 8보다 크다 */
    int (*free)(kw_heap_t *h, void *ptr);
    int (*resize)(kw_heap_t *h, void *ptr, uint32_t size, uint32_t *old);
    /* The largest free block, and what kw_heap_info() calls the largest request.
     * 가장 큰 빈 블록과 kw_heap_info()가 말하는 최대 요청 크기. */
    uint32_t (*largest)(kw_heap_t *h, uint32_t *request);
    /* Visits every block, free block and list. 0, or the line of heap_engine_*.c or heap_engine.inc that found a mistake.
     * *used: blocks in use.
     * 모든 블록, 빈 블록, 목록을 확인한다. 0 또는 오류를 발견한 heap_engine_*.c나 heap_engine.inc의 줄 번호를 반환한다.
     * *used는 사용 중인 블록 수다. */
    int (*check)(kw_heap_t *h, uint32_t *used);
};
extern const struct heap_engine heap_list, heap_tlsf;

/* An assertion of the library has failed. Does not return.
 * 라이브러리 단언문이 실패했다. 복귀하지 않는다. */
void heap_assert_failed(int line);

#endif
