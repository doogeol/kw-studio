/* A program of plain C: main() with its arguments, the C library, data of every kind, no header of the kernel. The first argument
 * says what the exit code is:
 *   sum <number>...   the sum of the numbers
 *   stack             the address of a local variable
 *   twice             how often the program has done this since it was loaded: 1, for .bss is new each time */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

static int calls;
static const char *const words[] = { "sum", "stack", "twice" };
static char last[24] = "nothing";

int main(int argc, char **argv)
{
    volatile int local = 0;
    int i, n = 0;

    if (argc < 2 || strcmp(argv[0], "plain") != 0 || strcmp(last, "nothing") != 0)
        return -1;
    strncpy(last, argv[1], sizeof last - 1u);
    if (strcmp(last, words[0]) == 0) {
        for (i = 2; i < argc; i++)
            n += (int)strtol(argv[i], NULL, 0);
        return n + local;
    }
    if (strcmp(last, words[1]) == 0)
        return (int)(uintptr_t)&local;
    if (strcmp(last, words[2]) == 0)
        return ++calls;
    return -2;
}
