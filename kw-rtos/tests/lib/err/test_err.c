/* kw_err_text(): every code of kw/kw_err.h has a text of its own, everything else is "failed".
 * kw_err_text()에서 kw/kw_err.h의 각 코드에는 고유한 텍스트가 있고 나머지는 모두 "failed"다. */
#include <limits.h>
#include <stdio.h>
#include "kw_test.h"

static void test_err_text(void)
{
    static const struct { int code; const char *text; } known[] = {
        { KW_OK, "ok" }, { KW_ETIMEOUT, "timeout" }, { KW_EAGAIN, "would block" }, { KW_EINVAL, "invalid argument" },
        { KW_EISR, "not allowed here" }, { KW_EPERM, "not permitted" }, { KW_ENOMEM, "out of memory" }, { KW_EBUSY, "busy" },
        { KW_EEXIST, "already exists" }, { KW_ENOEXEC, "not a valid module" },
        { KW_EVERSION, "built for another CPU or module ABI" }, { KW_ENOENT, "no such file or directory" },
        { KW_ENOSPC, "no space left" }, { KW_EIO, "I/O error" }, { KW_ENODEV, "no such device" },
        { KW_ENOTSUP, "not supported" }, { KW_ENOSYM, "module needs a symbol this firmware does not have" },
        { KW_EPROT, "write-protected" }, { KW_ERANGE, "not possible exactly as asked" },
        { KW_ELATE, "too late" }, { KW_EGUARD, "stopped by a storage guard" },
    };
    const int n = (int)(sizeof known / sizeof known[0]);
    int i;

    for (i = 0; i < n; i++) {
        CHECK(known[i].code == -i);
        CHECK(strcmp(kw_err_text(known[i].code), known[i].text) == 0);
    }
    CHECK(strcmp(kw_err_text(-n), "failed") == 0);      /* a new code has no text yet: kw_err.c
                                                         * 새 코드에 아직 텍스트가 없다. kw_err.c를 본다. */
    CHECK(strcmp(kw_err_text(1), "failed") == 0 && strcmp(kw_err_text(INT_MAX), "failed") == 0);
    CHECK(strcmp(kw_err_text(INT_MIN), "failed") == 0 && strcmp(kw_err_text(-1000), "failed") == 0);
}

/* The header itself: a code that is new there and unknown here has no text yet, and nothing else would say so.
 * 헤더 자체를 검사한다. 헤더에 새로 생겼지만 여기에 없는 코드는 아직 텍스트가 없고 다른 방법으로는 이를 알 수 없다. */
static void test_header(void)
{
    FILE *f = fopen(ERR_HEADER, "r");
    char line[256], name[32];
    int code, n = 0;

    CHECK(f != NULL);
    if (f == NULL)
        return;
    while (fgets(line, sizeof line, f) != NULL)
        if (sscanf(line, "#define KW_E%31[A-Z0-9] (%d)", name, &code) == 2) {
            n++;
            CHECK(strcmp(kw_err_text(code), "failed") != 0);
        }
    (void)fclose(f);
    CHECK(n >= 18 && strcmp(kw_err_text(-n - 1), "failed") == 0);       /* each number once / 각 번호는 한 번만 나온다. */
}

KW_TESTS_BEGIN
    KW_TEST(test_header)
    KW_TEST(test_err_text)
KW_TESTS_END
