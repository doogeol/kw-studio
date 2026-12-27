/* What the firmware stub of test_module_calls_m0.py offers to a module.
 * test_module_calls_m0.py의 펌웨어 스텁이 모듈에 제공하는 기능이다. */
#ifndef FW_H
#define FW_H

int fw_1(int a);
int fw_3(int a, int b, int c);
int fw_5(int a, int b, int c, int d, int e);
unsigned long long fw_wide(unsigned a);
extern int fw_count;                    /* the module changes it / 모듈이 변경한다. */
extern const int fw_table[4];
int fw_some(int a) __attribute__((weak));       /* this firmware has it / 이 펌웨어에 있다. */
int fw_none(int a) __attribute__((weak));       /* no firmware has it / 어느 펌웨어에도 없다. */

/* calls.c, more.c: compiled into the module and into the firmware, where the same calls are direct ones.
 * calls.c와 more.c는 모듈과 펌웨어 양쪽에 컴파일해 넣는다. 펌웨어에서는 같은 호출이 직접 호출이다. */
int call1(int a);
int call3(int a);
int call5(int a);
int three_calls(int a);
unsigned long long call_wide(unsigned a);
int use_data(int a);
int (*address_of(void))(int a);
int weak_calls(int a);
unsigned divide(unsigned a, unsigned b);
int pick(unsigned v);
int other_file(int a);
int call_other_file(int a);

#endif /* FW_H / FW_H 헤더 가드 */
