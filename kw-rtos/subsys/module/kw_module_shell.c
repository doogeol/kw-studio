/* kw-rtos modules: files (*.kwm in a file system) and shell commands (kw/kw_module.h).
 * kw-rtos 모듈 파일(파일 시스템의 *.kwm)과 셸 명령이다(kw/kw_module.h). */
#include <string.h>
#include <kw/kw_module.h>
#if KW_CFG_FS
#include <kw/boot.h>
#include <kw/kw_fs.h>
#include <kw/recovery.h>
#endif
#if KW_CFG_SHELL
#include <kw/kw_atomic.h>
#include <kw/kw_shell.h>
#endif

#if KW_CFG_FS
/* ---- modules stored as files ------------------------------------------------
 * 파일로 저장된 모듈 */
/* name: receives the name of the module, bytes 24 to 39 of the file, if the result is KW_OK; may be NULL. */
static int load_file(kw_fs_t *fs, const char *path, uint32_t flags, int argc, char *const argv[], uint32_t *key, char *name)
{
    kw_file_t file;
    kw_mod_loader_t ld;
    uint8_t buf[64];                    /* more than header and name, so that the first piece has both
                                         * 첫 조각에 헤더와 이름이 모두 들어가도록 둘을 합한 크기보다 크게 잡는다 */
    int n, r;

    if (key)
        *key = 0;
    kw_mod_reap();                      /* makes room, and closes the files of what it releases, before this file is open
                                         * 이 파일을 열기 전에 공간을 확보하고 해제할 모듈의 파일을 닫는다 */
    r = kw_fs_open(fs, &file, path, KW_FS_O_RDONLY);
    if (r != KW_OK)
        return r;
    kw_mod_load_begin(&ld);
    while ((n = kw_fs_read(&file, buf, sizeof(buf))) > 0) {
        if (name && ld.pos == 0 && n >= (int)(KW_MOD_HDR_SIZE + KW_MOD_NAME_LEN))
            memcpy(name, buf + KW_MOD_HDR_SIZE, KW_MOD_NAME_LEN);
        (void)kw_mod_load_write(&ld, buf, (uint32_t)n);
    }
    (void)kw_fs_close(&file);           /* before init(): it may use the same file system
                                         * init()에서 같은 파일 시스템을 쓸 수 있어 먼저 처리한다 */
    /* A read error abandons the load; otherwise the loader decides.
     * 읽기 오류가 나면 로드를 포기한다. 아니면 로더가 판단한다. */
    r = kw_mod_load_end(&ld, n == 0 ? flags : 0u, argc, argv);
    if (key && r == KW_ENOSYM)
        *key = ld.miss;
    return n < 0 ? n : r;
}

int kw_fs_load_module(kw_fs_t *fs, const char *path, uint32_t flags, int argc, char *const argv[], uint32_t *key)
{
    return load_file(fs, path, flags, argc, argv, key, NULL);
}

int kw_fs_load_modules(kw_fs_t *fs, const char *dir, kw_mod_report_fn report, void *ctx)
{
    kw_dir_t d;
    kw_fs_dirent_t e;
    char path[2 * LFS_NAME_MAX + 4];
    size_t dl = strlen(dir);
    int refused = 0, r;

    /* Asked for by whoever requested this start, or after several crashes in a row: what is loaded may be the reason.
     * 이번 부팅을 요청한 쪽에서 지정했거나 비정상 종료가 연달아 여러 번 발생한 경우다. 로드된 모듈이 원인일 수 있다. */
    if ((kw_boot_request_bits() & KW_BOOT_REQ_NO_MODULES) != 0u || kw_recovery_level() != KW_RECOVERY_NORMAL)
        return 0;
    r = kw_fs_opendir(fs, &d, dir);
    if (r != KW_OK)
        return r;
    while ((r = kw_fs_readdir(&d, &e)) == 1) {
        size_t len = strlen(e.name);
        const char *what = e.name;
        uint32_t key = 0;
        int error = KW_EINVAL;          /* the path is too long / 경로가 너무 길다 */

        if (e.is_dir || len < 5 || strcmp(e.name + len - 4, ".kwm") != 0)
            continue;
        if (dl < sizeof(path) && len + 2 <= sizeof(path) - dl) {
            memcpy(path, dir, dl);
            path[dl] = '/';
            memcpy(path + dl + 1, e.name, len + 1);
            what = path;
            error = kw_fs_load_module(fs, path, KW_MOD_COMMIT | KW_MOD_DETACH, 0, NULL, &key);
        }
        if (error != KW_OK) {           /* go on with the next file / 다음 파일로 넘어간다 */
            refused++;
            if (report)
                report(ctx, what, error, key);
        }
    }
    (void)kw_fs_closedir(&d);
    return r < 0 ? r : refused;
}
#endif /* KW_CFG_FS / KW_CFG_FS 조건 끝 */

#if KW_CFG_SHELL
/* ---- shell commands ---------------------------------------------------------
 * 셸 명령 */
/* The last line of a command, in the form of the other shell commands; a missing import by its key.
 * 다른 셸 명령과 같은 형식의 마지막 행이다. 누락된 가져오기 심볼은 키로 표시한다. */
static int result(kw_shell_t *sh, int r, uint32_t key)
{
    if (r == KW_OK)
        kw_shell_puts(sh, "ok\n");
    else
        kw_shell_printf(sh, "error: %s (%d)", kw_err_text(r), r);
    if (r == KW_ENOSYM)
        kw_shell_printf(sh, " import 0x%08x", key);
    if (r != KW_OK)
        kw_shell_puts(sh, "\n");
    return r;
}

static int cmd_lsmod(kw_shell_t *sh, int argc, char **argv)
{
    static const char state[][8] = { "", "live", "", "stuck", "busy" };     /* KW_MOD_STATE_xxx; EXITED has its code
         * KW_MOD_STATE_xxx 상태이며 EXITED이면 종료 코드가 있다 */
    kw_mod_status_t st[8];
    uint32_t n = kw_mod_list(st, 8), i;

    (void)argc;
    (void)argv;
    kw_shell_puts(sh, "NAME            VER TYPE   STATE   REFS ADDRESS  SIZE\n");
    for (i = 0; i < n; i++) {
        kw_shell_printf(sh, "%-15s %3u %-6s ", st[i].name, st[i].version, st[i].type == KW_MOD_APP ? "app" : "driver");
        if (st[i].state == KW_MOD_STATE_EXITED)
            kw_shell_printf(sh, "exit=%-2d", st[i].exit_code);
        else
            kw_shell_printf(sh, "%-7s", state[st[i].state]);
        kw_shell_printf(sh, " %4u %p %u\n", st[i].refs, st[i].base, st[i].size);
    }
    kw_shell_printf(sh, "%u bytes free for modules\n", kw_mod_free_bytes());
    return KW_OK;
}

static int cmd_rmmod(kw_shell_t *sh, int argc, char **argv)
{
    if (argc != 2) {
        kw_shell_puts(sh, "usage: rmmod <module>\n");
        return KW_EINVAL;
    }
    return result(sh, kw_mod_unload(argv[1]), 0);
}

/* insmod: the file follows the command line as raw bytes on the same stream. One transfer at a time in the whole system;
 * `busy` is the flag of its owner. The arguments stay in the line that the shell was given: a raw transfer does not touch
 * the line buffer.
 * insmod는 명령줄 다음에 같은 스트림으로 파일을 원시 바이트 형태로 받는다. 시스템 전체에서 한 번에 하나만 전송하며 `busy`는 그
 * 소유자의 플래그다. 원시 전송은 행 버퍼를 건드리지 않아 인자는 셸이 받은 행에 그대로 남는다. */
static struct {
    kw_atomic_t busy;
    kw_mod_loader_t ld;
    int argc;
    char *argv[KW_CFG_SHELL_ARGS];
} transfer;

static int transfer_write(void *ctx, const void *data, uint32_t len)
{
    (void)ctx;
    return kw_mod_load_write(&transfer.ld, data, len);
}

static int transfer_end(void *ctx, int complete)
{
    int r = kw_mod_load_end(&transfer.ld, complete ? KW_MOD_COMMIT | KW_MOD_DETACH : 0u, transfer.argc, transfer.argv);

    if (r == KW_ENOSYM)
        kw_shell_printf((kw_shell_t *)ctx, "unresolved import 0x%08x\n", transfer.ld.miss);
    kw_atomic_set(&transfer.busy, 0);
    return r;
}

static int cmd_insmod(kw_shell_t *sh, int argc, char **argv)
{
    uint32_t size = 0;
    const char *p = argc > 1 ? argv[1] : "";
    int i;

    for (; *p >= '0' && *p <= '9' && size < 100000000u; p++)       /* one digit more still fits / 한 자리가 더 들어간다 */
        size = size * 10u + (uint32_t)(*p - '0');
    if (*p || size < KW_MOD_HDR_SIZE + KW_MOD_NAME_LEN) {           /* not even a header and a name
         * 헤더와 이름조차 담을 수 없다 */
        kw_shell_puts(sh, "usage: insmod <file size in bytes> [argument]...\n");
        return KW_EINVAL;
    }
    if (!kw_atomic_cas(&transfer.busy, 0, 1))
        return result(sh, KW_EBUSY, 0);
    transfer.argc = argc - 2;
    for (i = 0; i < transfer.argc; i++)
        transfer.argv[i] = argv[i + 2];
    kw_mod_reap();                      /* before the first byte: the loader itself releases nothing, and does not wait
                                         * 로더 자체는 아무것도 해제하거나 기다리지 않으므로 첫 바이트 전에 처리한다 */
    kw_mod_load_begin(&transfer.ld);
    kw_shell_receive(sh, size, transfer_write, transfer_end, sh);
    return KW_OK;
}

#if KW_CFG_FS
static kw_fs_t *files;                  /* where load and run look / load와 run이 파일을 찾을 곳 */

/* load: insmod from a file; a program runs in the background. run: start a program and wait for it.
 * load는 파일에서 insmod를 수행하며 프로그램은 백그라운드로 실행한다. run은 프로그램을 시작하고 종료를 기다린다. */
static int load_or_run(kw_shell_t *sh, int argc, char **argv, uint32_t flags)
{
    char name[KW_MOD_NAME_LEN];
    uint32_t key;
    int r, code = 0;

    if (argc < 2) {
        kw_shell_printf(sh, "usage: %s <file.kwm> [argument]...\n", argv[0]);
        return KW_EINVAL;
    }
    r = load_file(files, argv[1], flags, argc - 2, argv + 2, &key, name);
    if (r != KW_OK || (flags & KW_MOD_DETACH) ||
        kw_mod_wait(name, &code, KW_FOREVER) != KW_OK)              /* a driver module: there is nothing to wait for
             * 드라이버 모듈이라 기다릴 것이 없다 */
        return result(sh, r, key);
    kw_shell_printf(sh, "%s: exit code %d\n", name, code);
    return code;
}

static int cmd_load(kw_shell_t *sh, int argc, char **argv)
{
    return load_or_run(sh, argc, argv, KW_MOD_COMMIT | KW_MOD_DETACH);
}

static int cmd_run(kw_shell_t *sh, int argc, char **argv)
{
    return load_or_run(sh, argc, argv, KW_MOD_COMMIT);
}
#endif

static kw_shell_cmd_t cmds[] = {
    { "lsmod",  "list loaded modules",                         cmd_lsmod,  NULL },
    { "insmod", "<size> [arg]...  receive and load a module",  cmd_insmod, NULL },
    { "rmmod",  "<module>  unload a module / stop a program",  cmd_rmmod,  NULL },
#if KW_CFG_FS
    { "load",   "<file.kwm> [arg]...  insmod from a file",     cmd_load,   NULL },
    { "run",    "<file.kwm> [arg]...  run a program and wait", cmd_run,    NULL },
#endif
};

int kw_mod_shell_init(struct kw_fs *fs)
{
    static uint8_t have;                /* commands that earlier calls have registered / 이전 호출에서 등록한 명령 */
    uint32_t n = sizeof(cmds) / sizeof(cmds[0]);
    int r = KW_OK;

#if KW_CFG_FS
    if (fs)
        files = fs;
    else if (!files)
        n -= 2u;                        /* no `load` and no `run` yet / 아직 `load`와 `run`이 없다 */
#else
    (void)fs;
#endif
    while (have < n && (r = kw_shell_register(&cmds[have])) == KW_OK)
        have++;
    return r;
}
#endif /* KW_CFG_SHELL / KW_CFG_SHELL 조건 끝 */
