/* See spi_mem_tap.h.
 * spi_mem_tap.h를 본다. */
#include "kw_sim_bus.h"
#include "spi_mem_tap.h"

uint32_t spi_mem_tap_size, spi_mem_tap_commands, spi_mem_tap_addressed;

/* Bytes of the array that a command touches from its address on; 0: it is not about the array.
 * 명령이 해당 주소부터 접근하는 배열의 바이트 수다. 배열과 관계없는 명령이면 0이다. */
static uint32_t extent(uint32_t opcode, uint32_t len)
{
    switch (opcode) {
    case 0x03: case 0x0B: case 0x3B: case 0x6B: case 0xEB:      /* reads / 읽기 명령 */
    case 0x02: case 0x32: case 0x38:                            /* programs / 프로그램 쓰기 명령 */
        return len;
    case 0x81: return 0x100u;
    case 0x20: return 0x1000u;
    case 0x52: return 0x8000u;
    case 0xD8: return 0x10000u;
    default:   return 0u;                                       /* registers, OTP, SFDP, locks: the chip model judges them
                                                                 * 레지스터, OTP, SFDP, 잠금은 칩 모델이 판정한다. */
    }
}

int spi_mem_tap_owner(const struct kw_device *owner, const struct kw_spi_config *cfg, const struct kw_spi_mem_op *op)
{
    uint32_t n = extent(op->opcode, op->len);

    spi_mem_tap_commands++;
    if (op->addr_len != 0u) {
        spi_mem_tap_addressed++;
        if (op->addr_len < 4u && op->addr >> (8u * op->addr_len) != 0u)
            kw_sim_violation("spi_mem_tap: the address does not fit into its bytes", op->addr, op->opcode);
        else if (spi_mem_tap_size != 0u && n != 0u && (op->addr >= spi_mem_tap_size || n > spi_mem_tap_size - op->addr))
            kw_sim_violation("spi_mem_tap: a command behind the end of the chip", op->addr, op->opcode);
        else if (n > op->len && (op->addr & (n - 1u)) != 0u)
            kw_sim_violation("spi_mem_tap: the address of an erase is not on its unit", op->addr, op->opcode);
    }
    return kw_spi_mem_owner(owner, cfg, op);
}
