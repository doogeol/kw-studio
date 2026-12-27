/**
 * @file
 * \~english @brief malloc(), free(), calloc() and realloc() of a program: code and memory of the program itself, so the heap ends
 *           with it and a wild free() damages nothing but the program.
 *
 *           In exactly ONE source file of the program:
 *               #define KW_HEAP_BYTES 2048           // size of the heap: a multiple of 8, at least 32
 *               #include <kw/heap_impl.h>
 *           The other files include <stdlib.h>, where the four functions are described. A block costs 4 bytes more than asked
 *           for, rounded up to a multiple of 8. The largest block is KW_HEAP_BYTES - 12 bytes.
 *
 *           A program with several threads that use the heap also defines, before the include, KW_HEAP_LOCK() and
 *           KW_HEAP_UNLOCK(): statements that lock and unlock a mutex of the program. Without them only one thread may use the
 *           heap. Firmware code does not use this file: its heap is kw_heap_alloc() of kw/kw.h.
 * \~korean  @brief 프로그램이 자체 코드와 메모리로 구현하는 malloc(), free(), calloc(), realloc()이다.
 *           프로그램이 끝나면 힙도 사라지고 잘못된 free()의 피해도 해당 프로그램에 한정된다. 프로그램 소스 파일 딱 하나에 #define
 *           KW_HEAP_BYTES 2048로 힙 크기(32 이상인 8의 배수)를 정하고 #include <kw/heap_impl.h>를 쓴다. 다른 파일에서는 네 함수의
 *           설명이 있는 <stdlib.h>를 포함한다. 블록은 요청한 크기에 4바이트를 더해 8의 배수로 올린 만큼 차지한다. 최대 블록은
 *           KW_HEAP_BYTES - 12바이트다. 여러 스레드가 힙을 쓰는 프로그램은 헤더를 포함하기 전에 프로그램의 mutex를 잠그고 푸는
 *           문장인 KW_HEAP_LOCK()과 KW_HEAP_UNLOCK()도 정의한다. 없으면 한 스레드만 힙을 쓸 수 있다. 펌웨어 코드는 이 파일 대신
 *           kw/kw.h의 kw_heap_alloc()으로 힙을 쓴다.
 */
#ifndef KW_HEAP_IMPL_H
#define KW_HEAP_IMPL_H

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#ifndef KW_HEAP_BYTES
#error "define KW_HEAP_BYTES, the size of the heap in bytes, before you include kw/heap_impl.h"
#endif
#ifndef KW_HEAP_LOCK
#define KW_HEAP_LOCK()      ((void)0)
#define KW_HEAP_UNLOCK()    ((void)0)
#endif
_Static_assert(KW_HEAP_BYTES >= 32 && KW_HEAP_BYTES % 8 == 0 && KW_HEAP_BYTES <= 0x40000000,
               "KW_HEAP_BYTES: a multiple of 8, at least 32");

/**
 * \~english @brief Word 0 is not used.
 *           A block is one word, its size in bytes with that word (a multiple of 8; bit 0: in use), and the bytes the program
 *           sees. Blocks start at word 1, so those bytes start at a multiple of 8. They follow each other without a gap to the
 *           last word, which stays 0 and ends every walk.
 * \~korean  @brief 워드 0은 쓰지 않는다.
 *           블록은 자기 자신을 포함한 바이트 크기(8의 배수, 비트 0은 사용 중)를 담는 한 워드와 프로그램에 보이는 바이트로
 *           구성된다. 블록이 워드 1부터 시작하므로 그 바이트는 8의 배수에서 시작한다. 블록들은 마지막 워드까지 빈틈없이 이어진다.
 *           마지막 워드는 항상 0으로 모든 순회를 끝낸다.
 */
static uint32_t kw_heap_w[KW_HEAP_BYTES / 4] __attribute__((aligned(8)));

void *malloc(size_t n)
{
    uint32_t *b, *next, need;
    void *p = NULL;

    if (n < KW_HEAP_BYTES) {
        need = ((uint32_t)n + 11u) & ~7u;
        KW_HEAP_LOCK();
        if (kw_heap_w[1] == 0)                  /* first call: one free block / 첫 호출 시 빈 블록 하나 */
            kw_heap_w[1] = KW_HEAP_BYTES - 8u;
        for (b = &kw_heap_w[1]; *b != 0; b += (*b & ~1u) / 4u) {
            if (*b & 1u)
                continue;
            while (next = b + *b / 4u, *next != 0 && !(*next & 1u))
                *b += *next;                    /**<
                     * \~english @brief free() leaves the joining of neighbours to this walk
                     * \~korean  @brief free()는 이웃 블록 병합을 이 순회에 맡긴다.
                     */
            if (*b >= need) {
                if (*b != need) {
                    b[need / 4u] = *b - need;
                    *b = need;
                }
                *b |= 1u;
                p = b + 1;
                break;
            }
        }
        KW_HEAP_UNLOCK();
    }
    return p;
}

void free(void *p)
{
    if (p) {
        KW_HEAP_LOCK();
        ((uint32_t *)p)[-1] &= ~1u;
        KW_HEAP_UNLOCK();
    }
}

void *calloc(size_t n, size_t size)
{
    void *p;

    n = size == 0 || n <= KW_HEAP_BYTES / size ? n * size : KW_HEAP_BYTES;      /**<
         * \~english @brief too much: malloc() refuses it
         * \~korean  @brief 너무 커서 malloc()이 거부한다.
         */
    p = malloc(n);
    return p ? memset(p, 0, n) : NULL;
}

void *realloc(void *p, size_t n)
{
    uint32_t old;
    void *q = malloc(n);

    if (p && q) {
        old = (((uint32_t *)p)[-1] & ~1u) - 4u; /**<
             * \~english @brief bytes of the old block
             * \~korean  @brief 이전 블록의 바이트 수
             */
        memcpy(q, p, n < old ? n : old);
        free(p);
    }
    return q;
}

#endif /* KW_HEAP_IMPL_H / KW_HEAP_IMPL_H 끝 */
