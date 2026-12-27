/**
 * @file
 * \~english @brief kw-rtos transfer: binary data over a console in blocks that are checked and asked for again (KW_CFG_XFER).
 *           The shell command `xfer <command>` runs a command that takes a file, such as insmod, and gets its data this way; "kw
 *           send" and "kw update" are the other side. kw_diag_init() registers it. It needs KW_CFG_XFER_BLOCK bytes of the
 *           shell's stack and about 300 more.
 * \~korean  @brief kw-rtos의 콘솔 바이너리 전송 기능이다.
 *           블록 단위로 검사하고 다시 요청한다(KW_CFG_XFER). 셸 명령 `xfer <command>`는 insmod처럼 파일을 받는 명령을 실행하고 이
 *           방식으로 데이터를 받는다. 상대편은 "kw send"와 "kw update"다. kw_diag_init()에서 등록한다. 셸 스택은
 *           KW_CFG_XFER_BLOCK바이트에 약 300바이트를 더한 만큼 필요하다.
 */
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
/**
 * \~english @brief Asks the other side for the bytes [off, off + len) of its file and stores them in buf: prints `$KX,off,len`,
 *           reads one frame, checks length, offset and CRC; up to 8 attempts, a new one after 50 ms of silence.
 *           buf changes with every attempt; it holds the block only after KW_OK. KW_OK; KW_ETIMEOUT: every attempt failed;
 *           KW_EINVAL: len is 0 or above 1024, or io has no getc. Thread, and only the one that reads this stream; io->getc must
 *           block with a time-out in ticks.
 * \~korean  @brief 상대편 파일의 [off, off + len) 바이트를 요청해 buf에 저장한다.
 *           `$KX,off,len`을 출력하고 프레임 하나를 읽어 길이, 오프셋, CRC를 검사한다. 최대 8번 시도하며 50 ms 동안 응답이 없으면
 *           재시도한다. buf는 매번 바뀌며 KW_OK가 반환돼야 블록이 들어 있다. 모두 실패하면 KW_ETIMEOUT, len이 0 또는 1024
 *           초과이거나 io에 getc가 없으면 KW_EINVAL이다. 이 스트림을 읽는 스레드에서만 쓴다. io->getc는 tick 단위 타임아웃으로
 *           대기해야 한다.
 */
int kw_xfer_get(const kw_shell_io_t *io, uint32_t off, uint8_t *buf, uint32_t len);
#endif

#ifdef __cplusplus
}
#endif

#endif /* KW_XFER_H / KW_XFER_H 끝 */
