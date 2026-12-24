/* The checked transfer (kw/xfer.h) and the command xfer. STAND-IN: the transfer is refused and the command is not registered. */
#include "diag.h"
#include <kw/kw_err.h>
#include <kw/xfer.h>

void kw_diag_xfer_init(void) { }

int kw_xfer_get(const kw_shell_io_t *io, uint32_t off, uint8_t *buf, uint32_t len)
{
    (void)io;
    (void)off;
    (void)buf;
    (void)len;
    return KW_ENOTSUP;
}
