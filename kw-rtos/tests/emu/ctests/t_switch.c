/* Switch statements (dense tables, sparse values, signed and 64-bit selectors, fall through) and
 * function-pointer tables, including a small byte-code interpreter dispatched both ways.
 * switch 문(촘촘한 테이블, 드문드문한 값, 부호 있는 선택값과 64비트 선택값, fall through)과 함수 포인터 테이블을 검사한다. 두
 * 방식으로 명령을 선택하는 작은 바이트코드 인터프리터도 포함한다. */
#include "out.h"

static NOINLINE uint32_t dense(uint32_t x, uint32_t y)
{
    switch (x) {
    case 0: return y + 1;
    case 1: return y - 1;
    case 2: return y * 3;
    case 3: return y ^ 0x5555;
    case 4: return y << 3;
    case 5: return y >> 2;
    case 6: return ~y;
    case 7: return y | 0xF0;
    case 8: return y & 0x0FF0;
    case 9: return y + x;
    case 10: return y - x;
    case 11: return (y << 16) | (y >> 16);
    case 12: return y * y;
    case 13: return 13;
    case 14: return y % 7;
    case 15: return y / 3;
    default: return 0xDEFA017;
    }
}

static NOINLINE int32_t sparse(int32_t x)
{
    switch (x) {
    case -1000000: return 1;
    case -100: return 2;
    case -1: return 3;
    case 0: return 4;
    case 7: return 5;
    case 100: return 6;
    case 1000: return 7;
    case 65536: return 8;
    case 2147483647: return 9;
    default: return -x;
    }
}

static NOINLINE int small_signed(int8_t x)
{
    switch (x) {
    case -3: return 30;
    case -2: return 20;
    case -1: return 10;
    case 0: return 0;
    case 1: return 11;
    case 2: return 22;
    case 3: return 33;
    case 4: return 44;
    default: return x * 2;
    }
}

static NOINLINE int wide(uint64_t x)
{
    switch (x) {
    case 0: return 1;
    case 0xFFFFFFFF: return 2;
    case 0x100000000: return 3;
    case 0x100000001: return 4;
    case 0xFFFFFFFFFFFFFFFF: return 5;
    default: return 0;
    }
}

static NOINLINE uint32_t fall(unsigned x)       /* fall through on purpose / 의도적으로 다음 case로 넘어간다. */
{
    uint32_t r = 0;
    switch (x & 7) {
    case 7: r += 7;     /* fall through */
    case 6: r += 6;     /* fall through */
    case 5: r += 5;     /* fall through */
    case 4: r += 4;
        break;
    case 3: r += 3;     /* fall through */
    case 2: r += 2;     /* fall through */
    case 1: r += 1;     /* fall through */
    default: r += 100;
    }
    return r;
}

static NOINLINE uint32_t nested(unsigned a, unsigned b)
{
    switch (a % 3) {
    case 0:
        switch (b % 4) {
        case 0: return 1;
        case 1: return 2;
        case 2: return 3;
        }
        return 4;
    case 1:
        return b % 2 ? 5 : 6;
    }
    return 7 + b % 5;
}

/* a stack machine: PUSH n, ADD, SUB, MUL, XOR, DUP, SWAP, ROT13 (rotate left by 13), JNZ back, HALT
 * 스택 머신 명령은 PUSH n, ADD, SUB, MUL, XOR, DUP, SWAP, ROT13(왼쪽으로 13비트 회전), JNZ back, HALT다. */
enum { PUSH, ADD, SUB, MUL, XOR, DUP, SWAP, ROL, DEC_JNZ, HALT };

struct vm {
    uint32_t stack[16];
    int sp;
    int pc;
    uint32_t counter;
    const uint8_t *code;
};

static void op_push(struct vm *m) { m->stack[m->sp++] = m->code[m->pc++]; }
static void op_add(struct vm *m) { m->sp--; m->stack[m->sp - 1] += m->stack[m->sp]; }
static void op_sub(struct vm *m) { m->sp--; m->stack[m->sp - 1] -= m->stack[m->sp]; }
static void op_mul(struct vm *m) { m->sp--; m->stack[m->sp - 1] *= m->stack[m->sp]; }
static void op_xor(struct vm *m) { m->sp--; m->stack[m->sp - 1] ^= m->stack[m->sp]; }
static void op_dup(struct vm *m) { m->stack[m->sp] = m->stack[m->sp - 1]; m->sp++; }
static void op_swap(struct vm *m)
{
    uint32_t t = m->stack[m->sp - 1];
    m->stack[m->sp - 1] = m->stack[m->sp - 2];
    m->stack[m->sp - 2] = t;
}
static void op_rol(struct vm *m)
{
    uint32_t v = m->stack[m->sp - 1];
    m->stack[m->sp - 1] = v << 13 | v >> 19;
}
static void op_dec_jnz(struct vm *m)
{
    int target = m->code[m->pc++];
    if (--m->counter)
        m->pc = target;
}

static void (*const handlers[])(struct vm *) = {
    op_push, op_add, op_sub, op_mul, op_xor, op_dup, op_swap, op_rol, op_dec_jnz,
};

static NOINLINE uint32_t run_table(const uint8_t *code, uint32_t loops)
{
    struct vm m = { .code = code, .counter = loops };
    while (code[m.pc] != HALT)
        handlers[code[m.pc++]](&m);
    return m.stack[m.sp - 1];
}

static NOINLINE uint32_t run_switch(const uint8_t *code, uint32_t loops)
{
    uint32_t stack[16], t;
    int sp = 0, pc = 0;
    for (;;) {
        switch (code[pc++]) {
        case PUSH: stack[sp++] = code[pc++]; break;
        case ADD: sp--; stack[sp - 1] += stack[sp]; break;
        case SUB: sp--; stack[sp - 1] -= stack[sp]; break;
        case MUL: sp--; stack[sp - 1] *= stack[sp]; break;
        case XOR: sp--; stack[sp - 1] ^= stack[sp]; break;
        case DUP: stack[sp] = stack[sp - 1]; sp++; break;
        case SWAP: t = stack[sp - 1]; stack[sp - 1] = stack[sp - 2]; stack[sp - 2] = t; break;
        case ROL: stack[sp - 1] = stack[sp - 1] << 13 | stack[sp - 1] >> 19; break;
        case DEC_JNZ:
            if (--loops)
                pc = code[pc];
            else
                pc++;
            break;
        default:
            return stack[sp - 1];
        }
    }
}

typedef uint32_t (*binary)(uint32_t, uint32_t);
static uint32_t f_add(uint32_t a, uint32_t b) { return a + b; }
static uint32_t f_sub(uint32_t a, uint32_t b) { return a - b; }
static uint32_t f_mul(uint32_t a, uint32_t b) { return a * b; }
static uint32_t f_and(uint32_t a, uint32_t b) { return a & b; }
static uint32_t f_max(uint32_t a, uint32_t b) { return a > b ? a : b; }

int test_main(void)
{
    static const uint8_t program[] = {
        PUSH, 1, PUSH, 7,                               /* acc, k / acc와 k */
        DUP, PUSH, 3, MUL, PUSH, 5, ADD, SWAP,          /* 4: k*3+5 under k / 4번에서 k 아래에 k*3+5가 있다. */
        ROL, XOR, DUP, PUSH, 9, SUB, DEC_JNZ, 4, ADD, HALT,
    };
    static const binary table[] = { f_add, f_sub, f_mul, f_and, f_max };
    uint32_t h = 0;
    for (uint32_t i = 0; i < 40; i++)
        h = mix(h, dense(opaque(i) % 18, i * 0x01010101 + 5));
    out_kv("dense", h);
    static const int32_t probes[] = { -1000000, -100, -1, 0, 7, 100, 1000, 65536, 2147483647, 5, -7, 999, 65535 };
    for (unsigned i = h = 0; i < sizeof(probes) / sizeof(probes[0]); i++)
        h = mix(h, (uint32_t)sparse((int32_t)opaque((uint32_t)probes[i])));
    out_kv("sparse", h);
    for (int i = (h = 0, -8); i < 8; i++)
        h = mix(h, (uint32_t)small_signed((int8_t)opaque((uint32_t)i)));
    out_kv("signed", h);
    h = (uint32_t)(wide(opaque64(0)) | wide(opaque64(0xFFFFFFFF)) << 4 | wide(opaque64(0x100000000)) << 8 |
                   wide(opaque64(0x100000001)) << 12 | wide(opaque64(0xFFFFFFFFFFFFFFFF)) << 16 |
                   wide(opaque64(0x200000000)) << 20);
    out_kv("wide", h);
    for (unsigned i = h = 0; i < 16; i++)
        h = mix(h, fall(opaque(i)) + nested(i, opaque(i) * 7));
    out_kv("fall+nested", h);
    for (unsigned i = h = 0; i < 25; i++)
        h = mix(h, table[opaque(i) % 5](i * 0x10001, h | 3));
    out_kv("pointers", h);
    out_kv("vm(table)", run_table(program, opaque(9)));
    out_kv("vm(switch)", run_switch(program, opaque(9)));
    return run_table(program, 5) == run_switch(program, 5) ? 0 : 1;
}
