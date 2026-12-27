/* What the linker script gives to a firmware and a host program has not (arch/common/image.ld.in): the build id of
 * kw/ident.h, the counters of kw/counters.h and the area of the crash record (kw/crash.h). Linked into every program that has
 * the harness; the first two are declared in kw_test.h.
 * 링커 스크립트가 펌웨어에 주지만 호스트 프로그램에는 없는 항목이다(arch/common/image.ld.in). kw/ident.h의 빌드 ID,
 * kw/counters.h의 카운터, 크래시 기록 영역(kw/crash.h)을 제공한다. 테스트 실행 환경을 쓰는 모든 프로그램에 링크하며 처음 두
 * 항목은 kw_test.h에 선언한다. */
#include "kw_test.h"

const uint8_t __kw_build_id[20] = {
    0x1d, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f, 0x10, 0x11, 0x12, 0x13
};

/* KW_CRASH_MAX bytes and the ledger behind them; zero is no record, like RAM after power-on.
 * KW_CRASH_MAX바이트와 그 뒤의 기록부다. 전원을 켠 직후의 RAM처럼 0이면 기록이 없다. */
extern uint32_t kw_crash_host_area[257];
uint32_t kw_crash_host_area[257];

/* An array and a second symbol for its end. C cannot say that, and the end needs a word of its own: the linker of a Mac moves
 * what stands behind a symbol, unless that is marked as a second entry of the object before it.
 * 배열과 그 끝을 나타내는 두 번째 심벌이다. C로는 표현할 수 없으며 끝에도 별도 워드가 필요하다. Mac 링커는 심벌 뒤의 내용을 앞
 * 객체의 두 번째 진입점으로 표시하지 않으면 이동시킨다. */
#define TEXT_(x) #x
#define TEXT(x) TEXT_(x)
#define SYMBOL(name) TEXT(__USER_LABEL_PREFIX__) #name
#ifdef __APPLE__
#define SAME_OBJECT(name) ".alt_entry " SYMBOL(name) "\n"
#else
#define SAME_OBJECT(name)
#endif
__asm__(".data\n.balign 4\n"
        ".globl " SYMBOL(__kw_cnt_start) "\n" SYMBOL(__kw_cnt_start) ":\n.space 4 * " TEXT(KW_TEST_COUNTERS) "\n"
        ".globl " SYMBOL(__kw_cnt_end) "\n" SAME_OBJECT(__kw_cnt_end) SYMBOL(__kw_cnt_end) ":\n.space 4\n"
        ".text\n");

/* The option KW_CFG_MODULES is on in every test, the loader only where the component module is linked: elsewhere everybody
 * is firmware.
 * 모든 테스트에서 KW_CFG_MODULES를 켜지만 로더는 module 구성 요소를 링크한 곳에만 있다. 다른 곳에서는 모두 펌웨어다. */
const void *kw_mod_base(const void *addr);
__attribute__((weak)) const void *kw_mod_base(const void *addr) { (void)addr; return NULL; }
