/* kw-rom: command words of the DW MSHC host. Bits of its CMD register: index | 0x40 answer | 0x80 long |
 * 0x100 check CRC | 0x200 data |
 * 0x2000 wait for the previous data | 0x8000 80 initial clocks. CMD0 has no wait bit: it must go out at once,
 * whatever DAT0 shows. scripts/check_insn.py refuses any command that is not in contract 3.1.
 * kw-rom DW MSHC 호스트의 명령 워드다. CMD 레지스터 비트는 index | 0x40 응답 | 0x80 긴 응답 | 0x100 CRC 검사 | 0x200 데이터 |
 * 0x2000 이전 데이터 대기 | 0x8000 초기 80클럭이다. CMD0은 DAT0 상태와 관계없이 즉시 나가야 하므로 대기 비트가 없다.
 * scripts/check_insn.py는 규약 3.1에 없는 명령을 거부한다. */
#define HC_CMD0_INIT 0x8000u
#define HC_CMD0      0u
#define HC_CMD1      (1u | 0x2040u)
#define HC_CMD2      (2u | 0x21C0u)
#define HC_CMD3      (3u | 0x2140u)
#define HC_CMD6      (6u | 0x2140u)
#define HC_CMD7      (7u | 0x2140u)
#define HC_CMD13     (13u | 0x2140u)
#define HC_CMD17     (17u | 0x2340u)
