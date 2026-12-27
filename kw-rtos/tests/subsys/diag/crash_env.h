/* The crash record of component diag in a test: its source is compiled here, so that a test can start a new run (nothing
 * stays but the area), be two cores at once, see the cache maintenance and supply data RAM. Stand-ins: the information block,
 * the partition is in the test that needs one.
 * 테스트에서 쓰는 diag 구성 요소의 크래시 기록이다. 여기서 직접 컴파일해 영역만 남기고 새 실행을 시작하거나 코어 두 개를
 * 동시에 모의하고 캐시 관리를 관찰하며 데이터 RAM을 제공할 수 있다. 정보 블록은 여기서, 파티션은 필요한 테스트에서 대신
 * 구현한다. */
#ifndef CRASH_ENV_H
#define CRASH_ENV_H

#include "devicetree_generated.h"
#include <kw/boot.h>
#include <kw/crash.h>
#include <kw/crc.h>
#include <kw/diag.h>
#include <kw/ident.h>
#include <kw/kw_arch.h>
#include <kw/kw_module.h>
#include <kw/kw_shell.h>
#include <kw/kw_version.h>
#include <kw/mline.h>
#include <kw/recovery.h>
#include <kw/reg.h>
#include "../../../subsys/diag/diag.h"
#include "kw_test.h"

/* ---- information block -------------------------------------------------------------------------------
 * 정보 블록 */
static struct kw_boot_info env_block;
const struct kw_boot_info *kw_boot_info(void) { return env_block.version != 0u ? &env_block : NULL; }
void kw_mod_reap(void) { }                              /* the shell calls it / 셸이 호출한다 */

/* ---- data RAM: a word holds its own address turned round, and nobody reads beside it ------------------
 * 데이터 RAM의 각 워드는 자기 주소를 뒤집은 값을 담으며 범위 밖은 읽지 않는다 */
#define KW_DT_DATA_RAM_BASE 0x20000000u
#define KW_DT_DATA_RAM_SIZE 0x10000u
#define ENV_WORD(a) (~(uint32_t)(a))
static uint32_t env_ram_reads, env_ram_misses;
static void (*env_ram_fault)(void);                     /* what the next read ends in / 다음 읽기의 결과 */
static uint32_t env_ram_read(uint32_t a)
{
    void (*fault)(void) = env_ram_fault;

    env_ram_reads++;
    if (fault != NULL) {
        env_ram_fault = NULL;
        fault();
    }
    if (a - KW_DT_DATA_RAM_BASE > KW_DT_DATA_RAM_SIZE - 4u || a % 4u != 0u)
        (void)__atomic_add_fetch(&env_ram_misses, 1, __ATOMIC_RELAXED);
    return ENV_WORD(a);
}

/* ---- data cache: what RAM holds of the area is what was cleaned ----------------------------------------
 * 데이터 캐시를 클린한 내용만 RAM의 해당 영역에 반영된다 */
static uint32_t env_ram_area[sizeof(kw_crash_host_area) / 4u];
static uint32_t env_cleans;
static void env_clean(const void *addr, uint32_t len)
{
    uintptr_t at = (uintptr_t)addr - (uintptr_t)kw_crash_host_area;

    CHECK(at + len == sizeof(kw_crash_host_area));
    memcpy((uint8_t *)env_ram_area + at, addr, len);
    env_cleans++;
}

/* ---- the core: a test can say that a host thread is a core ---------------------------------------------
 * 테스트에서 호스트 스레드를 코어로 지정할 수 있다 */
static __thread uint32_t env_core;                      /* its number + 1; 0: what the simulation says
                                                         * 코어 번호 + 1이다. 0이면 시뮬레이션 값을 쓴다 */
static uint32_t env_core_id(void) { return env_core != 0u ? env_core - 1u : kw_core_id(); }

static uint64_t env_time_us;                            /* 0: the clock of the simulation / 0이면 시뮬레이션 클록을 쓴다 */
static uint64_t env_time(void) { return env_time_us != 0u ? env_time_us : kw_arch_time_us(); }

/* ---- the log: its ring goes to RAM behind the record ----------------------------------------------------
 * 로그 링은 기록 뒤의 RAM에 둔다 */
static uint32_t env_log_syncs;
static void env_log_sync(void)
{
    CHECK(memcmp(env_ram_area, kw_crash_host_area, sizeof(env_ram_area)) == 0 && kw_crash_get(NULL) != NULL);
    (void)__atomic_add_fetch(&env_log_syncs, 1, __ATOMIC_RELAXED);
}

/* ---- a copy of the area: whoever checks it does not read in front of it ----------------------------------
 * 영역의 사본을 검사할 때 그 앞을 읽지 않는다 */
static uintptr_t env_copy;                              /* where it begins; 0: there is none / 시작 위치다. 0이면 없다 */
static uint32_t env_crc32(uint32_t crc, const void *data, uint32_t len)
{
    CHECK((uintptr_t)data >= env_copy || (uintptr_t)data + len <= env_copy);
    return kw_crc32(crc, data, len);
}

#undef KW_VERSION_NUMBER
#define KW_VERSION_NUMBER 0x00010203u
#define kw_reg_read32        env_ram_read
#define kw_arch_dcache_clean env_clean
#define kw_core_id           env_core_id
#define kw_arch_time_us      env_time
#define kw_diag_log_sync     env_log_sync
#define kw_crc32             env_crc32
#ifndef KW_TEST_CRASH_SOURCE            /* the negative control brings one with a defect
                                         * 음성 대조군은 결함이 있는 구현을 제공한다 */
#define KW_TEST_CRASH_SOURCE "../../../subsys/diag/kw_crash.c"
#endif
#include KW_TEST_CRASH_SOURCE
#undef kw_reg_read32
#undef kw_arch_dcache_clean
#undef kw_core_id
#undef kw_arch_time_us
#undef kw_diag_log_sync
#undef kw_crc32

/* A reset: nothing is left of the run but the area, and of that only what is in RAM. reason: KW_BOOT_RESET_*.
 * 리셋하면 실행 내용 중 해당 영역만 남고 그중에서도 RAM에 반영된 내용만 남는다. reason은 KW_BOOT_RESET_*다. */
static void env_reset(uint32_t reason)
{
    memset((void *)(uintptr_t)claims, 0, sizeof(claims));
    memset((void *)(uintptr_t)verdict, 0, sizeof(verdict));
    memset((void *)(uintptr_t)writing, 0, sizeof(writing));
    sealed = counted = 0;
#if KW_CFG_CRASH_SAVE
    saving = 0;
#endif
    CHECK(memcmp(env_ram_area, kw_crash_host_area, sizeof(env_ram_area)) == 0);
    memset(&env_block, 0, sizeof(env_block));
    env_block.version = 1;
    env_block.reset = (uint8_t)reason;
}

/* Power-on: RAM holds `fill`.
 * 전원을 켰을 때 RAM은 `fill`로 채워져 있다. */
static void env_power_on(int fill)
{
    memset(kw_crash_host_area, fill, sizeof(kw_crash_host_area));
    memset(env_ram_area, fill, sizeof(env_ram_area));
    env_reset(KW_BOOT_RESET_POWER);
}

#define env_tail() TAIL

/* A fault of thread `t` at `pc`, with registers that tell which fault they belong to.
 * 스레드 `t`의 `pc`에서 발생한 폴트다. 레지스터 값으로 어떤 폴트인지 구별할 수 있다. */
static kw_fault_info_t env_fault(kw_thread_t *t, uint32_t pc, uint32_t sp)
{
    kw_fault_info_t f;

    memset(&f, 0, sizeof(f));
    f.r0 = f.r1 = f.r2 = f.r3 = f.r12 = pc ^ 0xA5A5A5A5u;
    f.lr = pc + 0x101u;
    f.pc = pc;
    f.sp = sp;
    f.exc_return = 0xFFFFFFFDu;
    f.thread = t;
    f.vector = KW_FAULT_HARD;
    f.from_thread = f.frame_valid = f.recoverable = 1;
    return f;
}

#endif /* CRASH_ENV_H / CRASH_ENV_H 끝 */
