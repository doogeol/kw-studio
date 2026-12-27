/* Example driver module: insmod registers a device with the firmware, rmmod removes it.
 *
 * It uses every kind of data that a module can have, so that loading it at any address is a test: initialised and zeroed data,
 * tables of pointers to constants and to functions, an object of the kernel, helper code of the compiler.
 * 예제 드라이버 모듈이다. insmod가 펌웨어에 장치를 등록하고 rmmod가 제거한다. 어느 주소에 로드해도 테스트가 되도록 모듈에
 * 들어갈 수 있는 모든 종류의 데이터를 쓴다. 초기화한 데이터와 0으로 지운 데이터, 상수 및 함수 포인터 테이블, 커널 객체,
 * 컴파일러 보조 코드다. */
#include <kw/kw.h>
#include <kw/kw_module.h>
#include "modhost.h"

static const char *const names[] = { "zero", "one", "two" };  /* pointers in rodata / rodata의 포인터 */
static int counter = 100;                                     /* .data / .data 영역 */
static int history[8];                                        /* .bss / .bss 영역 */
static uint32_t divisor = 7;
static kw_mutex_t lock;

static int op_add(int a)
{
    kw_mutex_lock(&lock, KW_FOREVER);       /* kernel object owned by the module / 모듈이 소유한 커널 객체 */
    counter += a;
    history[counter & 7]++;
    kw_mutex_unlock(&lock);
    return counter;
}

static int op_name(int i)  { return names[i][0] * 256 + names[i][1]; }
static int op_hist(int i)  { return history[i]; }
static int op_ticks(int a) { return (int)kw_tick_get() + a; }
/* 64-bit division is a function of the compiler library: the one of the firmware if it exports it (group libgcc64), else a copy
 * in the module.
 * 64비트 나눗셈은 컴파일러 라이브러리 함수다. 펌웨어가 내보내면(libgcc64 그룹) 그 함수를 쓰고 아니면 모듈 안의 사본을 쓴다. */
static int op_div(int a)   { return (int)(((uint64_t)(uint32_t)a * 1000003u) / divisor); }

static int (*const table[])(int) = { op_add, op_name, op_hist, op_ticks, op_div };

static int dispatch(int op, int arg)
{
    if (op < 0 || op >= (int)(sizeof(table) / sizeof(table[0])))
        return -1;
    return table[op](arg);
}

static const demo_ops_t ops = { "hello", dispatch };

static int hello_init(void)
{
    int i;
    for (i = 0; i < 8; i++)
        if (history[i] != 0)
            return -100;                    /* .bss was not cleared / .bss를 지우지 않았다. */
    kw_mutex_init(&lock);
    return demo_dev_register(&ops);
}

static void hello_exit(void)
{
    demo_dev_unregister(&ops);
}

KW_MODULE("hello", 3, hello_init, hello_exit);
