/* An application that uses kw_malloc(), and nothing of the firmware beside it: built into the image, or a program in a file.
 * With a number it allocates and frees so many times, leaves blocks in use and returns the number; without one it goes on
 * until somebody ends it. */
#include <string.h>
#include <kw/kw.h>
#ifdef KW_MODULE_BUILD
#include <kw/kw_module.h>
#endif

int heap_app_main(int argc, char **argv);

int heap_app_main(int argc, char **argv)
{
    uint8_t *held[8] = { NULL };
    uint32_t seed = 1, size[8] = { 0 }, s;
    int count = 0, i;

    if (argc > 1)
        for (; *argv[1]; argv[1]++)
            count = count * 10 + (*argv[1] - '0');
    for (i = 0; !count || i < count; i++) {
        seed = seed * 1103515245u + 12345u;
        s = (seed >> 16) % 8u;
        if (held[s] && held[s][size[s] - 1u] != (uint8_t)s)
            return -1;
        kw_free(held[s]);
        size[s] = 1u + (seed >> 20) % 300u;
        held[s] = (uint8_t *)kw_malloc(size[s]);
        if (!held[s])
            return -2;
        memset(held[s], (int)s, size[s]);
    }
    return count;
}

#ifdef KW_MODULE_BUILD
KW_APP("heap_app", 1, heap_app_main, 768, KW_MOD_PRIO_DEFAULT);
#endif
