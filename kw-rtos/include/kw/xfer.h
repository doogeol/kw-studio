/* kw-rtos transfer: binary data over a console in blocks that are checked and asked for again (KW_CFG_XFER). The shell command
 * `xfer <command>` runs a command that takes a file, such as insmod, and gets its data this way; "kw send" and "kw update" are
 * the other side. kw_diag_init() registers it. It needs KW_CFG_XFER_BLOCK bytes of the shell's stack and about 200 more. */
#ifndef KW_XFER_H
#define KW_XFER_H

#include <stdint.h>
#include <kw/kw_config.h>
#if KW_CFG_XFER
#include <kw/kw_shell.h>
#endif

#ifdef __cplusplus
extern "C" {
#endif

#if KW_CFG_XFER
/* Asks the other side for the bytes [off, off + len) of its file and stores them in buf: prints `$KX,off,len`, reads one
 * frame, checks length, offset and CRC; up to 8 attempts, a new one after 50 ms of silence. buf changes with every attempt; it
 * holds the block only after KW_OK. KW_OK; KW_ETIMEOUT: every attempt failed; KW_EINVAL: len is 0 or above 1024, or io has no
 * getc. Thread, and only the one that reads this stream; io->getc must block with a time-out in ticks. */
int kw_xfer_get(const kw_shell_io_t *io, uint32_t off, uint8_t *buf, uint32_t len);
#endif

#ifdef __cplusplus
}
#endif

#endif /* KW_XFER_H */
