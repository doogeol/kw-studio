/* kw-bl1: driver "spi_nor", class flash: a SPI NOR flash with 24-bit addresses on a controller of class spi, "bus" of its
 * device. Opcodes: 0xAB wake, 0x66/0x99 reset, 0x05 status, 0x03 read, 0x06 + 0x02 program (state words only); there is no
 * erase. scripts/check_names.py reads this file and refuses any other one.
 *
 * A byte that the controller does not finish ends the transfer there: with one address byte missing, the flash would take the
 * data for the address.
 * kw-bl1의 flash 클래스 드라이버 "spi_nor"는 24비트 주소의 SPI NOR 플래시용이다. 장치의 "bus"인 spi 클래스 컨트롤러를 쓴다.
 * opcode는 0xAB 깨우기, 0x66/0x99 리셋, 0x05 상태 확인, 0x03 읽기, 0x06 + 0x02 프로그램(상태 워드만)이며 지우기는 없다.
 * scripts/check_names.py가 이 파일을 읽고 다른 opcode를 거부한다. 컨트롤러가 한 바이트라도 끝내지 못하면 바로 전송을 끝낸다.
 * 주소 바이트 하나가 빠지면 플래시가 데이터를 주소로 받아들이기 때문이다. */
#include <kw/driver.h>
#include <kw/boot_share.h>
#include <kw/drivers/flash.h>
#include <kw/drivers/spi.h>

/* The end of a transfer; r: what its last byte brought.
 * 전송을 끝낸다. r은 마지막 바이트의 처리 결과다. */
static int end(const struct kw_device *bus, uint32_t r)
{
    kw_spi_cs(bus, 0);
    return r == KW_SPI_TIMEOUT ? -1 : 0;
}

/* Single command, with one extra status byte for RDSR.
 * 단일 명령을 보낸다. 상태 읽기 명령은 한 바이트를 더 받는다. */
static uint32_t op(const struct kw_device *bus, uint32_t code)
{
    uint32_t r;

    kw_spi_cs(bus, 1);
    r = kw_spi_xfer(bus, code);
    if (code == 0x05 && r != KW_SPI_TIMEOUT)
        r = kw_spi_xfer(bus, 0xFF);
    kw_spi_cs(bus, 0);
    return r;
}

/* The three address bytes behind an opcode; r and the result: as for end().
 * opcode 뒤에 오는 주소 3바이트다. r과 반환값은 end()와 같다. */
static uint32_t address(const struct kw_device *bus, uint32_t r, uint32_t off)
{
    uint32_t n;

    for (n = 3; n && r != KW_SPI_TIMEOUT; n--, off <<= 8)
        r = kw_spi_xfer(bus, off >> 16);
    return r;
}

static int wait_ready(const struct kw_device *bus, uint32_t ms)
{
    uint32_t st;

    for (; ms; ms--) {
        kw_delay_ms(1);
        st = op(bus, 0x05);
        if (st == KW_SPI_TIMEOUT)
            break;
        if (!(st & 1u))
            return 0;
    }
    return -1;                                          /* no chip (0xFF), busy for ever, or a dead controller
                                                         * 칩이 없거나(0xFF) 계속 사용 중이거나 컨트롤러가 동작하지 않는다. */
}

static int spi_nor_init(const struct kw_device *dev)
{
    const struct spi_nor_cfg *c = dev->cfg;
    const struct kw_device *bus = c->bus;

    if (!kw_dev_is(bus, KW_CLASS_SPI))
        return -1;
    kw_spi_init(bus);
    op(bus, 0xAB);                                      /* out of deep power-down, should a firmware have left it there;
                                                         * 펌웨어가 깊은 절전 상태로 남겨 두었을 수 있으므로 깨운다. */
    kw_delay_ms(1);                                     /* if this one gets lost, a sleeping flash is never ready below
                                                         * 이 명령이 사라지면 잠든 플래시는 아래에서 계속 준비되지 않은 상태로
                                                         * 남는다. */
    if (op(bus, 0x66) == KW_SPI_TIMEOUT || op(bus, 0x99) == KW_SPI_TIMEOUT)
        return -1;
    return wait_ready(bus, 500);                        /* an erase cut by the reset may still run
                                                         * 리셋으로 중단된 지우기가 아직 진행 중일 수 있다 */
}

static int spi_nor_read(const struct kw_device *dev, uint32_t first, uint32_t blk, uint8_t *dst)
{
    const struct spi_nor_cfg *c = dev->cfg;
    const struct kw_device *bus = c->bus;
    uint32_t r, len = 512;

    if (!kw_dev_is(bus, KW_CLASS_SPI))
        return -1;
    if (first > KW_BL1_NOR_CEIL >> 9 || blk >= (KW_BL1_NOR_CEIL >> 9) - first)
        return -1;                                      /* behind the slots: nothing is sent
                                                         * slot 범위 뒤이므로 아무것도 보내지 않는다 */
    kw_spi_cs(bus, 1);
    r = kw_spi_xfer(bus, 0x03);
    r = address(bus, r, (first + blk) << 9);
    for (; len && r != KW_SPI_TIMEOUT; len--) {
        r = kw_spi_xfer(bus, 0xFF);
        if (r != KW_SPI_TIMEOUT)
            *dst++ = (uint8_t)r;
    }
    return end(bus, r);
}

static int spi_nor_program(const struct kw_device *dev, uint32_t off, const uint8_t *src, uint32_t len)
{
    const struct spi_nor_cfg *c = dev->cfg;
    const struct kw_device *bus = c->bus;
    uint32_t r;
    int e;

    /* A tried word in block 1, the state record, of slot 3 or 4 (contract 2.5, 3): BL1 has nothing else to write.
     * slot 3 또는 4의 상태 기록인 블록 1에 있는 시도 표시 워드다(규약 2.5, 3). BL1이 쓰는 것은 이것뿐이다. */
    if (!kw_dev_is(bus, KW_CLASS_SPI))
        return -1;
    if (len != 4u || (off & 15u) || (off & 511u) - 32u > 48u || (off >> 9 != 256u + 1u && off >> 9 != 1152u + 1u))
        return -1;
    if (op(bus, 0x06) == KW_SPI_TIMEOUT)
        return -1;
    kw_spi_cs(bus, 1);
    r = kw_spi_xfer(bus, 0x02);
    r = address(bus, r, off);
    for (; len && r != KW_SPI_TIMEOUT; len--)
        r = kw_spi_xfer(bus, *src++);
    e = end(bus, r);
    return wait_ready(bus, 20) ? -1 : e;                /* the wait in any case: it may program what it got
                                                         * 받은 만큼 프로그램할 수 있으므로 항상 기다린다. */
}

const struct kw_flash_ops spi_nor_api = {
    .init = spi_nor_init,
    .read = spi_nor_read,
    .program = spi_nor_program,
};
