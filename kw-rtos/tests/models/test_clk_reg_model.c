/* Self test of the model of register-described clocks: what it does with accesses that a driver must not make, and the
 * controls that the tests of the clock class rely on.
 * 레지스터로 기술한 클록 모델의 자체 테스트다. 드라이버가 해서는 안 되는 접근을 어떻게 처리하는지, 클록 클래스 테스트가
 * 사용하는 제어 기능이 올바른지 확인한다. */
#include <stdio.h>
#include "clk_reg_model.h"

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

static uint32_t violations;
static void violation(void *host, const char *what, uint32_t a, uint32_t b)
{
    (void)host; (void)what; (void)a; (void)b;
    violations++;
}
static const struct kw_sim_env env = { .violation = violation };
static struct clk_reg_model m;

static uint32_t rd(uint32_t off, uint32_t width) { return clk_reg_model_desc.ops->read(&m, off, width); }
static void wr(uint32_t off, uint32_t width, uint32_t val) { clk_reg_model_desc.ops->write(&m, off, width, val); }

int main(void)
{
    uint32_t i;

    for (i = 0; i < sizeof m; i++)
        ((unsigned char *)&m)[i] = 0xA5;
    CHECK(clk_reg_model_desc.size == sizeof m);
    clk_reg_model_desc.init(&m, &env, NULL);
    for (i = 0; i < CLK_REG_MODEL_REGS; i++)
        CHECK(rd(4u * i, 4) == 0u);
    for (i = 0; i < CLK_REG_MODEL_REGS; i++)
        wr(4u * i, 4, ~i);
    for (i = 0; i < CLK_REG_MODEL_REGS; i++)
        CHECK(rd(4u * i, 4) == ~i && clk_reg_model_get(&m, 4u * i) == ~i);
    CHECK(m.nread == 128u && m.nwrite == 64u && violations == 0u);
    CHECK(clk_reg_model_bit(&m, 4, 0) == 0 && clk_reg_model_bit(&m, 4, 1) == 1 && clk_reg_model_bit(&m, 4, 31) == 1);

    clk_reg_model_clear(&m);
    wr(0x10, 4, 5);
    wr(0x10, 4, 4);
    CHECK(m.nread == 0u && m.nwrite == 2u);
    CHECK(m.log[0].off == 0x10u && m.log[0].old == ~4u && m.log[0].val == 5u && m.log[1].old == 5u && m.log[1].val == 4u);
    clk_reg_model_set(&m, 0x10, 9);
    CHECK(rd(0x10, 4) == 9u && m.nwrite == 2u);
    for (i = 0; i < 100u; i++)
        wr(0x20, 4, i);                         /* more than the log holds / 로그 용량을 넘긴다. */
    CHECK(m.nwrite == 102u && m.log[63].val == 61u && violations == 0u);

    CHECK(rd(0x10, 1) == 0u && rd(0x12, 4) == 0u && rd(0x100, 4) == 0u && violations == 3u);
    wr(0x10, 2, 1);
    CHECK(violations == 4u && rd(0x10, 4) == 9u);

    clk_reg_model_freeze(&m);
    wr(0x10, 4, 1);
    CHECK(rd(0x10, 4) == 9u);
    clk_reg_model_kill(&m);
    wr(0x10, 4, 1);
    CHECK(rd(0x10, 4) == 0xFFFFFFFFu && clk_reg_model_get(&m, 0x10) == 9u && violations == 4u);
    clk_reg_model_init(&m, &env, NULL);
    CHECK(rd(0x10, 4) == 0u);
    printf("1 cores, %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
