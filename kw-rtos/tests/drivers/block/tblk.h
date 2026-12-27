/* A block device without a memory: it counts its calls and answers what the test has written into its data.
 * 메모리가 없는 블록 장치다. 호출 횟수를 세고 테스트가 장치 데이터에 기록한 값으로 응답한다. */
#ifndef TBLK_H
#define TBLK_H

#include <stdint.h>

#define TBLK_BLOCKS 8u                          /* blocks of 512 bytes; block n reads as n in every byte
                                                 * 512바이트 블록이다. 블록 n의 모든 바이트는 n으로 읽힌다. */

struct tblk_data {
    int probe_result, sync_result;              /* what probe() and sync() answer / probe()와 sync()의 반환값 */
    uint32_t reads, writes, syncs;
    uint32_t block, count;                      /* of the last read or write / 마지막 읽기 또는 쓰기의 값 */
};

#endif /* TBLK_H / TBLK_H 헤더 가드 */
