/* kw-rtos: RAM disk behind the block device interface. */
#include <string.h>
#include "kw/blockdev.h"

static int ram_read(void *ctx, uint32_t block, uint32_t off, void *buf, uint32_t size)
{
    kw_ramdisk_t *rd = (kw_ramdisk_t *)ctx;
    memcpy(buf, rd->mem + block * rd->dev.block_size + off, size);
    return 0;
}

static int ram_prog(void *ctx, uint32_t block, uint32_t off, const void *buf, uint32_t size)
{
    kw_ramdisk_t *rd = (kw_ramdisk_t *)ctx;
    memcpy(rd->mem + block * rd->dev.block_size + off, buf, size);
    return 0;
}

static int ram_erase(void *ctx, uint32_t block)
{
    kw_ramdisk_t *rd = (kw_ramdisk_t *)ctx;
    memset(rd->mem + block * rd->dev.block_size, 0xFF, rd->dev.block_size);
    return 0;
}

void kw_ramdisk_init(kw_ramdisk_t *rd, void *mem, uint32_t block_size,
                     uint32_t block_count)
{
    rd->mem = (uint8_t *)mem;
    rd->dev.read = ram_read;
    rd->dev.prog = ram_prog;
    rd->dev.erase = ram_erase;
    rd->dev.sync = NULL;
    rd->dev.ctx = rd;
    rd->dev.read_size = 1;
    rd->dev.prog_size = 1;
    rd->dev.block_size = block_size;
    rd->dev.block_count = block_count;
}
