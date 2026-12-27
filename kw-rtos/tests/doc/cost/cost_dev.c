/* A device whose driver does next to nothing, in a file of its own: the compiler of cost.c cannot see through the table.
 * 거의 아무 일도 하지 않는 드라이버를 쓰는 장치다. cost.c 컴파일러가 테이블 너머의 구현을 알 수 없도록 별도 파일에 둔다. */
#include "cost.h"

__attribute__((noinline)) int cost_drv_go(const struct kw_device *dev, uint32_t v)
{
    return dev->data == NULL ? (int)v : 0;
}
static const struct cost_ops api = { .go = cost_drv_go };
static struct kw_devstate state = { .state = KW_DEV_READY };
static const struct kw_device device = { .api = &api, .state = &state };
const struct kw_device *const cost_dev = &device;
