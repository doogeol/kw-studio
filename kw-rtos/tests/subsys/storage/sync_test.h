/* Counting checks for the tests of this directory without the kernel's harness.
 * 이 디렉터리에서 커널 하네스 없이 실행하는 테스트의 검사 횟수를 센다. */
#ifndef SYNC_TEST_H
#define SYNC_TEST_H

#include <stdio.h>

static int checks, failures;
#define CHECK(cond) do { \
        checks++; \
        if (!(cond)) { \
            failures++; \
            printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        } \
    } while (0)
static inline int summary(void)
{
    printf("%d cores, %d checks, %d failures\n", KW_CFG_NUM_CORES, checks, failures);
    return failures != 0;
}

#endif /* SYNC_TEST_H / SYNC_TEST_H 끝 */
