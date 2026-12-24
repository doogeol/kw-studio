/* kw-rtos: the shell commands boot and update (kw/update.h). They print what the information block and the slots say and hand
 * everything else to the updater, which alone decides what may be written. */
#include <kw/kw_config.h>
#if !KW_CFG_UPDATE_SHELL
#error "kw_update_shell.c: KW_CFG_UPDATE_SHELL is 0; name the component boot with that option set"
#endif
#include <string.h>
#include <kw/boot.h>
#include <kw/kw_shell.h>
#include <kw/update.h>
#if KW_CFG_FS
#include <kw/kw_fs.h>
#endif

#define HEAD 512u       /* what kw_update_write() checks before it changes the slot */

/* The upload that is running. It belongs to one shell until put_finish(), longer than kw_update_begin() keeps others out: an
 * error ends the update at once, but the rest of that file still arrives. */
static struct {
    struct kw_update u;
    kw_shell_t *sh;     /* the owner; NULL: nobody */
    uint32_t size;
    int err;            /* the first one; the rest of the bytes is dropped */
} put;

/* Texts stand behind each other, a zero byte after each, because a table of pointers costs 4 bytes per text. */
static const char *nth(const char *texts, uint32_t n)
{
    while (n-- != 0u)
        texts += strlen(texts) + 1u;
    return texts;
}
/* Entry n of `count` texts, "?" for a number that has none: the block comes from a stage that may be newer than this image. */
static const char *name_of(const char *texts, uint32_t count, uint32_t n)
{
    return n < count ? nth(texts, n) : "?";
}

/* A code of the boot contract, 2.3: 0x00 to 0x02, 0x10 to 0x1B, 0x20 to 0x22. */
static const char *reject_name(uint32_t code)
{
    uint32_t n = code >= 0x20u ? code - 0x20u + 15u : code >= 0x10u && code < 0x1Cu ? code - 0x10u + 3u : code < 3u ? code : 99u;

    return name_of("not examined\0started\0good, not needed\0read\0magic\0header version\0header CRC\0type\0required features\0"
                   "CPU kind\0identity\0range\0ROM version\0BL1 version\0rollback\0read payload\0payload CRC\0signature", 18, n);
}

static int done(kw_shell_t *sh, int r)
{
    if (r == KW_OK)
        kw_shell_puts(sh, "ok\n");
    else
        kw_shell_printf(sh, "error: %s (%d)\n", kw_err_text(r), r);
    return r;
}

/* A decimal number up to `max`, or -1. */
static int32_t number(const char *s, uint32_t max)
{
    uint32_t v = 0;

    if (*s == 0)
        return -1;
    for (; *s != 0; s++) {
        if (*s < '0' || *s > '9')
            return -1;
        v = v * 10u + (uint32_t)(*s - '0');
        if (v > max)
            return -1;
    }
    return (int32_t)v;
}

static int cmd_boot(kw_shell_t *sh, int argc, char **argv)
{
    const struct kw_boot_info *b = kw_boot_info();
    uint32_t i;

    (void)argc;
    (void)argv;
    if (b == NULL) {
        kw_shell_puts(sh, "no information block\n");
        return KW_ENOENT;
    }
    if (b->bl1_how != KW_BOOT_HOW_NONE)
        kw_shell_printf(sh, "path   BL1 v%u\n", b->bl1_version);
    else
        kw_shell_puts(sh, "path   direct\n");
    kw_shell_printf(sh, "medium %s\nreset  %s\n", name_of("?\0eMMC boot areas\0eMMC user area\0SPI NOR\0stream", 5, b->medium),
                    name_of("unknown\0power\0pin\0watchdog\0software\0lockup\0brownout", 7, b->reset));
    kw_shell_printf(sh, "rom    chip 0x%04x v%u, %u cores\nclock  %u Hz\nflags ", b->rom >> 16, b->rom & 0xFFFFu, b->cores,
                    b->clk_hz);
    for (i = 0; i < 6u; i++)
        if ((b->flags >> i & 1u) != 0u)
            kw_shell_printf(sh, " %s", nth("request\0recovery\0watchdog\0bl1-signed\0fw-signed\0clock", i));
    kw_shell_puts(sh, "\n");
    for (i = 1; i <= 4u; i++) {
        uint32_t code = b->reject[i - 1u];

        kw_shell_printf(sh, "slot %u %s (0x%02x)", i, reject_name(code), code);
        if (i == b->bl1_slot || i == b->fw_slot)
            kw_shell_printf(sh, ", %s", name_of("?\0confirmed\0trial\0last resort\0stream", 5, i <= 2u ? b->bl1_how : b->fw_how));
        kw_shell_puts(sh, "\n");
    }
    return KW_OK;
}

/* Tools read these lines: their form is fixed (doc/boot.md). */
static int status(kw_shell_t *sh)
{
    struct kw_update_slot s;
    uint32_t i;
    int r;

    for (i = 1; i <= 4u; i++) {
        r = kw_update_slot(i, &s);
        if (r == KW_ENODEV && i <= 2u)
            continue;                                       /* a board without this BL1 slot; the firmware slots tell the rest */
        if (r != KW_OK)
            return done(sh, r);
        kw_shell_printf(sh, "%u %s %s v%u %u%s\n", i, i <= 2u ? "bl1" : "fw",
                        nth("empty\0invalid\0new\0pending\0tried\0confirmed", s.state), s.version, s.payload_size,
                        s.running ? " running" : "");
    }
    return KW_OK;
}

static int put_write(void *ctx, const void *data, uint32_t len)
{
    (void)ctx;
    if (put.err == KW_OK)
        put.err = kw_update_write(&put.u, data, len);
    return put.err;
}

/* The end of the upload `put`: its result. */
static int put_finish(int complete)
{
    int r = put.err;

    if (put.err == KW_ENOEXEC)
        kw_shell_printf(put.sh, "refused: %s (0x%02x)\n", reject_name(put.u.reject), put.u.reject);
    if (put.err == KW_EVERSION)
        kw_shell_puts(put.sh, "refused: version, BL1 version or rollback level\n");
    if (complete && r == KW_OK)
        r = kw_update_finish(&put.u);
    else
        kw_update_abort(&put.u);                            /* without effect behind an error of the updater */
    put.sh = NULL;
    return r;
}

static int put_end(void *ctx, int complete)
{
    (void)ctx;
    if (complete && put.err == KW_OK && put.u.pos == HEAD) {
        /* The header is good and the slot is erased: only now may the rest come. */
        if (put.u.total == put.size) {
            kw_shell_receive_step(put.sh, put.size - HEAD, put_write, put_end, NULL);
            return KW_OK;
        }
        put.err = KW_EINVAL;                                /* not the size that the header gives */
    }
    return put_finish(complete);
}

#if KW_CFG_FS
static kw_fs_t *files;
static kw_file_t source;

static int put_file(kw_shell_t *sh, const char *path)
{
    uint8_t part[64];
    int n = 0;

    put.err = kw_fs_open(files, &source, path, KW_FS_O_RDONLY);
    if (put.err == KW_OK) {
        while (put.err == KW_OK && (n = kw_fs_read(&source, part, sizeof part)) > 0)
            (void)put_write(NULL, part, (uint32_t)n);
        (void)kw_fs_close(&source);
        if (n < 0)
            put.err = n;
    }
    return done(sh, put_finish(1));
}
#endif

/* update put bl1|fw <size> [down] [force], update file bl1|fw <path> [down] [force]. NOT_THAT: other words */
#define NOT_THAT 1
static int install(kw_shell_t *sh, int argc, char **argv, int from_file)
{
    uint32_t type = strcmp(argv[2], "bl1") == 0 ? KW_UPDATE_BL1 : strcmp(argv[2], "fw") == 0 ? KW_UPDATE_FIRMWARE : 0u, flags = 0;
    int32_t size = from_file ? 0 : number(argv[3], 0x100000u);
    int i, r;

    if (type == 0u || (!from_file && size <= (int32_t)HEAD))
        return NOT_THAT;
    for (i = 4; i < argc; i++) {
        if (strcmp(argv[i], "down") == 0)
            flags |= KW_UPDATE_F_DOWNGRADE;
        else if (strcmp(argv[i], "force") == 0)
            flags |= KW_UPDATE_F_FORCE;
        else
            return NOT_THAT;
    }
    r = kw_update_begin(&put.u, type, flags);
    /* Asked behind kw_update_begin(), which lets one thread in at a time. Nothing is on the medium yet. */
    if (r == KW_OK && put.sh != NULL) {
        kw_update_abort(&put.u);
        r = KW_EBUSY;
    }
    if (r != KW_OK)
        return done(sh, r);
    put.sh = sh;
    put.err = KW_OK;
#if KW_CFG_FS
    if (from_file)
        return put_file(sh, argv[3]);
#endif
    put.size = (uint32_t)size;
    kw_shell_receive_step(sh, HEAD, put_write, put_end, NULL);
    return KW_OK;
}

static int cmd_update(kw_shell_t *sh, int argc, char **argv)
{
    const char *what = argc > 1 ? argv[1] : "";
    int32_t slot = argc > 2 ? number(argv[2], 255u) : -1, seconds = argc > 3 ? number(argv[3], 100000u) : 0;
    int r = NOT_THAT;

    if (argc == 2 && strcmp(what, "status") == 0)
        return status(sh);
    if (argc == 2 && strcmp(what, "confirm") == 0)
        return done(sh, kw_update_confirm());
    if (argc == 2 && strcmp(what, "mirror") == 0)
        return done(sh, kw_update_mirror_bl1());
    if (argc == 3 && slot >= 0 && strcmp(what, "revoke") == 0)
        return done(sh, kw_update_revoke((uint32_t)slot));
    if ((argc == 3 || argc == 4) && slot >= 0 && seconds >= 0 && strcmp(what, "trial") == 0)
        return done(sh, kw_update_trial((uint32_t)slot, (uint32_t)seconds));     /* returns only with an error */
    if (argc >= 4 && strcmp(what, "put") == 0)
        r = install(sh, argc, argv, 0);
#if KW_CFG_FS
    if (argc >= 4 && files != NULL && strcmp(what, "file") == 0)
        r = install(sh, argc, argv, 1);
#endif
    if (r != NOT_THAT)
        return r;
    kw_shell_puts(sh, "usage: update status | put bl1|fw <size> [down] [force] | trial <slot> [seconds] | confirm | mirror | "
                      "revoke <slot>\n");
#if KW_CFG_FS
    kw_shell_puts(sh, "       update file bl1|fw <path> [down] [force]\n");
#endif
    return KW_EINVAL;
}

static kw_shell_cmd_t cmds[] = {
    { "boot",   "how this firmware was started",      cmd_boot,   NULL },
    { "update", "firmware update; alone: its words",  cmd_update, NULL },
};

int kw_update_shell_init(struct kw_fs *fs)
{
    int r = kw_shell_register(&cmds[0]);

#if KW_CFG_FS
    files = fs;
#else
    (void)fs;
#endif
    return r != KW_OK ? r : kw_shell_register(&cmds[1]);
}
