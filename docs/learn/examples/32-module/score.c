#include <kw/app.h>
#include <stdlib.h>

/* 실습에서 고정으로 넘긴 두 수를 더한다. */
static int sum(int argc, char **argv)
{
    if (argc != 3)
        return -1;
    return atoi(argv[1]) + atoi(argv[2]);
}

KW_APP("score", 1, sum, 1024, 4);
