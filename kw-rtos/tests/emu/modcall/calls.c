/* Calls of a module into its firmware, one kind per function. The firmware contains this file, too: there every call is
 * a BL, so the difference in cycles is the price of the import.
 * 모듈이 펌웨어를 호출한다. 함수마다 호출 방식을 하나씩 쓴다. 펌웨어에도 이 파일이 들어가며 그곳에서는 모두 BL로 호출하므로
 * 사이클 수 차이가 가져오기 비용이다. */
#include "fw.h"

int call1(int a) { return fw_1(a) + 1; }
int call3(int a) { return fw_3(a, 10, 200) + 1; }
int call5(int a) { return fw_5(a, 10, 200, 3000, 40000) + 1; }
int three_calls(int a) { return fw_1(a) + fw_1(a + 1) + fw_1(a + 2); }
unsigned long long call_wide(unsigned a) { return fw_wide(a) + 1u; }

int use_data(int a)
{
    static const int *const second = &fw_table[1];

    fw_count += a;
    return fw_count + *second + fw_table[3];
}

int (*address_of(void))(int a) { return fw_1; }

int weak_calls(int a) { return (fw_some ? fw_some(a) : 1000) + (fw_none ? fw_none(a) : 70000); }

/* Helpers of the compiler on ARMv6-M, imports as well.
 * ARMv6-M의 컴파일러 도우미도 가져오는 항목이다. */
unsigned divide(unsigned a, unsigned b) { return a / b; }

int pick(unsigned v)
{
    switch (v) {
    case 0: return fw_1(1);
    case 1: return fw_3(1, 2, 3);
    case 2: return fw_count;
    case 3: return fw_1(9);
    case 4: return 12;
    case 5: return fw_table[0];
    default: return -1;
    }
}

int call_other_file(int a) { return other_file(a) + 1; }
