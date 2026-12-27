/* Example driver module in two source files. Its other half may use a function that the firmware does not have.
 * 두 소스 파일로 된 예제 드라이버 모듈이다. 나머지 한쪽은 펌웨어에 없는 함수를 쓸 수도 있다. */
#include <kw/kw_module.h>
#include "modhost.h"
#include "twofile.h"

static const demo_ops_t ops = { "twofile", twofile_call };

static int twofile_init(void) { return demo_dev_register(&ops); }
static void twofile_exit(void) { demo_dev_unregister(&ops); }

KW_MODULE("twofile", 1, twofile_init, twofile_exit);
