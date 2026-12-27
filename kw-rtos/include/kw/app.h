/**
 * @file
 * \~english @brief kw-rtos: an application.
 *
 *           One source, two ways to build it, no #if:
 *             - listed in SOURCES of kw_add_image(): part of the firmware, started by kw_apps_start();
 *             - SOURCES of kw_add_module(): a program file (.kwm) that the loader starts.
 *
 *           The application calls the kernel (kw/kw.h), the classes of devices (kw/drivers/<class>.h), the file system
 *           (kw/kw_fs.h) and the print functions (kw/fmt.h) directly. A result code is the return value; kw_err_text() has its
 *           text.
 *
 *           It gives back what it took before it ends: device references, open files, timers, threads. For a loaded program the
 *           unload does that again as a net under a kill or a fault; behind an application of the firmware nobody cleans up. A
 *           program that may be killed at any moment locks with a kw_sem_t: a kw_mutex_t that a killed thread holds keeps the
 *           program loaded.
 *
 *           samples/native/hello.c is a complete one.
 * \~korean  @brief kw-rtos 앱은 소스 하나를 #if 없이 두 가지 방식으로 빌드한다.
 *           kw_add_image()의 SOURCES에 넣으면 펌웨어의 일부로 kw_apps_start()가 시작하고 kw_add_module()의 SOURCES에 넣으면
 *           로더가 시작하는 프로그램 파일(.kwm)이 된다. 앱은 커널(kw/kw.h), 장치 클래스(kw/drivers/<class>.h), 파일
 *           시스템(kw/kw_fs.h), 출력 함수(kw/fmt.h)를 직접 호출한다. 반환값이 결과 코드이며 kw_err_text()로 설명을 얻는다. 종료
 *           전에 장치 참조, 열린 파일, 타이머, 스레드를 정리한다. 로드된 프로그램은 강제 종료나 폴트에 대비해 언로드 때 한 번 더
 *           정리한다. 펌웨어에 포함된 앱은 대신 정리해 줄 주체가 없다. 언제든 강제 종료될 수 있는 프로그램은 kw_sem_t로 잠근다.
 *           종료된 스레드가 kw_mutex_t를 잡고 있으면 프로그램을 언로드할 수 없다. 완전한 예는 samples/native/hello.c에 있다.
 */
#ifndef KW_APP_H
#define KW_APP_H

#include <stdint.h>
#include <kw/device.h>
#include <kw/fmt.h>
#include <kw/kw.h>
#include <kw/kw_err.h>
#ifdef KW_MODULE_BUILD
#include <kw/kw_module.h>           /* KW_APP() of a program file: the record that the packer reads
                                     * 프로그램 파일의 KW_APP()은 패커가 읽는 레코드다. */
#else
#include <kw/kw_atomic.h>
#endif

#ifdef __cplusplus
extern "C" {
#endif

/**
 * \~english @brief KW_APP("name", version, main, stack_size, prio); at file scope, once per source file: the application of this
 *           file.
 *             name         1 to 15 characters; it is argv[0]
 *             version      0 to 65535, shown by the loader
 *             main         int main(int argc, char **argv), under any name; may be static. argv[argc] is NULL. What it returns is
 *                          the exit code
 *             stack_size   bytes for its thread: a multiple of 16, 256 to 65520. On a Cortex-M3 a thread that does nothing but
 *                          call kw_printf() uses 320 of them, the saved registers included: 512 is a small stack for one that
 *                          prints
 *           prio         a constant from 0, the highest, to KW_CFG_PRIO_LEVELS - 1 In a firmware: a thread object, the stack and
 *                        a constant record of 24 bytes; argc is 1. In a program file: what the loader needs to make them, and the
 *                        arguments come from kw_mod_load() or the shell.
 * \~korean  @brief 파일 범위에 소스 파일당 한 번 KW_APP("name", version, main, stack_size, prio);로 이 파일의 앱을 선언한다.
 *           name은 1~15자이며 argv[0]이 된다. version은 0~65535이며 로더가 표시한다. main은 int main(int argc, char **argv)
 *           형식으로 이름은 자유이고 static이어도 된다. argv[argc]는 NULL이다. 반환값이 종료 코드다. stack_size는 스레드 스택의
 *           바이트 수로 256~65520 사이의 16의 배수다. Cortex-M3에서는 kw_printf()만 호출하는 스레드도 저장한 레지스터를 포함해
 *           320바이트를 쓰므로 출력하는 스레드에 512바이트는 작은 편이다. prio는 가장 높은 우선순위 0부터 KW_CFG_PRIO_LEVELS -
 *           1까지의 상수다. 펌웨어에는 스레드 객체, 스택, 24바이트 상수 레코드가 들어가고 argc는 1이다. 프로그램 파일에는 로더가
 *           이를 만드는 데 필요한 정보가 들어가며 인자는 kw_mod_load()나 셸에서 받는다.
 */
#ifndef KW_MODULE_BUILD
#define KW_APP(name_, version_, main_, stack_size_, prio_) \
    _Static_assert(sizeof(name_) > 1 && sizeof(name_) <= 16, "KW_APP: a name has 1 to 15 characters"); \
    _Static_assert((version_) >= 0 && (version_) <= 65535, "KW_APP: a version is 0 to 65535"); \
    _Static_assert((prio_) >= 0 && (prio_) < KW_CFG_PRIO_LEVELS, "KW_APP: the firmware has no such priority"); \
    _Static_assert((stack_size_) >= 256 && (stack_size_) <= 65520 && (stack_size_) % 16 == 0, \
                   "KW_APP: a stack has 256 to 65520 bytes, a multiple of 16"); \
    static kw_thread_t kw_app_thread_; \
    static kw_atomic_t kw_app_result_; \
    static uint32_t kw_app_stack_[(stack_size_) / 4] __attribute__((aligned(KW_ARCH_STACK_BASE_ALIGN))); \
    static const struct kw_app kw_app_ __attribute__((used, section(KW_APP_SECTION))) = { \
        name_, main_, &kw_app_thread_, kw_app_stack_, &kw_app_result_, stack_size_, prio_ }

/**
 * \~english @brief What KW_APP() of a firmware makes; arch/common/image.ld.in puts the records of an image behind each other.
 *           For kernel/kw_app.c only.
 * \~korean  @brief 펌웨어의 KW_APP()이 만드는 레코드다.
 *           arch/common/image.ld.in이 이미지의 레코드를 연속으로 배치한다. kernel/kw_app.c 전용이다.
 */
struct kw_app {
    const char *name;
    int (*main)(int argc, char **argv);
    kw_thread_t *thread;
    uint32_t *stack;
    kw_atomic_t *result;            /**<
         * \~english @brief exit code ^ KW_APP_RUNNING: 0 until the application has ended
         * \~korean  @brief 종료 코드 ^ KW_APP_RUNNING 값으로 앱이 끝나기 전에는 0이다.
         */
    uint16_t stack_size;            /**<
         * \~english @brief bytes
         * \~korean  @brief 바이트 수
         */
    uint8_t prio;
};
#if defined(__APPLE__)              /* host tests: the linker of the host finds the ends of a section with such a name
                                     * 호스트 테스트에서는 호스트 링커가 이런 이름의 섹션의 시작과 끝을 찾는다. */
#define KW_APP_SECTION "__DATA,kw_apps"
#elif KW_CFG_SIM_BUS
#define KW_APP_SECTION "kw_apps"
#else
#define KW_APP_SECTION ".kw_apps"
#endif

/**
 * \~english @brief Starts every KW_APP() of the image, each in a thread of its own that may run on any core, in the order of the
 *           link.
 *           Returns how many, or the first error of kw_thread_create(); the applications before that one run. Called once, from
 *           the first thread, when kw_dev_init(1) is done. An image that does not call it does not contain it.
 * \~korean  @brief 링크 순서대로 이미지의 모든 KW_APP()을 각자 임의 코어에서 실행 가능한 별도 스레드로 시작한다.
 *           시작한 수 또는 kw_thread_create()의 첫 오류를 반환한다. 오류 전까지 시작한 앱은 실행된다. kw_dev_init(1)이 끝나면 첫
 *           스레드에서 한 번 호출한다. 호출하지 않는 이미지에는 포함되지 않는다.
 */
int kw_apps_start(void);

/**
 * \~english @brief Exit code of the application `name` of the firmware; KW_APP_RUNNING until it has ended, also before it was
 *           started, and for ever if a fault or kw_thread_abort() has ended its thread; KW_ENOENT: the image has no such
 *           application.
 *           Any context. For a program file: kw_mod_wait().
 * \~korean  @brief 펌웨어 앱 `name`의 종료 코드다.
 *           시작 전을 포함해 종료할 때까지 KW_APP_RUNNING이며 폴트나 kw_thread_abort()로 스레드가 종료되면 계속 이 값이다.
 *           이미지에 해당 앱이 없으면 KW_ENOENT다. 어떤 실행 문맥에서도 호출할 수 있다. 프로그램 파일은 kw_mod_wait()를 쓴다.
 */
int32_t kw_app_result(const char *name);
#define KW_APP_RUNNING INT32_MAX    /**<
     * \~english @brief no exit code
     * \~korean  @brief 종료 코드 없음
     */
#endif

/**
 * \~english @brief Ends the calling thread.
 *           In the main thread of an application it is `return code` from any depth of calls; in another thread of it, only that
 *           thread ends and `code` is not looked at. The caller holds no mutex. Does not return. Thread.
 * \~korean  @brief 호출한 스레드를 끝낸다.
 *           앱의 메인 스레드에서는 호출 깊이에 상관없이 `return code`와 같다. 앱의 다른 스레드에서는 그 스레드만 끝나며 `code`는
 *           무시한다. 호출자는 mutex를 잡고 있지 않아야 한다. 반환하지 않는다. 스레드에서 호출한다.
 */
void kw_app_exit(int code) __attribute__((noreturn));

#ifdef __cplusplus
}
#endif
#endif /* KW_APP_H / KW_APP_H 헤더 가드 끝. */
