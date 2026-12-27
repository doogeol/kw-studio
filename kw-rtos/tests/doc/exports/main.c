/* A firmware that takes modules. The runner exports/load.py puts a module file into free RAM, says where, and reads what came
 * of it.
 * 모듈을 받는 펌웨어다. 실행기 exports/load.py가 빈 RAM에 모듈 파일을 넣고 위치를 알린 뒤 결과를 읽는다. */
#include <kw/kw.h>
#include <kw/kw_arch.h>
#include <kw/kw_module.h>
#ifdef KW_SOC_CONSOLE_ADDR
#include "../../target/test_host.h"
#else                                                           /* a board: compiled only / 보드에서는 컴파일만 한다. */
static void test_exit(uint32_t code) { for (;;) (void)code; }
#endif

static uint32_t arena[1024] __attribute__((aligned(8)));       /* where modules run / 모듈이 실행되는 곳 */
static kw_thread_t loader;
static uint32_t loader_stack[384] __attribute__((aligned(8)));
KW_USED const void *volatile file;                              /* written by the runner before the start
                                                                 * 시작 전에 실행기가 쓴다. */
KW_USED volatile uint32_t file_size;
KW_USED int32_t result = 1;

static void loader_main(void *arg)
{
    (void)arg;
    result = kw_mod_load((const void *)file, file_size, 0, NULL);
    test_exit(0u);
}

int main(void)
{
    kw_kernel_init();
    if (kw_mod_init(arena, sizeof arena) != KW_OK ||
        kw_thread_create(&loader, "loader", loader_main, NULL, loader_stack, sizeof loader_stack, 2, KW_CORE(0)) != KW_OK)
        test_exit(2u);
    (void)kw_arch_start_secondaries();
    kw_kernel_start();
    return 0;
}
