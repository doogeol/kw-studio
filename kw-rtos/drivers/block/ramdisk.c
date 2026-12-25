/* kw-rtos: RAM disk behind the block device interface. */
#include <string.h>
#include <kw/blockdev.h>

/* Where the bytes [off, off + size) of a block lie, or NULL if that is not inside the block or the disk has no such block.
 * Nothing is multiplied or added before it is known to fit. */
static uint8_t *ram_at(const kw_ramdisk_t *rd, uint32_t block, uint32_t off, uint32_t size)
{
    if (block >= rd->dev.block_count || off > rd->dev.block_size || size > rd->dev.block_size - off)
        return NULL;
    return rd->mem + (size_t)block * rd->dev.block_size + off;
}

static int ram_read(void *ctx, uint32_t block, uint32_t off, void *buf, uint32_t size)
{
    const uint8_t *from = ram_at((const kw_ramdisk_t *)ctx, block, off, size);

    if (from == NULL)
        return KW_EINVAL;
    memcpy(buf, from, size);
    return 0;
}

static int ram_prog(void *ctx, uint32_t block, uint32_t off, const void *buf, uint32_t size)
{
    uint8_t *to = ram_at((const kw_ramdisk_t *)ctx, block, off, size);

    if (to == NULL)
        return KW_EINVAL;
    memcpy(to, buf, size);
    return 0;
}

static int ram_erase(void *ctx, uint32_t block)
{
    const kw_ramdisk_t *rd = (const kw_ramdisk_t *)ctx;
    uint8_t *at = ram_at(rd, block, 0, 0);

    if (at == NULL)
        return KW_EINVAL;
    memset(at, 0xFF, rd->dev.block_size);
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
