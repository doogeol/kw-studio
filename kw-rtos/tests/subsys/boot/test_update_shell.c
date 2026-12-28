/* Host test of the shell commands boot and update: the real shell with its loop, the real updater, the medium of the other
 * update tests, and a sender at the other end of the line. The updater is compiled into this file for its variables.
 * 셸 명령 boot와 update의 호스트 테스트다. 실제 셸과 실행 루프, 실제 업데이터, 다른 업데이트 테스트의 매체, 통신선 반대편의
 * 송신기를 쓴다. 업데이터 변수에 접근할 수 있도록 이 파일에 함께 컴파일한다. */
#include <stdlib.h>
#include "update_world.h"
#include "vectors.h"
#include <kw/kw_module.h>
#include <kw/kw_shell.h>
#if KW_CFG_FS
#include <kw/kw_fs.h>
#endif

#define kw_part_read  t_read
#define kw_part_write t_write
#define kw_part_erase t_erase
#define kw_part_sync  t_sync
#include "../../../subsys/boot/kw_update.c"

static jmp_buf out_of_it;                           /* a reset (1), or nothing left to type (2)
                                                     * 리셋(1) 또는 더 입력할 내용 없음(2) */
static uint8_t before[0x70000];

void kw_arch_reset(void) { longjmp(out_of_it, 1); }
void kw_fatal_hook(int code, kw_thread_t *thread)
{
    printf("fatal %d\n", code);
    (void)thread;
    exit(1);
}

/* ---- what the shell needs of the kernel, beside the stub ----
 * 스텁 외에 셸이 커널에서 필요로 하는 기능 */
static void (*shell_loop)(void *);
int kw_thread_create(kw_thread_t *t, const char *name, void (*entry)(void *), void *arg, void *stack, uint32_t size, uint8_t prio,
                     uint32_t affinity)
{
    (void)t; (void)name; (void)arg; (void)stack; (void)size; (void)prio; (void)affinity;
    shell_loop = entry;
    return KW_OK;
}
uint32_t kw_thread_list(kw_thread_info_t *buf, uint32_t max) { (void)buf; (void)max; return 0; }
int kw_thread_abort(kw_thread_t *t) { (void)t; return KW_EINVAL; }
int kw_thread_suspend(kw_thread_t *t) { (void)t; return KW_EINVAL; }
int kw_thread_resume(kw_thread_t *t) { (void)t; return KW_EINVAL; }
int kw_thread_set_priority(kw_thread_t *t, uint8_t prio) { (void)t; (void)prio; return KW_EINVAL; }
int kw_thread_set_affinity(kw_thread_t *t, uint32_t affinity) { (void)t; (void)affinity; return KW_EINVAL; }
uint32_t kw_thread_scan_range(uintptr_t lo, uintptr_t hi, uint32_t flags) { (void)lo; (void)hi; (void)flags; return 0; }
int kw_mod_ref(const void *addr, int delta) { (void)addr; (void)delta; return KW_EINVAL; }      /* part of the firmware
     * 펌웨어의 일부 */
void kw_mod_reap(void) { }
uint64_t kw_uptime_ms(void) { return 0; }
void kw_busy_wait(uint32_t usec) { (void)usec; }
int kw_core_get_info(uint32_t core, kw_core_info_t *info) { (void)core; (void)info; return KW_EINVAL; }

/* ---- the line ----
 * 통신선 */
static kw_shell_t sh;
static uint8_t in[2u * FILE_MAX];
static uint32_t in_len, in_at;
static char out[8192];
static uint32_t out_len;
/* The sender.
 * 송신기. */
static enum { NONE, GOOD, LOSES_A_BYTE, DOES_NOT_WAIT, DEVICE_FAILS } sender;
static uint32_t prompts, served, silences, changed_at_prompt[4];

static void type(const void *data, uint32_t len)
{
    memcpy(in + in_len, data, len);
    in_len += len;
}
/* The input is used up. A sender that waits sees the prompt now and sends that part of the file; never before the shell has
 * asked for it.
 * 입력을 다 썼다. 대기 중인 송신기는 이때 프롬프트를 보고 해당 파일 부분을 보낸다. 셸이 요청하기 전에는 절대 보내지 않는다. */
static void more(void)
{
    const char *p = out;
    uint32_t n = 0;

    in_len = in_at = 0;
    while ((p = strstr(p, "\r\n>")) != NULL) {
        p += 3;
        if (++n <= prompts)
            continue;
        prompts = n;
        CHECK(n <= 2u);
        if (n > 2u || sender == NONE || sender == DOES_NOT_WAIT)
            return;
        changed_at_prompt[n] = changes(0);
        CHECK(strtoul(p, NULL, 10) == (n == 1u ? 512u : file_len - 512u));
        if (n == 1u) {
            type(file, 512);
        } else {
            if (sender == DEVICE_FAILS)
                kw_storage[0]->state->state = KW_DEV_FAILED;
            type(file + 512, file_len - 512u - (sender == LOSES_A_BYTE));
            if (sender == DEVICE_FAILS)
                type("boot\r", 5);
        }
        served = n;
    }
}
static int line_getc(void *ctx, uint32_t timeout)
{
    (void)ctx;
    if (in_at == in_len && timeout != KW_MS(20))        /* that time is too short for the sender to answer in
                                                         * 송신기가 응답하기에는 시간이 너무 짧다 */
        more();
    if (in_at < in_len)
        return in[in_at++];
    if (timeout == KW_FOREVER)
        longjmp(out_of_it, 2);
    silences += timeout == KW_MS(3000);
    CHECK(timeout == KW_MS(3000) || timeout == KW_MS(20));
    return -1;
}
/* The member `read` of a stream: from 1 to `len` bytes, each time another number.
 * 스트림의 `read` 멤버로 1부터 `len`바이트까지 매번 다른 양을 읽는다. */
static uint32_t longest, together;                  /* the most bytes asked for, and given, at once
                                                     * 한 번에 요청한 최대 바이트 수와 전달한 최대 바이트 수 */
static int line_read(void *ctx, void *buf, uint32_t len, uint32_t timeout)
{
    uint8_t *to = buf;
    uint32_t n = 0, most = 1u + in_at % 41u;
    int c;

    CHECK(len != 0u && timeout == KW_MS(3000));
    longest = len > longest ? len : longest;
    while (n < len && n < most && (n == 0u || in_at < in_len)) {
        c = line_getc(ctx, timeout);
        if (c < 0)
            return c;
        to[n++] = (uint8_t)c;
    }
    together = n > together ? n : together;
    return (int)n;
}
static void line_putc(void *ctx, char c)
{
    (void)ctx;
    if (out_len < sizeof out - 1u)
        out[out_len++] = c;
    out[out_len] = 0;
}
static const kw_shell_io_t io = { .getc = line_getc, .putc = line_putc };
/* Types `text` as it is; returns when the shell waits for the next command: 2, or 1 if it has reset the chip.
 * `text`를 그대로 입력한다. 셸이 다음 명령을 기다리면 2를, 칩을 리셋했으면 1을 반환한다. */
static int run(const char *text)
{
    static int r;

    out_len = prompts = served = silences = in_at = in_len = ncalls = 0;
    out[0] = 0;
    type(text, (uint32_t)strlen(text));
    if (sender == DOES_NOT_WAIT)
        type(file, file_len);
    r = setjmp(out_of_it);
    if (r == 0)
        shell_loop(&sh);
    if (r == 1)
        kw_shell_init(&sh, &io);                    /* its variables after a reset / 리셋 후 변수 상태 */
    return r;
}
/* One command: what it printed is `want`, between the echo of the line and the next prompt.
 * 명령 하나를 실행한다. 입력 줄이 그대로 출력된 뒤부터 다음 프롬프트 전까지 출력된 내용은 `want`다. */
static int says(const char *line, const char *want)
{
    static char all[8192], given[128];

    snprintf(given, sizeof given, "%s\r", line);
    snprintf(all, sizeof all, "%s\r\n%skw> ", line, want);
    if (run(given) == 2 && strcmp(out, all) == 0)
        return 1;
    printf("  got  [%s]\n  want [%s]\n", out, all);
    return 0;
}
/* The last line before the prompt.
 * 프롬프트 직전의 마지막 줄. */
static int ends(const char *want)
{
    static char all[256];

    snprintf(all, sizeof all, "\r\n%s\r\nkw> ", want);
    if (out_len >= strlen(all) && strcmp(out + out_len - strlen(all), all) == 0)
        return 1;
    printf("  got  [%s]\n  want at the end [%s]\n", out, all);
    return 0;
}

/* ---- starts ----
 * 시동 */
static void start(uint32_t reason, uint32_t slot)
{
    CHECK(loaders(reason) == slot);
    memset(&upd, 0, sizeof upd);
    kw_mutex_init(&lock);
    CHECK(kw_boot_init() == KW_OK && kw_update_init() == KW_OK);
}
static void fresh(void)
{
    blank();
    place(1, 3, CONFIRM);
    place(2, 2, CONFIRM);
    place(3, 10, CONFIRM);
    place(4, 9, CONFIRM);
    boot_stub_power_on(5);
    start(KW_BOOT_RESET_POWER, 3);
    sender = GOOD;
}
static uint32_t state(uint32_t slot)
{
    struct kw_update_slot s;

    CHECK(kw_update_slot(slot, &s) == KW_OK);
    return s.state;
}
static const char *put_line(const char *type_, uint32_t size, const char *rest)
{
    static char line[128];

    snprintf(line, sizeof line, "update put %s %u%s", type_, size, rest);
    return line;
}

/* ---- tests ----
 * 테스트 */
static void test_upload(void)
{
    static const char *const end[] = { "\r", "\n", "\r\n" };
    uint32_t i;
    char head[64], all[256];

    for (i = 0; i < 3u; i++) {
        fresh();
        image(2, 11, 5000);
        CHECK(run(put_line("fw", file_len, end[i])) == 2);
        CHECK(served == 2u && silences == 0u);
        snprintf(head, sizeof head, "%s", put_line("fw", file_len, ""));
        snprintf(all, sizeof all, "%s\r\n>512\r\n>%u\r\nok\r\nkw> ", head, file_len - 512u);
        CHECK(strcmp(out, all) == 0);
        CHECK(state(4) == KW_UPD_PENDING && state(3) == KW_UPD_CONFIRMED && get_words(4) == TRIAL);
        CHECK(memcmp(raw(4), file, 128) == 0 && memcmp(raw(4) + 4096, file + 4096, file_len - 4096u) == 0);
        /* Nothing was destroyed before the header was here, and the slot was empty before the rest was asked for.
         * 헤더가 도착하기 전에 무효화한 것은 없다. 나머지를 요청하기 전에 slot은 비어 있었다. */
        CHECK(changed_at_prompt[1] == 0u && changed_at_prompt[2] > 0u && changes(3) == 0u);
        CHECK(says("update status", "1 bl1 confirmed v3 1000 running\r\n2 bl1 confirmed v2 1000\r\n"
                                    "3 fw confirmed v10 1000 running\r\n4 fw pending v11 5000\r\n"));
    }
    image(1, 4, 700);
    CHECK(run(put_line("bl1", file_len, "\r")) == 2 && strstr(out, "(-7)") != NULL && prompts == 0u);       /* one trial at a time
         * 한 번에 하나만 시험한다 */
    CHECK(says("update revoke 4", "ok\r\n"));
    CHECK(run(put_line("bl1", file_len, "\r")) == 2 && ends("ok") && state(2) == KW_UPD_PENDING);
}

static void test_transfer_errors(void)
{
    fresh();
    image(2, 11, 5000);
    sender = LOSES_A_BYTE;
    CHECK(run(put_line("fw", file_len, "\r")) == 2 && silences == 1u && ends("error: transfer timed out"));
    CHECK(state(4) == KW_UPD_EMPTY && state(3) == KW_UPD_CONFIRMED);
    sender = GOOD;                                  /* that update is over: the next one works
                                                     * 이전 업데이트가 끝나 다음 업데이트가 가능하다 */
    CHECK(run(put_line("fw", file_len, "\r")) == 2 && ends("ok") && state(4) == KW_UPD_PENDING);

    fresh();                                        /* a file that is sent without waiting is dropped before the prompt
                                                     * 기다리지 않고 보낸 파일은 프롬프트가 나오기 전에 버린다 */
    image(2, 11, 5000);
    memcpy(before, raw(4), room(4));
    sender = DOES_NOT_WAIT;
    CHECK(run(put_line("fw", file_len, "\r\n")) == 2 && silences == 1u && ends("error: transfer timed out"));
    CHECK(changes(0) == 0u && memcmp(before, raw(4), room(4)) == 0);

    sender = GOOD;                                  /* the size is not that of the header: said before the rest is sent
                                                     * 헤더와 크기가 다르면 나머지를 보내기 전에 알린다 */
    CHECK(run(put_line("fw", file_len + 512u, "\r")) == 2 && prompts == 1u && ends("error: invalid argument (-3)"));
    CHECK(state(4) == KW_UPD_EMPTY);

    file[5000] ^= 1u;                               /* a wrong bit in the payload / 페이로드의 잘못된 비트 하나 */
    CHECK(run(put_line("fw", file_len, "\r")) == 2 && prompts == 2u && strstr(out, "(-13)") != NULL && state(4) == KW_UPD_EMPTY);
    file[5000] ^= 1u;

    sender = DEVICE_FAILS;                          /* the rest of the file is no input for the shell, what follows is
                                                     * 파일의 나머지는 셸 입력이 아니며 그 뒤부터 셸 입력이다 */
    CHECK(run(put_line("fw", file_len, "\r")) == 2 && prompts == 2u && strstr(out, "(-14)\r\nkw> boot\r\npath ") != NULL);
    kw_storage[0]->state->state = KW_DEV_READY;
    CHECK(kw_update_begin(&(struct kw_update){ 0 }, 2, 0) == KW_OK);        /* nothing is open / 열려 있는 것이 없다 */
    CHECK(says("update put fw 5120", "error: busy (-7)\r\n"));
}

/* The same transfers from a stream that gives what has arrived in one piece.
 * 도착한 내용을 한꺼번에 주는 스트림에서 같은 전송을 시험한다. */
static void test_read_together(void)
{
    longest = together = 0;
    sh.io.read = line_read;
    test_upload();
    test_transfer_errors();
    sh.io.read = NULL;
    CHECK(longest == 32u && together == 32u);
}

/* Refused in step 1: the slot keeps every bit.
 * 1단계에서 거부하면 slot의 비트가 하나도 바뀌지 않는다. */
static void refused(const char *type_, const char *text)
{
    char line[96];

    snprintf(line, sizeof line, "%s", put_line(type_, file_len, "\r"));
    memcpy(before, raw(4), room(4));
    CHECK(run(line) == 2 && prompts == 1u && ends(text));
    CHECK(changes(0) == 0u && memcmp(before, raw(4), room(4)) == 0);
}
/* Two shells without io->getc(), which kw_shell_feed() drives.
 * io->getc() 없이 kw_shell_feed()로 구동하는 셸 두 개. */
static void feed(kw_shell_t *to, const void *data, uint32_t len)
{
    const char *p = data;

    out_len = 0;
    out[0] = 0;
    while (len-- != 0u)
        kw_shell_feed(to, *p++);
}
/* An error of the device ends the update of the first shell, but not its transfer: what still arrives there belongs to nobody
 * else's image.
 * 장치 오류로 첫 번째 셸의 업데이트가 끝나도 전송은 계속된다. 그 셸에 계속 들어오는 데이터는 다른 이미지에 속하지 않는다. */
static void test_two_shells(void)
{
    static const kw_shell_io_t fed = { .putc = line_putc };
    static kw_shell_t a, b;
    const char *line;
    uint32_t len;

    fresh();
    kw_shell_init(&a, &fed);
    kw_shell_init(&b, &fed);
    image(2, 11, 5000);
    line = put_line("fw", file_len, "\r");
    len = (uint32_t)strlen(line);
    feed(&a, line, len);
    feed(&a, file, 512);
    CHECK(strstr(out, ">") != NULL);
    feed(&b, line, len);
    CHECK(strstr(out, "(-7)") != NULL);             /* the update is open / 업데이트가 진행 중이다 */
    feed(&a, file + 512, 1024);
    kw_storage[0]->state->state = KW_DEV_FAILED;
    feed(&a, file + 1536, 4096);
    kw_storage[0]->state->state = KW_DEV_READY;
    ncalls = 0;
    feed(&b, line, len);
    CHECK(strstr(out, "(-7)") != NULL && changes(0) == 0u);     /* it is over, and the bytes still come
                                                                 * 업데이트가 끝나도 바이트가 계속 들어온다 */
    CHECK(run("update file fw a.img\r") == 2 && strstr(out, "ok\r\n") == NULL && changes(0) == 0u);
    feed(&a, file + 5632, file_len - 5632u);
    CHECK(strstr(out, "(-14)") != NULL && state(4) == KW_UPD_EMPTY);
    feed(&b, line, len);
    feed(&b, file, 512);
    feed(&b, file + 512, file_len - 512u);
    CHECK(strstr(out, "ok\r\n") != NULL && state(4) == KW_UPD_PENDING);
}
static void test_refusals(void)
{
    char line[96];

    fresh();
    image(2, 11, 5000);
    file[0] ^= 1u;
    refused("fw", "refused: magic (0x11)\r\nerror: not a valid module (-9)");
    file[0] ^= 1u;
    put16(file + AT_IDS, 0x4B02u);
    seal_file();
    refused("fw", "refused: identity (0x17)\r\nerror: not a valid module (-9)");
    image(1, 11, 5000);
    refused("fw", "refused: type (0x14)\r\nerror: not a valid module (-9)");
    image(2, 9, 5000);
    refused("fw", "refused: version, BL1 version or rollback level\r\nerror: built for another CPU or module ABI (-10)");
    snprintf(line, sizeof line, "%s", put_line("fw", file_len, " down\r"));
    CHECK(run(line) == 2 && ends("ok") && state(4) == KW_UPD_PENDING);

    blank();                                        /* the running image is not confirmed / 실행 중인 이미지가 확정되지 않았다 */
    place(3, 10, 0);
    start(KW_BOOT_RESET_PIN, 3);
    image(2, 11, 5000);
    CHECK(run(put_line("fw", file_len, "\r")) == 2 && prompts == 0u && strstr(out, "(-5)") != NULL);
    CHECK(run(put_line("fw", file_len, " force\r")) == 2 && ends("ok") && state(4) == KW_UPD_PENDING);
    image(2, 9, 5000);
    CHECK(run(put_line("fw", file_len, " force down\r")) == 2 && ends("ok") && state(4) == KW_UPD_PENDING);
}

/* The block of a vector, on the one core and at the clock of this set.
 * 이 구성의 코어 하나와 클록에 맞춘 벡터의 블록. */
static void as_block(const uint8_t *vector)
{
    struct kw_boot_info info;

    memcpy(&info, vector, sizeof info);
    info.cores = 1;
    info.clk_hz = 48000000u;
    boot_stub_seal(&info);
    boot_stub_reset(&info);
    CHECK(kw_boot_init() == KW_OK);
}
static void test_boot(void)
{
    struct kw_boot_info info;
    uint32_t i;

    as_block(vector_i1);
    CHECK(says("boot", "path   BL1 v3\r\nmedium eMMC boot areas\r\nreset  power\r\nrom    chip 0x4b01 v1, 1 cores\r\n"
                       "clock  48000000 Hz\r\nflags  clock\r\nslot 1 started (0x01), confirmed\r\n"
                       "slot 2 good, not needed (0x02)\r\nslot 3 started (0x01), confirmed\r\n"
                       "slot 4 good, not needed (0x02)\r\n"));
    as_block(vector_i2);
    CHECK(says("boot", "path   direct\r\nmedium SPI NOR\r\nreset  software\r\nrom    chip 0x4b01 v1, 1 cores\r\n"
                       "clock  48000000 Hz\r\nflags  request watchdog\r\nslot 1 magic (0x11)\r\nslot 2 magic (0x11)\r\n"
                       "slot 3 good, not needed (0x02)\r\nslot 4 started (0x01), trial\r\n"));
    as_block(vector_i3);
    CHECK(run("boot\r") == 2 && strstr(out, "reset  watchdog\r\n") && strstr(out, "slot 1 started (0x01), confirmed\r\n") &&
          strstr(out, "slot 2 payload CRC (0x21)\r\n") && strstr(out, "slot 3 started (0x01), last resort\r\n") &&
          strstr(out, "slot 4 header CRC (0x13)\r\n"));
    /* Every number that a block may have, and those that no stage of today writes.
     * 블록에 올 수 있는 모든 숫자와 현재 어떤 단계에서도 쓰지 않는 숫자. */
    for (i = 0; i < 256u; i++) {
        static const char *const names[] = { "not examined", "started", "good, not needed", "read", "magic", "header version", "header CRC",
            "type", "required features", "CPU kind", "identity", "range", "ROM version", "BL1 version", "rollback", "read payload",
            "payload CRC", "signature" };
        uint32_t n = i < 3u ? i : i >= 0x10u && i <= 0x1Bu ? i - 13u : i >= 0x20u && i <= 0x22u ? i - 17u : 99u;
        char want[64];

        memcpy(&info, vector_i1, sizeof info);
        info.cores = 1;
        info.reject[1] = info.medium = info.reset = info.fw_how = (uint8_t)i;
        info.flags = 0x20;
        boot_stub_seal(&info);
        boot_stub_reset(&info);
        CHECK(kw_boot_init() == KW_OK);
        snprintf(want, sizeof want, "slot 2 %s (0x%02x)\r\n", n < 18u ? names[n] : "?", i);
        CHECK(run("boot\r") == 2 && strstr(out, want) != NULL);
        CHECK(i < 7u || strstr(out, "reset  ?\r\n") != NULL);
        CHECK(i < 5u || strstr(out, "medium ?\r\n") != NULL);
    }
    memcpy(&info, vector_i1, sizeof info);
    info.cores = 1;
    info.flags = 0x3F;
    boot_stub_seal(&info);
    boot_stub_reset(&info);
    CHECK(kw_boot_init() == KW_OK && run("boot\r") == 2);
    CHECK(strstr(out, "flags  request recovery watchdog bl1-signed fw-signed clock\r\n") != NULL);
    boot_stub_power_on(9);
    boot_stub_reset(NULL);
    CHECK(kw_boot_init() == KW_ENOENT && says("boot", "no information block\r\n"));
}

static void test_words(void)
{
    static const char *const bad[] = { "update", "update what", "update put", "update put fw", "update put fw 512", "update put fw 5120x",
        "update put xx 5120", "update put fw 5120 up", "update put fw 99999999999", "update trial", "update trial x", "update trial 4 5 6",
        "update trial 4 -1", "update revoke", "update revoke 4 4", "update confirm 4", "update status 4", "update mirror 1",
        "update put fw -5120", "update file fw" };
    uint32_t i;

    fresh();
    for (i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        char line[96];

        snprintf(line, sizeof line, "%s\r", bad[i]);
        CHECK(run(line) == 2 && strstr(out, "usage: update status |") != NULL && changes(0) == 0u && prompts == 0u);
    }
}

static void test_trial(void)
{
    const struct kw_boot_req *rq = &KW_BOOT_SHARE->req;

    fresh();
    image(2, 11, 5000);
    CHECK(run(put_line("fw", file_len, "\r")) == 2 && ends("ok"));
    CHECK(run("update trial 3 10\r") == 2 && strstr(out, "(-5)") != NULL);
    CHECK(run("update trial 4 256\r") == 2 && strstr(out, "(-3)") != NULL);
    CHECK(run("update trial 5\r") == 2 && strstr(out, "(-3)") != NULL);
    CHECK(rq->magic != KW_BOOT_REQ_MAGIC);
    CHECK(run("update trial 4 10\r") == 1);
    CHECK(rq->magic == KW_BOOT_REQ_MAGIC && rq->cmd >> 8 == ((KW_BOOT_REQ_TRIAL_SENT >> 8) | 10u) && state(4) == KW_UPD_PENDING);
    start(KW_BOOT_RESET_SOFTWARE, 4);
    CHECK(kw_update_result() == KW_UPD_R_TRIAL);
    CHECK(run("update status\r") == 2 && strstr(out, "\r\n4 fw tried v11 5000 running\r\n") != NULL);
    CHECK(says("update confirm", "ok\r\n") && state(4) == KW_UPD_CONFIRMED);
    CHECK(run("update revoke 4\r") == 2 && strstr(out, "(-5)") != NULL);
    CHECK(says("update revoke 3", "ok\r\n") && state(3) == (NOR ? KW_UPD_INVALID : KW_UPD_EMPTY));     /* no erase
         * 지우지 않는다 */
    CHECK(says("update mirror", "ok\r\n"));
    CHECK(memcmp(raw(1), raw(2), 128) == 0 && state(2) == KW_UPD_CONFIRMED);
    CHECK(run("update status\r") == 2 && strstr(out, NOR ? "\r\n3 fw invalid v0 0\r\n" : "\r\n3 fw empty v0 0\r\n") != NULL);
    raw(3)[0] = 1;
    CHECK(run("update status\r") == 2 && strstr(out, "\r\n3 fw invalid v0 0\r\n") != NULL);
    CHECK(run("update trial 3\r") == 2 && strstr(out, "(-11)") != NULL);
}

#if KW_CFG_FS
static int (*good_read)(void *ctx, uint32_t block, uint32_t off, void *buf, uint32_t size);
static uint32_t reads_left = ~0u;                   /* so many reads of the disk are good / 디스크 읽기가 이 횟수만큼 성공한다 */
static int failing_read(void *ctx, uint32_t block, uint32_t off, void *buf, uint32_t size)
{
    if (reads_left == 0u)
        return KW_EIO;
    reads_left--;
    return good_read(ctx, block, off, buf, size);
}
static void test_file(void)
{
    static uint8_t mem[128 * 512];
    static kw_ramdisk_t disk;
    static kw_fs_t fs;
    uint32_t n;
    int r;

    CHECK(kw_ramdisk_init(&disk, mem, sizeof mem, 512, 128) == KW_OK);
    CHECK(kw_fs_format(&fs, &disk.dev) == KW_OK && kw_fs_mount(&fs, &disk.dev) == KW_OK);
    good_read = disk.dev.read;
    disk.dev.read = failing_read;
    CHECK(run("update file fw a.img\r") == 2 && strstr(out, "usage: ") != NULL);        /* none was given yet
         * 아직 전달한 것이 없다 */
    CHECK(kw_update_shell_init(&fs) == KW_EEXIST);
    fresh();
    image(2, 11, 5000);
    CHECK(kw_fs_write_file(&fs, "a.img", file, file_len) == KW_OK);
    CHECK(kw_fs_write_file(&fs, "short.img", file, file_len - 1u) == KW_OK);
    CHECK(kw_fs_write_file(&fs, "tiny.img", file, 100) == KW_OK);
    file[AT_CPU] = 0x7F;
    seal_file();
    CHECK(kw_fs_write_file(&fs, "cpu.img", file, file_len) == KW_OK);
    memcpy(before, raw(4), room(4));
    CHECK(run("update file fw none.img\r") == 2 && strstr(out, "(-11)") != NULL);
    CHECK(run("update file fw tiny.img\r") == 2 && strstr(out, "(-3)") != NULL);
    CHECK(says("update file fw cpu.img", "refused: CPU kind (0x16)\r\nerror: not a valid module (-9)\r\n"));
    CHECK(changes(0) == 0u && memcmp(before, raw(4), room(4)) == 0);
    CHECK(run("update file fw short.img\r") == 2 && strstr(out, "(-3)") != NULL && state(4) == KW_UPD_EMPTY);
    for (n = 37, r = 0; n < 5000u && r == 0; n += 37u) {   /* the disk fails behind n reads: never "a short file"
                                                            * n번 읽은 뒤 디스크 오류가 나면 "짧은 파일"로 보고하면 안 된다 */
        reads_left = n;
        CHECK(run("update file fw a.img\r") == 2);
        r = strstr(out, "ok\r\n") != NULL;
        CHECK(r || (strstr(out, "(-13)") != NULL && state(4) < KW_UPD_NEW));
    }
    CHECK(r && n > 200u);
    reads_left = ~0u;
    CHECK(says("update file fw a.img", "ok\r\n") && state(4) == KW_UPD_PENDING);
    CHECK(run("update file fw a.img up\r") == 2 && strstr(out, "       update file bl1|fw ") != NULL);
    image(2, 9, 5000);
    CHECK(kw_fs_write_file(&fs, "old.img", file, file_len) == KW_OK);
    CHECK(run("update file fw old.img\r") == 2 && strstr(out, "(-10)") != NULL);
    CHECK(says("update file fw old.img down force", "ok\r\n") && state(4) == KW_UPD_PENDING);
}
#endif

int main(void)
{
    kw_sim_bus_reset();
    kw_stub_reset();
#if NOR
    {
        const struct kw_sim_model_cfg cfg = { .param = { nor_chip_find(UPDATE_NOR_PART) }, .link = { nor_bytes } };

        spi_world_map(&kw_sim_host_env);
        nor_chip_init(&hw, &kw_sim_host_env, &cfg);
        xspi_model_attach(&spi_hw[0], 0, &hw.pins);
    }
#endif
    CHECK(kw_dev_init(0) == 0);
    kw_stub_start();
    CHECK(kw_dev_init(1) == 0);
    boot_stub_power_on(1);
    CHECK(kw_update_shell_init(NULL) == KW_OK && kw_update_shell_init(NULL) == KW_EEXIST);
    kw_shell_init(&sh, &io);
    CHECK(kw_shell_start(&sh, before, 1024, 5) == KW_OK);
    CHECK(run("update status\r") == 2 && strstr(out, "(-14)") != NULL);         /* before kw_update_init()
         * kw_update_init() 호출 전 */
    CHECK(run("update confirm\r") == 2 && strstr(out, "(-14)") != NULL);
    test_upload();
    test_transfer_errors();
    test_read_together();
    test_two_shells();
    test_refusals();
    test_boot();
    test_words();
    test_trial();
#if KW_CFG_FS
    test_file();
#endif
    CHECK(kw_sim_violations == 0u && failures == 0);
    printf("%d cores, %d checks, %d failures\n", KW_CFG_NUM_CORES, checks, failures);
    return failures != 0;
}
