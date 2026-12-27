/* kw-bl1, DW MSHC command words: index | 0x40 answer | 0x80 long | 0x100 check CRC | 0x200 data | 0x400 write |
 * 0x2000 wait for the previous data | 0x8000 initialisation clocks. CMD0 goes out at once.
 * kw-bl1의 DW MSHC 명령 워드는 인덱스 | 0x40 응답 | 0x80 긴 응답 | 0x100 CRC 검사 | 0x200 데이터 | 0x400 쓰기 | 0x2000 이전
 * 데이터 대기 | 0x8000 초기화 클록으로 구성된다. CMD0은 즉시 보낸다. */
#define HC_CMD0_INIT 0x8000u
#define HC_CMD0      0u
#define HC_CMD1      (1u | 0x2040u)
#define HC_CMD2      (2u | 0x21C0u)
#define HC_CMD3      (3u | 0x2140u)
#define HC_CMD6      (6u | 0x2140u)
#define HC_CMD7      (7u | 0x2140u)
#define HC_CMD13     (13u | 0x2140u)
#define HC_CMD17     (17u | 0x2340u)
#define HC_CMD23     (23u | 0x2140u)
#define HC_CMD24     (24u | 0x2740u)
#define HC_CMD25     (25u | 0x2740u)
