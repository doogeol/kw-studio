/* See port_host.h. A reset ends the thread of the image and starts it again; the kernel and the devices stay.
 * port_host.h를 본다. 리셋하면 이미지의 스레드를 종료하고 다시 시작한다. 커널과 장치는 유지된다. */
#include "port_host.h"
#include <kw/crc.h>
#include "kw_test.h"

__typeof__(host) host;
struct kw_boot_info host_info = { .version = KW_BOOT_SHARE_VERSION, .reset = KW_BOOT_RESET_POWER, .cores = 1 };
uintptr_t port_boot_sp;

static kw_thread_t chip;
static uint32_t chip_stack[512];
static kw_sem_t stopped;
static volatile uint32_t asked, bits_now;
static uint32_t bits_next;

const struct kw_boot_info *kw_boot_info(void) { return host_info.version != 0u ? &host_info : NULL; }
int kw_boot_trial_pending(void) { return 0; }
uint32_t kw_boot_request_bits(void) { return bits_now; }

int kw_boot_request(uint32_t set, uint32_t clear)
{
    bits_next = (bits_next & ~clear) | set;
    return KW_OK;
}

/* The caller is the thread of an item, which host_run() ends.
 * 호출자는 항목의 스레드다. host_run()이 이 스레드를 끝낸다. */
void kw_arch_reset(void)
{
    asked = 1;
    (void)kw_sem_give(&stopped);
    for (;;)
        (void)kw_thread_sleep(KW_FOREVER);
}

/* Takes a line apart as a tool on the other side of the wire would.
 * 통신선 반대편의 도구처럼 한 줄을 분석한다. */
int port_write(const char *text, uint32_t len)
{
    char line[KW_THREAD_NAME_LEN + 160], result[8];
    unsigned crc, level, code;
    struct host_item *it = &host.item[host.items % PORT_MAX_TESTS];
    char *star;

    if (len >= sizeof line || len < 8u || text[0] != '$' || text[len - 1u] != '\n') {
        host.bad_lines++;
        return 1;
    }
    memcpy(line, text, len - 1u);
    line[len - 1u] = '\0';
    star = strrchr(line, '*');
    if (star == NULL || sscanf(star, "*%x", &crc) != 1 || (kw_crc32(0u, line + 1, (uint32_t)(star - line - 1)) & 0xFFFFu) != crc) {
        host.bad_lines++;
        return 1;
    }
    *star = '\0';
    if (strncmp(line, "$KV,", 4) == 0) {
        host.identity++;
    } else if (strncmp(line, "$KT,board,", 10) == 0) {
        host.board++;
    } else if (strncmp(line, "$KT,end,", 8) == 0) {
        host.ended++;
        (void)snprintf(host.end, sizeof host.end, "%s", line + 8);
    } else if (sscanf(line, "$KT,%x,%7[a-z],%x,\"%23[a-z0-9._]\"", &level, result, &code, it->name) == 4) {
        it->level = level;
        it->code = code;
        it->result = result[0];
        host.items++;
    } else {
        host.bad_lines++;
    }
    return 1;
}

static void chip_main(void *arg)
{
    (void)arg;
    port_run();
    (void)kw_sem_give(&stopped);
}

void host_run(int keep_ram, uint32_t most, int (*watchdog)(void))
{
    uint32_t bitten;

    memset(&host, 0, sizeof host);
    bits_now = bits_next = 0;
    (void)kw_thread_sleep(2);                   /* the simulated cores take their lines from the first tick on
                                                 * 가상 코어는 첫 틱부터 해당 라인의 인터럽트를 받는다. */
    for (;;) {
        kw_sem_init(&stopped, 0, 1);
        asked = bitten = 0;
        host.items = host.board = host.identity = host.ended = 0;
        CHECK(kw_thread_create(&chip, "chip", chip_main, NULL, chip_stack, sizeof chip_stack, 1, KW_AFFINITY_ANY) == KW_OK);
        do
            bitten = watchdog != NULL && watchdog();
        while (bitten == 0u && kw_sem_take(&stopped, 1) != KW_OK);
        (void)kw_thread_abort(&chip);
        CHECK(kw_thread_join(&chip, KW_FOREVER) == KW_OK);
        port_stop();
        if (asked == 0u && bitten == 0u)
            return;
        host_info.reset = bitten != 0u ? KW_BOOT_RESET_WATCHDOG : KW_BOOT_RESET_SOFTWARE;
        bits_now = keep_ram ? bits_next : 0u;
        bits_next = 0;
        if (!keep_ram)
            port_lose_ram();
        if (++host.resets > most)
            return;
    }
}

char host_result(const char *name, uint32_t *code)
{
    uint32_t i;

    for (i = 0; i < host.items; i++)
        if (strcmp(host.item[i].name, name) == 0) {
            if (code != NULL)
                *code = host.item[i].code;
            return host.item[i].result;
        }
    return 0;
}

void host_expect(const char *skips)
{
    uint32_t i, wanted = 0;
    const char *p;

    CHECK(host.items == port_num_tests && host.ended == 1u && host.board == 1u && host.identity == 1u);
    CHECK(host.bad_lines == 0u);
    for (i = 0; i < host.items; i++) {
        const struct host_item *it = &host.item[i];
        char key[40];

        CHECK(strcmp(it->name, port_tests[i].name) == 0 && it->level == port_tests[i].level);
        if (it->result == 'p')
            continue;
        (void)snprintf(key, sizeof key, "%s:%u ", it->name, (unsigned)it->code);
        if (it->result != 's' || strstr(skips, key) == NULL) {
            printf("  %s: %s, code %u\n", it->name, it->result == 'f' ? "fail" : "skip", (unsigned)it->code);
            CHECK(!"every item passes, but for the list of skips");
        }
    }
    for (p = skips; (p = strchr(p, ' ')) != NULL; p++)
        wanted++;
    for (i = 0; i < host.items; i++)
        wanted -= host.item[i].result == 's';
    CHECK(wanted == 0u);
}
