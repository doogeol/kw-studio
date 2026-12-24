/* What somebody who tries kwemu for the first time might run on it: an ordinary single-core firmware with its own
 * vector table and start code, a console, initialised data, and a function worth a unit test. */
#include <stdint.h>

#define CONSOLE_DATA (*(volatile uint32_t *)0x40000000)
#define CONSOLE_EXIT (*(volatile uint32_t *)0x40000004)

extern uint32_t __stack_top, __data_load, __data_start, __data_end, __bss_start, __bss_end;
int main(void);

static const char *greeting = "hello";          /* .data: needs the start code */
static uint32_t calls;                          /* .bss: needs the start code */

void reset_handler(void)
{
    uint32_t *from = &__data_load, *to = &__data_start;
    while (to < &__data_end)
        *to++ = *from++;
    for (to = &__bss_start; to < &__bss_end;)
        *to++ = 0;
    CONSOLE_EXIT = main();
    for (;;)
        ;
}

static void default_handler(void)
{
    for (;;)
        ;
}

__attribute__((section(".vectors"), used)) static void *const vectors[48] = {
    &__stack_top, reset_handler, default_handler, default_handler, [11] = default_handler, [14] = default_handler,
    default_handler, [16 ... 47] = default_handler
};

uint32_t crc32(const uint8_t *data, uint32_t size)
{
    uint32_t crc = 0xFFFFFFFFu;
    calls++;
    while (size--) {
        crc ^= *data++;
        for (int bit = 0; bit < 8; bit++)
            crc = crc >> 1 ^ (crc & 1 ? 0xEDB88320u : 0);
    }
    return ~crc;
}

uint32_t count_calls(void)
{
    return calls;
}

uint64_t scale(uint64_t value, uint32_t factor)
{
    return value * factor;
}

/* Waits 'ticks' ticks of a free-running timer device, as every driver does somewhere. */
uint32_t delay(volatile uint32_t *timer, uint32_t ticks)
{
    uint32_t start = *timer;
    while (*timer - start < ticks)
        ;
    return *timer - start;
}

uint32_t load_word(const uint32_t *address)
{
    return *address;
}

__attribute__((noipa)) static uint32_t dereference(const uint32_t *address)
{
    return *address;
}

uint32_t buggy(uint32_t address)                /* an unaligned pointer, two calls deep */
{
    return dereference((const uint32_t *)address) + 1;
}

int main(void)
{
    for (const char *s = greeting; *s; s++)
        CONSOLE_DATA = *s;
    return 0;
}
