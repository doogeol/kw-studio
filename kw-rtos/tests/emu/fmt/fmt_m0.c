/* The writer behind kw_vfmt() for test_fmt_m0.py, which calls kw_vfmt() itself. It hands the text to the host in two
 * stores, so that next to nothing of the measured time is its own. */
#include <kw/fmt.h>

#define PORT ((volatile uint32_t *)0x40002000)          /* +0: address of the text; +4: length, the host takes it now */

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
