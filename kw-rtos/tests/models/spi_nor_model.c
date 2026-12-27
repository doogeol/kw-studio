/* Simulated SPI NOR flash chip (spi_nor_model.h).
 * 모의 SPI NOR 플래시 칩이다(spi_nor_model.h). */
#include <string.h>
#include "spi_nor_model.h"

static void bad(struct norsim *s, const char *what)
{
    s->violations++;
    if (s->env != NULL)
        s->env->violation(s->env->host, what, s->cmd, s->addr);
}

/* [a, a + n) is changed.
 * [a, a + n) 범위가 변경된다. */
static void judge(struct norsim *s, uint32_t a, uint32_t n)
{
    if (s->forbid_lo < s->forbid_hi && a < s->forbid_hi && a + n > s->forbid_lo)
        bad(s, "norsim: a write to a forbidden range");
}

void norsim_forbid(struct norsim *s, uint32_t lo, uint32_t hi)
{
    s->forbid_lo = lo;
    s->forbid_hi = hi;
}

void norsim_select(void *ctx, int on)
{
    struct norsim *s = (struct norsim *)ctx;
    if (on) {
        s->n = 0;
        s->cmd = 0;
    } else if (s->selected && !s->dead) {
        if (s->cmd == 0x06) {
            s->wel = 1;
        } else if (s->cmd == 0x20 && s->n == 4) {      /* sector erase / 섹터 지우기 */
            uint32_t base = s->addr & ~4095u & (NOR_SIZE - 1), len = 4096;
            if ((s->addr & 4095u) != 0u)
                bad(s, "norsim: the address of an erase is no sector");
            if (!s->wel)
                bad(s, "norsim: erase without write enable");
            else {
                judge(s, base, 4096);
                if (s->ops_left == 0) {                 /* power fails mid-erase / 지우는 도중 전원이 끊긴다. */
                    len = 1500;
                    s->dead = 1;
                } else if (s->ops_left > 0) {
                    s->ops_left--;
                }
                memset(s->mem + base, 0xFF, len);
                s->erases++;
            }
            s->wel = 0;
        } else if (s->cmd == 0x02) {
            s->wel = 0;
        }
    }
    s->selected = (uint8_t)on;
}

static void nor_byte(struct norsim *s, uint8_t out, uint8_t *in)
{
    *in = 0xFF;
    if (s->dead || !s->present)
        return;
    if (s->n == 0) {
        s->cmd = out;
        if (out == 0x02 && s->wel) {
            if (s->ops_left == 0)
                s->dead = 1;                            /* fails before the data / 데이터 전에 실패한다. */
            else if (s->ops_left > 0)
                s->ops_left--;
            s->programs++;
        }
        s->n = 1;
        return;
    }
    switch (s->cmd) {
    case 0x9F: {
        static const uint8_t id[3] = { 0xEF, 0x40, 0x12 };  /* 2^18 = 256 KiB / 용량은 2^18 = 256 KiB다. */
        if (s->n <= 3)
            *in = id[s->n - 1];
        break;
    }
    case 0x05:
        *in = (uint8_t)(s->wel << 1);                   /* never busy / 사용 중 상태가 되지 않는다. */
        break;
    case 0x03:
    case 0x02:
    case 0x20:
        if (s->n <= 3) {
            s->hdr[s->n] = out;
            if (s->n == 3) {
                s->addr = ((uint32_t)s->hdr[1] << 16) | ((uint32_t)s->hdr[2] << 8) | s->hdr[3];
                if (s->addr >= NOR_SIZE)
                    bad(s, "norsim: an address behind the end of the chip");
            }
        } else if (s->cmd == 0x03) {
            if (s->addr == NOR_SIZE)
                bad(s, "norsim: a read over the end of the chip");
            *in = s->mem[(s->addr++) & (NOR_SIZE - 1)];
        } else if (s->cmd == 0x02) {
            uint32_t a = s->addr & (NOR_SIZE - 1);
            if (!s->wel) {
                bad(s, "norsim: program without write enable");
            } else {
                if (out & ~s->mem[a])
                    bad(s, "norsim: program over bytes that are not erased");
                judge(s, a, 1);
                s->mem[a] &= out;
            }
            if (s->n - 3 > s->max_page_run)
                s->max_page_run = s->n - 3;
            /* The address wraps inside the page, like the real part.
             * 실제 부품처럼 주소가 페이지 안에서 처음으로 돌아간다. */
            s->addr = (s->addr & ~255u) | ((s->addr + 1) & 255u);
            if ((s->addr & 255u) == 0 && s->n - 3 > 0 && s->n - 3 < 256 &&
                ((a & 255u) != 255u))
                bad(s, "norsim: a page program that wraps");
        }
        break;
    }
    s->n++;
    if (s->cmd == 0x20 && s->n > 4)
        s->n = 4;
}

void norsim_xfer(void *ctx, const uint8_t *tx, uint8_t *rx, uint32_t len)
{
    struct norsim *s = (struct norsim *)ctx;
    uint32_t i;
    for (i = 0; i < len; i++) {
        uint8_t in;
        nor_byte(s, tx ? tx[i] : 0xFF, &in);
        if (rx)
            rx[i] = in;
    }
}

void norsim_reset(struct norsim *s)
{
    memset(s, 0, sizeof(*s));
    memset(s->mem, 0xFF, sizeof(s->mem));
    s->present = 1;
    s->ops_left = -1;
}
