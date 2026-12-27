/* What the test firmware (fw.c) offers to modules. FW_X: the firmware whose keys the modules are built with; it exports more
 * than the others. FW_C: an incompatible later version of the same firmware.
 * 테스트 펌웨어(fw.c)가 모듈에 제공하는 기능이다. FW_X는 모듈 빌드에 쓰는 키를 제공하며 다른 펌웨어보다 더 많은 항목을
 * 내보낸다. FW_C는 같은 펌웨어의 호환되지 않는 후속 버전이다. */
#ifndef FWAPI_H
#define FWAPI_H
#include <stdint.h>

typedef uint32_t (*tmod_fn)(uint32_t what, uint32_t arg);

struct fw_obj {
    uint32_t a;
#ifdef FW_C
    uint32_t added;
#endif
    uint16_t b, c;
};

extern int fw_arr[8];
extern int fw_var;
extern int fw_var2;
#ifdef FW_C
int fw_six(int a, int b, int c, int d, int e, int f, int g);
#else
int fw_six(int a, int b, int c, int d, int e, int f);
#endif
uint64_t fw_wide(uint32_t hi, uint32_t lo);
void *fw_self(void);
void fw_register(tmod_fn fn);
void fw_report(uint32_t v);
int fw_present(int x);
int fw_tail(int x);
uint32_t fw_obj_sum(const struct fw_obj *o);
int fw_present_weak(int x) __attribute__((weak));   /* another name of fw_present() / fw_present()의 다른 이름 */

/* Only firmware X exports these. A module is refused without the first two and loads without the others.
 * 펌웨어 X만 이 항목들을 내보낸다. 처음 두 개가 없으면 모듈을 거부하고 나머지는 없어도 로드한다. */
int fw_missing(int x);
int fw_missing_too(int x);
#ifdef FW_X
int fw_absent(int x);
int fw_only_tested(int x);
#else
int fw_absent(int x) __attribute__((weak));
int fw_only_tested(int x) __attribute__((weak));
#endif
#endif /* FWAPI_H / FWAPI_H 헤더 가드 */
