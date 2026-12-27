/* See spi_plain_model.h.
 * spi_plain_model.h를 참고한다. */
#include <string.h>
#include "spi_plain_model.h"

static void on_select(struct spi_slave *s, int on, uint32_t mode, uint32_t hz)
{
    struct spi_plain *p = (struct spi_plain *)s;

    (void)mode; (void)hz;
    if (!on)
        return;
    p->selects++;
    p->bytes = p->bits = 0u;
    memset(p->in, 0, sizeof p->in);
}

static uint32_t on_clock(struct spi_slave *s, uint32_t out, uint32_t driven)
{
    struct spi_plain *p = (struct spi_plain *)s;
    uint32_t n = p->bytes < sizeof p->answer ? p->bytes : (uint32_t)sizeof p->answer - 1u;
    uint32_t bit = (uint32_t)p->answer[n] >> (7u - p->bits) & 1u;

    if (p->bytes < sizeof p->in)
        p->in[p->bytes] = (uint8_t)(p->in[p->bytes] << 1 | (out & 1u));
    if (++p->bits == 8u) {
        p->bits = 0u;
        p->bytes++;
    }
    return (out & driven) | (~driven & 0xDu) | bit << 1;
}

void spi_plain_init(struct spi_plain *p, const uint8_t *answer)
{
    memset(p, 0, sizeof *p);
    p->pins.select = on_select;
    p->pins.clock = on_clock;
    memcpy(p->answer, answer, sizeof p->answer);
}
