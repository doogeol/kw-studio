/* PLACEHOLDER chip "kwref_arm": work-arounds for the ROM code, chosen at run time by the ROM version.
 *
 * ROM masks are counted across all chips (contract 9.2), so a range names the same masks on every chip that inherits
 * this table. No ROM bug is known yet: the two entries show the form and touch no hardware.
 * 가상 칩 "kwref_arm"의 ROM 코드 오류를 우회하는 방법을 실행 중에 ROM 버전으로 고른다. ROM 마스크 번호는 모든 칩에 걸쳐
 * 매기므로(규약 9.2) 이 표를 상속하는 모든 칩에서 같은 범위가 같은 마스크를 가리킨다. 아직 알려진 ROM 오류는 없다. 두 항목은
 * 형식만 보여 주며 하드웨어에 접근하지 않는다. */
#include <kw/bl1.h>

#ifndef KWREF_ARM_FIX_TRACE
#define KWREF_ARM_FIX_TRACE(first_rom) ((void)0)     /* a host test defines it to see which entries ran
                                                      * 호스트 테스트가 어떤 항목이 실행되었는지 확인하려고 정의한다. */
#endif

static void fix_rom1_emmc_gate(void)    /* would open the clock gate of the eMMC host, had ROM 1 left it closed
                                         * ROM 1이 eMMC 호스트의 클록 게이트를 닫아 두었다면 여기서 연다. */
{
    KWREF_ARM_FIX_TRACE(1);
}

static void fix_no_rom(void)            /* would set up what the ROM otherwise has done before BL1 runs
                                         * 보통은 BL1 실행 전에 ROM이 해 두는 설정을 여기서 한다. */
{
    KWREF_ARM_FIX_TRACE(0);
}

static const struct { uint16_t first, last; void (*fn)(void); } fixes[] = {
    { 1, 1, fix_rom1_emmc_gate },       /* ROM mask 1 only / ROM 마스크 1에만 해당한다. */
    { 0, 0, fix_no_rom },               /* BL1 started without a ROM of the contract (debugger)
                                         * 규약에 맞는 ROM 없이 BL1을 시작했다(디버거). */
};

void kwref_arm_fixups(uint32_t rom)
{
    for (uint32_t i = 0; i < sizeof(fixes) / sizeof(fixes[0]); i++)
        if (rom >= fixes[i].first && rom <= fixes[i].last)
            fixes[i].fn();
}
