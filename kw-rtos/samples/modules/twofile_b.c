#include <kw/kw_module.h>
#include "twofile.h"

/* A function that a later version of modhost may offer. This declaration would stand in its modhost.h; `weak` makes the module
 * load without the function, too.
 * 나중 버전의 modhost가 제공할 수도 있는 함수다. 이 선언은 그 버전의 modhost.h에 들어간다. `weak`를 쓰면 함수가 없어도 모듈을
 * 로드할 수 있다. */
int demo_new_feature(int x) __attribute__((weak));

int twofile_call(int op, int arg)
{
    if (op == 1 && KW_IMPORTED(demo_new_feature))
        return demo_new_feature(arg);
    return op * 1000 + arg;
}
