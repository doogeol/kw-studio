/* Recursion: plain, mutual, deep, with arrays and with an expression parser (no setjmp anywhere).
 * 일반 재귀, 상호 재귀, 깊은 재귀, 배열과 식 파서를 쓰는 재귀다. 어디서도 setjmp를 쓰지 않는다. */
#include "out.h"

static NOINLINE uint32_t fib(uint32_t n)
{
    return n < 2 ? n : fib(n - 1) + fib(n - 2);
}

static NOINLINE uint32_t ackermann(uint32_t m, uint32_t n)
{
    if (m == 0)
        return n + 1;
    if (n == 0)
        return ackermann(m - 1, 1);
    return ackermann(m - 1, ackermann(m, n - 1));
}

static uint32_t moves, move_hash;

static NOINLINE void hanoi(int n, int from, int to, int via)
{
    if (n == 0)
        return;
    hanoi(n - 1, from, via, to);
    moves++;
    move_hash = mix(move_hash, (uint32_t)(n << 8 | from << 4 | to));
    hanoi(n - 1, via, to, from);
}

static NOINLINE int is_odd(uint32_t n);
static NOINLINE int is_even(uint32_t n)
{
    return n == 0 ? 1 : is_odd(n - 1);
}
static NOINLINE int is_odd(uint32_t n)
{
    return n == 0 ? 0 : is_even(n - 1);
}

static NOINLINE uint32_t depth_sum(uint32_t n, uint32_t salt)       /* not a tail call: uses the stack
     * 꼬리 호출이 아니므로 스택을 쓴다. */
{
    volatile uint32_t local = n ^ salt;
    if (n == 0)
        return salt;
    return depth_sum(n - 1, salt * 31 + 1) + local;
}

/* recursive descent: expr = term {(+|-) term}, term = factor {(*|/|%) factor}, factor = number | (expr) | -factor
 * 재귀 하강 방식이다. expr = term {(+|-) term}, term = factor {(*|/|%) factor}, factor = number | (expr) | -factor */
static const char *cursor;
static int32_t expression(void);

static int32_t factor(void)
{
    if (*cursor == '(') {
        cursor++;
        int32_t v = expression();
        cursor++;                           /* ')' */
        return v;
    }
    if (*cursor == '-') {
        cursor++;
        return -factor();
    }
    int32_t v = 0;
    while (*cursor >= '0' && *cursor <= '9')
        v = v * 10 + (*cursor++ - '0');
    return v;
}

static int32_t term(void)
{
    int32_t v = factor();
    for (;;) {
        char op = *cursor;
        if (op != '*' && op != '/' && op != '%')
            return v;
        cursor++;
        int32_t rhs = factor();
        v = op == '*' ? v * rhs : rhs == 0 ? 0 : op == '/' ? v / rhs : v % rhs;
    }
}

static int32_t expression(void)
{
    int32_t v = term();
    for (;;) {
        char op = *cursor;
        if (op != '+' && op != '-')
            return v;
        cursor++;
        int32_t rhs = term();
        v = op == '+' ? v + rhs : v - rhs;
    }
}

static NOINLINE int32_t evaluate(const char *text)
{
    cursor = text;
    return expression();
}

static int queens_count;
static uint8_t column[8];

static NOINLINE void queens(int row, int n)
{
    if (row == n) {
        queens_count++;
        return;
    }
    for (int c = 0; c < n; c++) {
        int ok = 1;
        for (int r = 0; r < row; r++)
            if (column[r] == c || column[r] - c == row - r || c - column[r] == row - r)
                ok = 0;
        if (ok) {
            column[row] = (uint8_t)c;
            queens(row + 1, n);
        }
    }
}

static uint32_t perm_hash;

static NOINLINE void permute(uint8_t *v, int k, int n)
{
    if (k == n) {
        uint32_t h = 0;
        for (int i = 0; i < n; i++)
            h = h * 7 + v[i];
        perm_hash = mix(perm_hash, h);
        return;
    }
    for (int i = k; i < n; i++) {
        uint8_t t = v[k];
        v[k] = v[i];
        v[i] = t;
        permute(v, k + 1, n);
        t = v[k];
        v[k] = v[i];
        v[i] = t;
    }
}

int test_main(void)
{
    uint8_t items[6] = { 1, 2, 3, 4, 5, 6 };
    out_kv("fib", fib(opaque(QUICK ? 15 : 19)));
    out_kv("ackermann", ackermann(opaque(2), 3) << 16 | ackermann(opaque(3), QUICK ? 2 : 3));
    hanoi((int)opaque(QUICK ? 7 : 10), 1, 3, 2);
    out_kv("hanoi moves", moves);
    out_kv("hanoi order", move_hash);
    out_kv("parity", (uint32_t)(is_even(opaque(500)) << 4 | is_odd(opaque(501)) << 3 | is_even(opaque(7)) << 2 |
                               is_odd(opaque(0)) << 1 | is_even(opaque(0))));
    out_kv("deep", depth_sum(opaque(QUICK ? 500 : 3000), 3));
    out_kv("expr1", (uint32_t)evaluate("1+2*3"));
    out_kv("expr2", (uint32_t)evaluate("(1+2)*(3+4)*(5-(6-7))"));
    out_kv("expr3", (uint32_t)evaluate("-(100/7)+100%7-(-3*-(2+((4)))))"));
    out_kv("expr4", (uint32_t)evaluate("((((((((1+1)*2)*3)*4)*5)*6)*7)*8)-9/0"));
    queens(0, (int)opaque(QUICK ? 5 : 6));
    out_kv("queens", (uint32_t)queens_count);
    permute(items, 0, (int)opaque(QUICK ? 4 : 6));
    out_kv("permutations", perm_hash);
    return 0;
}
