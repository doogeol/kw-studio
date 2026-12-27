/* The pins of an SPI bus between two models: a controller calls the device behind a chip select.
 * 두 모델 사이의 SPI 버스 핀이다. 컨트롤러가 칩 선택 라인에 연결된 장치를 호출한다. */
#ifndef SPI_SLAVE_H
#define SPI_SLAVE_H

#include <stdint.h>

/* A device: the FIRST member of its model, so that a pointer to the model can be a link of the controller model.
 * 모델 포인터를 컨트롤러 모델의 링크로 쓸 수 있도록 장치를 모델의 첫 번째 멤버로 둔다. */
struct spi_slave {
    /* on = 1: selected, with the mode (KW_SPI_*) and the clock rate that hold until it is released (on = 0).
     * on = 1이면 선택된 상태다. 모드(KW_SPI_*)와 클록 주파수는 선택을 해제할 때(on = 0)까지 유지된다. */
    void (*select)(struct spi_slave *s, int on, uint32_t mode, uint32_t hz);
    /* One clock. out: levels of IO0 to IO3 that the controller drives, for the lines in the mask driven. Returns the levels
     * that the controller sees on all four; a line that nobody drives is high.
     * 한 클록을 처리한다. out은 driven 마스크의 라인에 대해 컨트롤러가 구동하는 IO0~IO3의 레벨이다. 컨트롤러가 보는 네 라인의
     * 레벨을 모두 반환한다. 아무도 구동하지 않는 라인은 High다. */
    uint32_t (*clock)(struct spi_slave *s, uint32_t out, uint32_t driven);
};

#endif /* SPI_SLAVE_H / SPI_SLAVE_H 헤더 가드 */
