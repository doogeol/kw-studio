/* Private to component diag: the start of every part and the handlers of the shell commands. A part supplies its own functions
 * in its own source; what belongs to an option that is 0 is an empty function here.
 * diag 구성 요소 내부에서만 쓰는 각 기능의 시작 함수와 셸 명령 핸들러다. 각 기능은 자체 소스에서 함수를 제공한다. 옵션이 0인
 * 기능은 여기서 빈 함수로 정의한다. */
#ifndef KW_DIAG_PRIVATE_H
#define KW_DIAG_PRIVATE_H

#include <kw/kw_config.h>
#include <kw/diag.h>

/* ---- start: called once by kw_diag_init(), in this order. Boot, core 0 -----------------------------
 * kw_diag_init()이 부팅 중 코어 0에서 이 순서로 한 번씩 호출한다 */
#if KW_CFG_CRASH_RECORD
/* kw_crash.c: the reset reason, then kw_crash_boot().
 * kw_crash.c에서 리셋 원인을 확인한 뒤 kw_crash_boot()를 호출한다. */
void kw_diag_crash_init(void);
/* kw_crash.c: abnormal starts in a row before this run, whether it has written a record by now or not. Any context.
 * kw_crash.c에서 이번 실행 전까지 연속으로 비정상 시작한 횟수를 제공한다. 이번 실행에서 이미 기록을 썼는지와 무관하다. 모든
 * 환경에서 호출할 수 있다. */
uint32_t kw_diag_crash_starts(void);
#else
static inline void kw_diag_crash_init(void) { }
#endif
#if KW_CFG_RECOVERY
/* kw_recovery.c: the level of this run, from kw_diag_crash_starts().
 * kw_recovery.c에서 kw_diag_crash_starts()로 정한 이번 실행의 복구 단계다. */
void kw_diag_recovery_init(void);
#else
static inline void kw_diag_recovery_init(void) { }
#endif
#if KW_CFG_LOG_LEVEL > 0
/* kw_log.c: the ring, the start marker with the reset reason, the run-time level.
 * kw_log.c에서 링 버퍼, 리셋 원인이 담긴 시작 표식, 런타임 로그 수준을 설정한다. */
void kw_diag_log_init(void);
#else
static inline void kw_diag_log_init(void) { }
#endif
#if KW_CFG_LOG_LEVEL > 0 && KW_CFG_LOG_KEEP
/* kw_log.c: writes the ring from the data cache to RAM, for a reset that the firmware does not make itself: kw_arch_reset()
 * does it for the whole cache. Without a lock: any context, fault handlers included.
 * kw_log.c에서 펌웨어가 직접 요청하지 않은 리셋에 대비해 링 버퍼를 데이터 캐시에서 RAM으로 쓴다. kw_arch_reset()은 캐시 전체에
 * 대해 처리한다. 잠금을 잡지 않아 결함 핸들러를 포함한 모든 환경에서 호출할 수 있다. */
void kw_diag_log_sync(void);
#else
static inline void kw_diag_log_sync(void) { }
#endif
#if KW_CFG_DIAG_SHELL
/* kw_diag_shell.c: registers the commands below.
 * kw_diag_shell.c에서 아래 명령을 등록한다. */
void kw_diag_shell_init(void);
#else
static inline void kw_diag_shell_init(void) { }
#endif
#if KW_CFG_XFER
/* kw_xfer.c: registers the command xfer.
 * kw_xfer.c에서 xfer 명령을 등록한다. */
void kw_diag_xfer_init(void);
#else
static inline void kw_diag_xfer_init(void) { }
#endif

#if KW_CFG_SUPERVISE
/* kw_sup.c: entry `i` of the table of clients, 0..KW_CFG_SUP_CLIENTS - 1, for the command status: its name, or NULL if the entry
 * is free. *period and *left, in runs of the timer of supervision: its time-out, and what is left of it. Thread.
 * kw_sup.c에서 status 명령용으로 클라이언트 테이블의 `i`번 항목(0..KW_CFG_SUP_CLIENTS - 1)을 조회한다. 이름을 반환하며 빈
 * 항목이면 NULL이다. *period와 *left는 감시 타이머 실행 횟수 단위의 타임아웃과 남은 시간이다. 스레드에서 호출한다. */
const char *kw_diag_sup_client(uint32_t i, uint32_t *period, uint32_t *left);
#endif

/* ---- shell commands: a kw_shell_fn each, in the source of the part. Thread of the shell ------------
 * 셸 명령마다 각 기능 소스에 kw_shell_fn 하나를 두며 셸 스레드에서 실행한다 */
#if KW_CFG_DIAG_SHELL
#include <kw/kw_shell.h>
/* kw_ident.c: version, one $KV line.
 * kw_ident.c의 version은 $KV 한 줄을 출력한다. */
int kw_diag_cmd_version(kw_shell_t *sh, int argc, char **argv);
/* kw_status.c: status, the $KV, $KS and $KN lines.
 * kw_status.c의 status는 $KV, $KS, $KN 행을 출력한다. */
int kw_diag_cmd_status(kw_shell_t *sh, int argc, char **argv);
#if KW_CFG_LOG_LEVEL > 0
/* kw_log.c: log, the records that are still there; log <0..4>, the run-time level.
 * kw_log.c의 log는 남은 기록을 출력하고 log <0..4>는 런타임 로그 수준을 설정한다. */
int kw_diag_cmd_log(kw_shell_t *sh, int argc, char **argv);
#endif
#if KW_CFG_CRASH_RECORD
/* kw_crash.c: crash, the record as $KC lines, KW_ENOENT without one; crash clear.
 * kw_crash.c의 crash는 기록을 $KC 행으로 출력하고 기록이 없으면 KW_ENOENT를 반환한다. crash clear도 제공한다. */
int kw_diag_cmd_crash(kw_shell_t *sh, int argc, char **argv);
#endif
#endif

#endif /* KW_DIAG_PRIVATE_H / KW_DIAG_PRIVATE_H 끝 */
