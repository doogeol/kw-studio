/* kw-rtos file system add-ons: loading modules from files, and shell
 * commands (ls, cat, rm, mv, mkdir, df, put, load). */
#include <string.h>
#include "kw/kw_fs.h"
#include "kw/kw_module.h"
#include "kw/kw_shell.h"

/* ---- modules stored as files ------------------------------------------- */
int kw_fs_load_module(kw_fs_t *fs, const char *path, void *arg)
{
    kw_file_t file;
    kw_mod_loader_t ld;
    uint8_t buf[64];
    int r, n = 0;

    r = kw_fs_open(fs, &file, path, KW_FS_O_RDONLY);
    if (r == KW_OK) {
        kw_mod_load_begin(&ld);
        while ((n = kw_fs_read(&file, buf, sizeof(buf))) > 0)
            (void)kw_mod_load_write(&ld, buf, (uint32_t)n);
        (void)kw_fs_close(&file);
        /* A read error abandons the load; otherwise the loader decides. */
        r = kw_mod_load_end(&ld, n == 0, arg);
        if (n < 0)
            r = n;
    }
    return r;
}

int kw_fs_load_modules(kw_fs_t *fs, const char *dir)
{
    kw_dir_t d;
    kw_fs_dirent_t e;
    char path[2 * LFS_NAME_MAX + 4];
    int loaded = 0, r = kw_fs_opendir(fs, &d, dir);

    if (r)
        return r;
    while (kw_fs_readdir(&d, &e) == 1) {
        size_t len = strlen(e.name), dl = strlen(dir);
        if (e.is_dir || len < 5 || strcmp(e.name + len - 4, ".kwm") != 0 ||
            dl + len + 2 > sizeof(path))
            continue;
        memcpy(path, dir, dl);
        path[dl] = '/';
        memcpy(path + dl + 1, e.name, len + 1);
        if (kw_fs_load_module(fs, path, NULL) == KW_OK)
            loaded++;
    }
    (void)kw_fs_closedir(&d);
    return loaded;
}

/* ---- shell commands ---------------------------------------------------- */
static kw_fs_t *sh_fs;
static kw_file_t put_file;          /* one upload at a time */
static uint8_t put_busy;

static int fail(kw_shell_t *sh, int r)
{
    static const char *const text[] = { "no such file or directory",
                                        "no space left", "I/O error" };
    const char *msg = "failed";
    if (r <= KW_ENOENT && r >= KW_EIO)
        msg = text[KW_ENOENT - r];
    else if (r == KW_EEXIST)
        msg = "already exists";
    else if (r == KW_EINVAL)
        msg = "invalid path";
    else if (r == KW_EBUSY)
        msg = "directory not empty";
    else if (r == KW_ENOEXEC)
        msg = "not a valid module";
    else if (r == KW_EVERSION)
        msg = "module built for another kernel image";
    else if (r == KW_ENOMEM)
        msg = "out of memory";
    kw_shell_printf(sh, "error: %s (%d)\n", msg, r);
    return r;
}

static int done(kw_shell_t *sh, int r)
{
    if (r < 0)
        return fail(sh, r);
    kw_shell_puts(sh, "ok\n");
    return KW_OK;
}

static int cmd_ls(kw_shell_t *sh, int argc, char **argv)
{
    kw_dir_t d;
    kw_fs_dirent_t e;
    int r = kw_fs_opendir(sh_fs, &d, argc > 1 ? argv[1] : "/");

    if (r)
        return fail(sh, r);
    while ((r = kw_fs_readdir(&d, &e)) == 1) {
        if (e.is_dir)
            kw_shell_printf(sh, "%10s %s/\n", "<dir>", e.name);
        else
            kw_shell_printf(sh, "%10u %s\n", e.size, e.name);
    }
    (void)kw_fs_closedir(&d);
    return r < 0 ? fail(sh, r) : KW_OK;
}

static int cmd_cat(kw_shell_t *sh, int argc, char **argv)
{
    kw_file_t f;
    uint8_t buf[32];
    int r, n, i;

    if (argc != 2) {
        kw_shell_puts(sh, "usage: cat <file>\n");
        return KW_EINVAL;
    }
    r = kw_fs_open(sh_fs, &f, argv[1], KW_FS_O_RDONLY);
    if (r)
        return fail(sh, r);
    while ((n = kw_fs_read(&f, buf, sizeof(buf))) > 0)
        for (i = 0; i < n; i++)
            kw_shell_printf(sh, "%c", buf[i]);
    (void)kw_fs_close(&f);
    return n < 0 ? fail(sh, n) : KW_OK;
}

static int cmd_rm(kw_shell_t *sh, int argc, char **argv)
{
    if (argc != 2) {
        kw_shell_puts(sh, "usage: rm <file or empty directory>\n");
        return KW_EINVAL;
    }
    return done(sh, kw_fs_remove(sh_fs, argv[1]));
}

static int cmd_mv(kw_shell_t *sh, int argc, char **argv)
{
    if (argc != 3) {
        kw_shell_puts(sh, "usage: mv <from> <to>\n");
        return KW_EINVAL;
    }
    return done(sh, kw_fs_rename(sh_fs, argv[1], argv[2]));
}

static int cmd_mkdir(kw_shell_t *sh, int argc, char **argv)
{
    if (argc != 2) {
        kw_shell_puts(sh, "usage: mkdir <directory>\n");
        return KW_EINVAL;
    }
    return done(sh, kw_fs_mkdir(sh_fs, argv[1]));
}

static int cmd_df(kw_shell_t *sh, int argc, char **argv)
{
    uint32_t used = 0, total = 0, bs;
    int r = kw_fs_usage(sh_fs, &used, &total);

    (void)argc;
    (void)argv;
    if (r)
        return fail(sh, r);
    bs = sh_fs->dev->block_size;
    kw_shell_printf(sh, "%u of %u bytes used (%u of %u blocks of %u)\n",
                    used * bs, total * bs, used, total, bs);
    return KW_OK;
}

static int put_write(void *ctx, const void *data, uint32_t len)
{
    int *err = (int *)ctx;
    int r;
    if (*err)
        return *err;                /* keep consuming the rest of the upload */
    r = kw_fs_write(&put_file, data, len);
    if (r < 0)
        *err = r;
    return r;
}

static int put_end(void *ctx, int complete)
{
    int *err = (int *)ctx;
    int r = kw_fs_close(&put_file);     /* commits the file */
    put_busy = 0;
    if (!complete)
        return KW_ETIMEOUT;
    return *err ? *err : r;
}

/* Upload: the file content follows the command line as raw bytes. Until
 * the last byte is in, the old version of the file stays in place. */
static int cmd_put(kw_shell_t *sh, int argc, char **argv)
{
    static int err;
    uint32_t size = 0;
    const char *p;
    int r;

    for (p = argc == 3 ? argv[2] : ""; *p >= '0' && *p <= '9'; p++)
        size = size * 10 + (uint32_t)(*p - '0');
    if (argc != 3 || *p || !size) {
        kw_shell_puts(sh, "usage: put <file> <size in bytes>\n");
        return KW_EINVAL;
    }
    if (put_busy)
        return fail(sh, KW_EBUSY);
    r = kw_fs_open(sh_fs, &put_file, argv[1], KW_FS_O_WRONLY | KW_FS_O_CREAT | KW_FS_O_TRUNC);
    if (r)
        return fail(sh, r);
    put_busy = 1;
    err = 0;
    kw_shell_receive(sh, size, put_write, put_end, &err);
    return KW_OK;
}

static int cmd_load(kw_shell_t *sh, int argc, char **argv)
{
    uint32_t arg = 0;
    const char *p;

    if (argc < 2 || argc > 3) {
        kw_shell_puts(sh, "usage: load <file.kwm> [app argument]\n");
        return KW_EINVAL;
    }
    for (p = argc == 3 ? argv[2] : ""; *p >= '0' && *p <= '9'; p++)
        arg = arg * 10 + (uint32_t)(*p - '0');
    return done(sh, kw_fs_load_module(sh_fs, argv[1], (void *)(uintptr_t)arg));
}

static kw_shell_cmd_t fs_cmds[] = {
    { "ls",    "[dir]  list files",                          cmd_ls,    NULL },
    { "cat",   "<file>  print a file",                       cmd_cat,   NULL },
    { "rm",    "<path>  delete a file or empty directory",   cmd_rm,    NULL },
    { "mv",    "<from> <to>  rename",                        cmd_mv,    NULL },
    { "mkdir", "<dir>  create a directory",                  cmd_mkdir, NULL },
    { "df",    "file system usage",                          cmd_df,    NULL },
    { "put",   "<file> <size>  receive a file",              cmd_put,   NULL },
    { "load",  "<file.kwm> [arg]  insmod / run from a file", cmd_load,  NULL },
};

int kw_fs_shell_init(kw_fs_t *fs)
{
    uint32_t i;
    if (!fs)
        return KW_EINVAL;
    if (!sh_fs)
        for (i = 0; i < sizeof(fs_cmds) / sizeof(fs_cmds[0]); i++)
            (void)kw_shell_register(&fs_cmds[i]);
    sh_fs = fs;
    return KW_OK;
}
