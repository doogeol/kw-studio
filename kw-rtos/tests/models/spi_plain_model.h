/* A device of an SPI bus that is no flash and has no driver: for tests of the bus itself. It answers every chip-select cycle with
 * the same bytes, on one line, highest bit first, and records what it gets.
 * SPI 버스 자체를 테스트하기 위한 일반 장치다. 플래시가 아니며 드라이버도 없다. 매 칩 선택 주기마다 라인 하나에서 최상위
 * 비트부터 동일한 바이트들로 응답하고 받은 내용을 기록한다. */
#ifndef SPI_PLAIN_MODEL_H
#define SPI_PLAIN_MODEL_H

#include "spi_slave.h"

struct spi_plain {
    struct spi_slave pins;              /* first: a pointer to the model is a link of the controller model
                                         * 모델 포인터를 컨트롤러 모델의 링크로 쓸 수 있도록 첫 멤버에 둔다. */
    uint8_t answer[8];                  /* byte n of a cycle, the last one for all that follow
                                         * 한 주기의 n번 바이트다. 마지막 바이트 이후에는 마지막 값을 반복한다. */
    uint32_t selects;                   /* chip-select cycles / 칩 선택 주기 수 */
    uint32_t bytes;                     /* whole bytes of the last one / 마지막 주기의 온전한 바이트 수 */
    uint32_t bits;                      /* of the byte that is on the wire / 신호선에 전송 중인 바이트의 값 */
    uint8_t in[32];                     /* the first bytes that it got in the last one / 마지막 주기에 처음 받은 바이트들 */
};
/* Behind the chip select from now on: answers with the 8 bytes at `answer`.
 * 지금부터 칩 선택 라인에 연결돼 answer에 있는 8바이트로 응답한다. */
void spi_plain_init(struct spi_plain *p, const uint8_t *answer);

#endif /* SPI_PLAIN_MODEL_H / SPI_PLAIN_MODEL_H 헤더 가드 */
