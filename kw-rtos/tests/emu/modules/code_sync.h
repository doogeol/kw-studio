/* Included in front of the sources of the loader: the test sees the calls of kw_arch_code_sync(), which is inline and only
 * barriers on these CPUs. fw_code_sync() (fw.c) notes the call and does the real one.
 * 로더 소스 앞에 포함해 테스트에서 kw_arch_code_sync() 호출을 볼 수 있게 한다. 이 함수는 인라인이며 이 CPU들에서는 배리어만
 * 실행한다. fw_code_sync()(fw.c)가 호출을 기록하고 실제 함수도 실행한다. */
#ifndef CODE_SYNC_H
#define CODE_SYNC_H
#include <kw/kw_arch.h>
void fw_code_sync(const void *addr, uint32_t len);
#define kw_arch_code_sync(addr, len) fw_code_sync(addr, len)
#endif /* CODE_SYNC_H / CODE_SYNC_H 헤더 가드 */
