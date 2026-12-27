/* Host tests: a layer over the kw_soc.h of the SoC under test. It stands first on the include path, takes over what the
 * SoC says and then names every hook of the SoC that the harness wants to control (bus.c, test_hook.c).
 * A test can so change a reset reason or a clock gate from one start to the next without another build.
 *
 * #include_next (GNU C, also in clang) finds the file of the same name further down the include path.
 * 호스트 테스트에서 대상 SoC의 kw_soc.h 위에 놓는 계층이다. 포함 경로 맨 앞에서 SoC 설정을 가져온 뒤 하네스가 제어할 SoC 훅을
 * 모두 지정한다(bus.c, test_hook.c). 이렇게 하면 다시 빌드하지 않고도 부팅할 때마다 리셋 원인이나 클럭 게이트를 바꿀 수 있다.
 * #include_next(GNU C와 clang에서 지원)는 포함 경로 뒤쪽에서 같은 이름의 파일을 찾는다. */
#ifndef KW_TEST_SOC_H
#define KW_TEST_SOC_H
#include_next <kw_soc.h>
#define KW_TEST_ENV 1                   /* the tests may use the settings of struct start and struct wdt
                                         * 테스트는 struct start와 struct wdt의 설정을 쓸 수 있다 */

void     t_early_init(void);
uint32_t t_reset_reason(void);
void     t_emmc_clock_on(void);
void     t_emmc_glue(void);
int      t_stream_allowed(void);
#undef  soc_early_init
#define soc_early_init()     t_early_init()
#undef  soc_reset_reason
#define soc_reset_reason()   t_reset_reason()
#undef  soc_emmc_clock_on
#define soc_emmc_clock_on()  t_emmc_clock_on()
#undef  soc_emmc_glue
#define soc_emmc_glue()      t_emmc_glue()
#undef  soc_stream_allowed
#define soc_stream_allowed() t_stream_allowed()

#ifdef KW_TEST_CHECK_HOOKS              /* the two hooks whose presence changes what the ROM contains
                                         * 존재 여부에 따라 ROM 구성이 바뀌는 두 훅 */
struct kw_img_hdr;
uint32_t t_floor(uint32_t type);
int      t_sig_check(const struct kw_img_hdr *h, const uint8_t *payload, const uint8_t *sig);
#undef  rom_floor
#define rom_floor(type)       t_floor(type)
#undef  rom_sig_check
#define rom_sig_check(h, payload, sig) t_sig_check((h), (payload), (sig))
#endif
#endif
