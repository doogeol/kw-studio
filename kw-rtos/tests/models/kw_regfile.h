/* Register file: the table-driven part of a behavioural model. A table says what each register is,
 * two callbacks add behaviour. Violations reported by itself: an offset without a register, an access
 * of another width, a write to a register without a writable bit, a 1 written to a read-only or
 * reserved bit. It depends only on kw_sim_model.h.
 * 레지스터 파일은 동작 모델에서 테이블을 따르는 부분이다. 테이블은 각 레지스터를 정의하고 두 콜백은 동작을 추가한다.
 * 레지스터가 없는 오프셋 접근, 지정된 폭과 다른 접근, 쓸 수 있는 비트가 없는 레지스터에 쓰기, 읽기 전용 또는 예약 비트에 1
 * 쓰기를 자체적으로 위반으로 보고한다. kw_sim_model.h에만 의존한다. */
#ifndef KW_REGFILE_H
#define KW_REGFILE_H

#include <stdint.h>
#include "kw_sim_model.h"

/* One register. A bit in none of the masks is read-only: a 1 written to it is a violation.
 * 레지스터 하나다. 어떤 마스크에도 없는 비트는 읽기 전용이며 1을 쓰면 위반이다. */
struct kw_regdef {
    uint16_t off;           /* byte offset in the model; a multiple of width / 모델 안의 바이트 오프셋으로 width의 배수다. */
    uint8_t  width;         /* 1, 2 or 4: the only access width the register takes
                             * 레지스터가 허용하는 유일한 접근 폭으로 1, 2, 4 중 하나다. */
    uint32_t reset;         /* value after reset / 리셋 후의 값 */
    uint32_t rw;            /* written by the driver and read back / 드라이버가 쓰고 다시 읽는 비트 */
    uint32_t w1c;           /* cleared by writing 1 / 1을 쓰면 지워진다. */
    uint32_t wo;            /* write-only (strobes, FIFO data): given to on_write, never stored, read as 0
                             * 쓰기 전용 비트(스트로브, FIFO 데이터)다. on_write에 전달하며 저장하지 않고 0으로 읽힌다. */
    uint32_t rc;            /* cleared by reading / 읽으면 지워진다. */
    uint32_t ign;           /* read-only bits that a read-modify-write may write back: no violation
                             * 읽고 수정한 뒤 다시 써도 위반이 아닌 읽기 전용 비트 */
};

struct kw_regfile {
    const struct kw_regdef *defs;
    uint32_t ndefs;
    uint32_t *val;                  /* current values: one word per definition, memory of the model
                                     * 현재 값이다. 모델의 메모리에 정의당 한 워드씩 둔다. */
    const struct kw_sim_env *env;
    void *owner;                    /* the model, for the callbacks / 콜백에 전달할 모델 */
    /* May be NULL. on_write: after the update; old = stored value before, val = what was written.
     * on_read: returns what the driver sees; val = stored value.
     * NULL일 수 있다. on_write는 갱신 후에 호출하며 old는 기존 저장값, val은 쓴 값이다. on_read는 드라이버가 보는 값을
     * 반환하고 val은 저장된 값이다. */
    void     (*on_write)(struct kw_regfile *f, uint32_t off, uint32_t old, uint32_t val);
    uint32_t (*on_read)(struct kw_regfile *f, uint32_t off, uint32_t val);
    uint32_t nread, nwrite;         /* accepted accesses / 허용된 접근 횟수 */
    uint8_t  mode;                  /* KW_REGFILE_* / KW_REGFILE_* 값 */
};
#define KW_REGFILE_LIVE   0u
#define KW_REGFILE_DEAD   1u        /* power is gone: reads give all ones, writes are ignored
                                     * 전원이 끊겼다. 읽으면 모든 비트가 1이고 쓰기는 무시된다. */
#define KW_REGFILE_FROZEN 2u        /* stuck: reads give the last values, writes are ignored
                                     * 멈춘 상태다. 읽으면 마지막 값이 나오고 쓰기는 무시된다. */

/* val must have ndefs words. Sets every register to its reset value.
 * val에 ndefs개 워드가 있어야 한다. 모든 레지스터를 리셋값으로 설정한다. */
void kw_regfile_init(struct kw_regfile *f, const struct kw_regdef *defs, uint32_t ndefs, uint32_t *val,
                     const struct kw_sim_env *env, void *owner);
void kw_regfile_reset(struct kw_regfile *f);        /* reset values, counters 0, mode LIVE; callbacks stay
                                                     * 레지스터는 리셋값, 카운터는 0, 모드는 LIVE로 설정한다. 콜백은 그대로
                                                     * 둔다. */

/* The driver's accesses: called from the read and write operations of the model.
 * 모델의 읽기와 쓰기 연산에서 호출해 드라이버의 접근을 처리한다. */
uint32_t kw_regfile_read(struct kw_regfile *f, uint32_t off, uint32_t width);
void     kw_regfile_write(struct kw_regfile *f, uint32_t off, uint32_t width, uint32_t val);

/* The model's own view of a register that exists: no check, no callback, no side effect.
 * 모델이 존재하는 레지스터를 직접 다룬다. 검사와 콜백, 부수 효과가 없다. */
uint32_t kw_regfile_get(const struct kw_regfile *f, uint32_t off);
void     kw_regfile_set(struct kw_regfile *f, uint32_t off, uint32_t val);

#endif /* KW_REGFILE_H / KW_REGFILE_H 헤더 가드 */
