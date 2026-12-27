/* The writer behind kw_vfmt() for test_fmt_m0.py, which calls kw_vfmt() itself. It hands the text to the host in two
 * stores, so that next to nothing of the measured time is its own.
 * kw_vfmt()를 직접 호출하는 test_fmt_m0.py용 출력 함수다. 저장 두 번으로 호스트에 텍스트를 넘기므로 측정 시간에 이 함수 자체의
 * 비용이 거의 들어가지 않는다. */
#include <kw/fmt.h>

#define PORT ((volatile uint32_t *)0x40002000)          /* +0: address of the text; +4: length, the host takes it now
                                                         * +0은 텍스트 주소, +4는 길이다. 길이를 쓰면 호스트가 가져간다. */

int take(struct kw_fmt_out *o);
int test_main(void);

int take(struct kw_fmt_out *o)
{
    PORT[0] = (uint32_t)o->buf;
    PORT[1] = o->len;
    o->len = 0;
    return 0;
}

int test_main(void)
{
    return 0;
}
