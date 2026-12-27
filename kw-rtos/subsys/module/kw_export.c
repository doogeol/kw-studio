/* kw-rtos: lookup in the generated export table (kw/kw_export.h).
 * kw-rtos의 생성된 내보내기 테이블 조회다(kw/kw_export.h). */
#include <kw/kw_export.h>

/* A binary search: about 160 cycles on a Cortex-M0. It runs only while a module is loaded.
 * 이진 검색으로 Cortex-M0에서 약 160사이클이 든다. 모듈을 로드하는 동안에만 실행한다. */
uint32_t kw_export_find(uint32_t key)
{
    uint32_t lo = 0, hi = kw_export_count;

    while (lo < hi) {
        uint32_t mid = (lo + hi) / 2u;

        if (kw_export_table[mid].key < key)
            lo = mid + 1u;
        else
            hi = mid;
    }
    if (lo < kw_export_count && kw_export_table[lo].key == key)
        return (uint32_t)(uintptr_t)kw_export_table[lo].addr;
    return 0;
}
