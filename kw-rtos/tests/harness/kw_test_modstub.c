/* What the module loader needs from outside in a host test: an export table and the addresses of module functions. Every
 * executable with the component module gets this file; these stand-ins are weak, a test of modules brings its own.
 * 호스트 테스트의 모듈 로더가 외부에서 받아야 할 내보내기 테이블과 모듈 함수 주소다. module 구성 요소가 있는 모든 실행 파일에
 * 이 파일을 포함한다. 대역은 weak로 두고 모듈 테스트는 자체 구현을 가져온다. */
#include <stdlib.h>
#include "kw_test.h"
#include <kw/kw_export.h>

/* An empty table, as an image without exports has it.
 * 내보내는 항목이 없는 이미지처럼 빈 테이블이다. */
__attribute__((weak)) const kw_export_t kw_export_table[1] = { { 0, NULL } };
__attribute__((weak)) const uint32_t kw_export_count = 0;

/* A module file of the host holds no code: the loader asks here for its entry and exit functions.
 * 호스트의 모듈 파일에는 코드가 없어 로더가 여기서 진입 함수와 종료 함수를 요청한다. */
uintptr_t kw_mod_host_fn(uint32_t index);
__attribute__((weak)) uintptr_t kw_mod_host_fn(uint32_t index)
{
    printf("this test has no function %u for a module\n", (unsigned)index);
    exit(2);
}
