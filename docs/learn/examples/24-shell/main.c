#include "../21-uart/lesson.h"
#include <kw/drivers/serial.h>
#include <kw/log.h>
#include <kw/serial_shell.h>
#include <string.h>

static kw_shell_t shell;
static kw_heap_t heap;
static uint8_t memory[512] __attribute__((aligned(8)));

static int copy_word(kw_shell_t *sh, int argc, char **argv)
{
    if (argc != 2)
        return KW_EINVAL;
    uint32_t bytes = (uint32_t)strlen(argv[1]) + 1;
    char *copy = kw_heap_alloc(&heap, bytes, KW_NO_WAIT);
    if (!copy)
        return KW_ENOMEM;
    memcpy(copy, argv[1], bytes);
    kw_shell_printf(sh, "복사한 단어 = %s (%lu바이트 할당 요청)\n", copy, (unsigned long)bytes);
    KW_LOG_INF("copy bytes=%u", bytes);
    kw_heap_free(&heap, copy);
    return KW_OK;
}

static kw_shell_cmd_t command = {
    .name = "copy", .help = "copy 단어", .fn = copy_word
};

/* 이력의 시각은 매번 다르다. 이번 명령이 남긴 로그의 서식을 찾아 센다. */
static void count_copy(void *ctx, const char *line, uint32_t len)
{
    static const char key[] = "\"copy bytes=%u\"";
    unsigned *count = ctx;
    for (uint32_t i = 0; i + sizeof key - 1 <= len; ++i) {
        if (memcmp(line + i, key, sizeof key - 1) == 0) {
            ++*count;
            break;
        }
    }
}

int run_lesson(void)
{
    kw_shell_io_t io = {0};
    char line[] = "copy sample";
    struct kw_heap_info info;
    unsigned count = 0;

    int r = kw_heap_init(&heap, memory, sizeof memory);
    if (r == KW_OK)
        r = kw_shell_serial_io(&io, kw_console_dev());
    if (r == KW_OK)
        r = kw_shell_register(&command);
    if (r != KW_OK)
        return r;

    kw_shell_init(&shell, &io);
    kw_shell_printf(&shell, "%s\n", line);
    r = kw_shell_exec(&shell, line);
    if (r == KW_OK)
        r = kw_heap_info(&heap, KW_HEAP_ALL, &info);
    if (r != KW_OK)
        return r;

    (void)kw_log_dump(count_copy, &count);
    kw_shell_printf(&shell, "사용 중인 힙 블록 = %lu, copy 로그 = %u건\n",
                    (unsigned long)info.used_blocks, count);
    return info.used_blocks == 0 && count == 1 ? KW_OK : KW_EIO;
}
