/* Included in front of the sources of the loader: the test sees the calls of kw_arch_code_sync(), which is inline and only
 * barriers on these CPUs. fw_code_sync() (fw.c) notes the call and does the real one. */
#ifndef CODE_SYNC_H
#define CODE_SYNC_H
#include <kw/kw_arch.h>
void fw_code_sync(const void *addr, uint32_t len);
#define kw_arch_code_sync(addr, len) fw_code_sync(addr, len)
#endif /* CODE_SYNC_H */
