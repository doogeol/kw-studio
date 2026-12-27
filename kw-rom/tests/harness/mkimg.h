/* Host tests: builds image files (= slot contents, contract 2.1) from a description, good ones and broken ones.
 * 호스트 테스트에서 설명을 바탕으로 정상 및 손상된 이미지 파일(slot 내용, 규약 2.1)을 만든다. */
#ifndef MKIMG_H
#define MKIMG_H
#include <stdint.h>

#define IMG_FILE_MAX (4096u + 454656u + 4096u)

struct img {                            /* names and meaning of contract 2.2; img_init() gives a good image
                                         * 이름과 의미는 규약 2.2를 따른다. img_init()은 정상 이미지를 만든다. */
    uint32_t magic;
    uint8_t  hdr_version, type, cpu, n_ids;
    uint16_t flags_opt, flags_req;
    uint32_t size, load, entry, version, rollback, min_bl1;
    uint16_t min_rom, sig_size;
    uint32_t stamp;
    uint32_t ids[8];                    /* chip id | board id << 16 / 칩 ID | 보드 ID << 16 */
    uint8_t  reserved;                  /* value of every reserved byte / 모든 예약 바이트의 값 */
    int      confirmed;                 /* state word 0 as contract 2.5 says / 규약 2.5의 상태 워드 0 */
    uint32_t state_xor;                 /* spoils that word / 해당 워드를 손상시킨다 */
    uint32_t claim;                     /* payload_size in the header when it is not the truth; 0 = `size`
                                         * 실제와 다른 값을 넣을 때의 헤더 payload_size다. 0이면 `size`다. */
    int      bad_payload;               /* one bit of the stored payload is wrong / 저장된 페이로드의 한 비트가 틀리다 */
    uint32_t hdr_crc_xor;               /* spoils the header CRC / 헤더 CRC를 손상시킨다 */
};

/* A small good image for a slot: 1..2 BL1, 3..4 firmware, 0 (stream) firmware. Every slot loads to a place of its own,
 * so RAM shows which images were loaded.
 * slot용 소형 정상 이미지다. 1..2는 BL1, 3..4는 펌웨어, 0(스트림)도 펌웨어다. slot마다 다른 위치에 로드하므로 RAM을 보면 어떤
 * 이미지가 로드됐는지 알 수 있다. */
void     img_init(struct img *i, uint32_t slot, uint32_t version);
uint32_t img_len(const struct img *i);                  /* bytes of the file, padding included / 패딩을 포함한 파일 바이트 수 */
uint32_t img_build(uint8_t *file, const struct img *i); /* writes the file, returns its header CRC
                                                         * 파일을 쓰고 헤더 CRC를 반환한다 */
uint32_t img_put(uint32_t medium, uint32_t slot, const struct img *i);  /* the same into a slot / 같은 작업을 slot에 수행한다 */
/* Shorthand: a good image of that version in a slot.
 * 지정한 버전의 정상 이미지를 slot에 넣는 단축 함수다. */
void     put(uint32_t medium, uint32_t slot, uint32_t version, int confirmed);

/* CRC-32 (IEEE 802.3) in the plain bitwise form, to compare the ROM's with: contract 1.
 * ROM의 계산 결과와 비교할 기본 비트 단위 CRC-32(IEEE 802.3) 구현이다(규약 1). */
uint32_t t_crc32(const void *p, uint32_t len);
uint32_t get32(const uint8_t *p);
void     put32(uint8_t *p, uint32_t v);
#endif
