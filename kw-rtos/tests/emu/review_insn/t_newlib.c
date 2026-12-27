/* Library code that is not part of this project - the soft-float routines of libgcc, and newlib with its Cortex-M0
 * assembler versions of memcpy() and friends - against the libraries of the host.  Only operations with one correct
 * result are used: IEEE 754 arithmetic, square root, conversions, exact functions, correctly rounded text.
 * 외부 라이브러리 코드를 호스트 라이브러리와 비교한다. libgcc의 소프트웨어 부동소수점 루틴과 memcpy() 등의 Cortex-M0 어셈블리
 * 구현을 포함한 newlib가 대상이다. 정답이 하나인 연산만 쓴다. IEEE 754 산술, 제곱근, 변환, 결과가 정확한 함수, 올바르게
 * 반올림한 텍스트다. */
#include <math.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef __arm__
#include <sys/stat.h>
static void put(const char *s) { while (*s) *(volatile uint32_t *)0x40000000 = (uint8_t)*s++; }
int test_main(void);
void *_sbrk(int n) { static char heap[0x8000]; static int used; used += n; return heap + used - n; }
int _write(int f, char *p, int n) { (void)f; (void)p; return n; }
int _read(int f, char *p, int n) { (void)f; (void)p; (void)n; return 0; }
int _close(int f) { (void)f; return -1; }
int _lseek(int f, int o, int w) { (void)f; (void)o; (void)w; return 0; }
int _fstat(int f, struct stat *s) { (void)f; s->st_mode = S_IFCHR; return 0; }
int _isatty(int f) { (void)f; return 1; }
int _getpid(void) { return 1; }
int _kill(int p, int s) { (void)p; (void)s; return -1; }
void _exit(int code) { *(volatile uint32_t *)0x40000004 = 0xE000 | code; for (;;) { } }
#else
static void put(const char *s) { fputs(s, stdout); }
int test_main(void);
int main(void) { return test_main(); }
#endif

static void show(const char *format, ...)
{
    char line[256];
    va_list args;
    va_start(args, format);
    vsnprintf(line, sizeof line, format, args);
    va_end(args);
    put(line);
}

static uint32_t state = 2463534242u;
static uint32_t rnd(void) { state ^= state << 13; state ^= state >> 17; return state ^= state << 5; }
static uint32_t hash;
static void mix(uint32_t v) { hash = (hash ^ v) * 16777619u; hash = hash << 13 | hash >> 19; }
static double d_of(uint64_t u) { double d; memcpy(&d, &u, 8); return d; }
static float f_of(uint32_t u) { float f; memcpy(&f, &u, 4); return f; }
static void mix_d(double d) { uint64_t u; if (d != d) d = 0.5; memcpy(&u, &d, 8); mix((uint32_t)u); mix((uint32_t)(u >> 32)); }
static void mix_f(float f) { uint32_t u; if (f != f) f = 0.5f; memcpy(&u, &f, 4); mix(u); }

static const uint64_t doubles[] = {
    0, 0x8000000000000000, 0x3FF0000000000000, 0xBFF0000000000000, 0x3FB999999999999A, 0x4330000000000000,
    0x433FFFFFFFFFFFFF, 0x4340000000000000, 0x7FEFFFFFFFFFFFFF, 0x0010000000000000, 0x000FFFFFFFFFFFFF, 1,
    0x7FF0000000000000, 0xFFF0000000000000, 0x7FF8000000000000, 0x3FE0000000000000, 0x3FEFFFFFFFFFFFFF,
    0x41DFFFFFFFC00000, 0xC1E0000000000000, 0x41EFFFFFFFE00000, 0x43DFFFFFFFFFFFFF, 0xC3E0000000000000, 0x4008000000000000,
};
#define COUNT(a) (sizeof(a) / sizeof((a)[0]))

static void arithmetic(double a, double b, float x, float y)
{
    volatile double p = a, q = b;               /* no evaluation by the compiler / 컴파일러가 미리 계산하지 못하게 한다. */
    volatile float s = x, t = y;
    mix_d(p + q); mix_d(p - q); mix_d(p * q); mix_d(p / q);
    mix_f(s + t); mix_f(s - t); mix_f(s * t); mix_f(s / t);
    mix((p < q) | (p <= q) << 1 | (p == q) << 2 | (p != q) << 3 | (p > q) << 4 | (p >= q) << 5 | (isunordered(p, q) != 0) << 6);
    mix((s < t) | (s <= t) << 1 | (s == t) << 2 | (s != t) << 3 | (s > t) << 4 | (s >= t) << 5 | (isunordered(s, t) != 0) << 6);
    mix_f((float)p); mix_d((double)s);
    if (fabs(p) < 2147483647.0) mix((uint32_t)(int32_t)p);
    if (p > -1.0 && p < 4294967295.0) mix((uint32_t)p);
    if (fabs(p) < 9.2e18) { int64_t v = (int64_t)p; mix((uint32_t)v); mix((uint32_t)(v >> 32)); mix_d((double)v); mix_f((float)v); }
    if (p > -1.0 && p < 1.8e19) { uint64_t v = (uint64_t)p; mix((uint32_t)v); mix((uint32_t)(v >> 32)); mix_d((double)v); }
    if (p == p) { mix_d(floor(p)); mix_d(ceil(p)); mix_d(sqrt(fabs(p))); mix_f(sqrtf(fabsf(s) == fabsf(s) ? fabsf(s) : 1)); }
}

static void test_float(void)
{
    for (size_t i = 0; i < COUNT(doubles); i++) {
        hash = 0;
        for (size_t j = 0; j < COUNT(doubles); j++) {
            double a = d_of(doubles[i]), b = d_of(doubles[j]);
            arithmetic(a, b, (float)a, (float)b);
        }
        show("special %d: %08lx\n", (int)i, (unsigned long)hash);
    }
    for (int block = 0; block < 40; block++) {
        hash = 0;
        for (int i = 0; i < 60; i++) {
            uint64_t a = (uint64_t)rnd() << 32 | rnd(), b = (uint64_t)rnd() << 32 | rnd();
            if (i & 1)                          /* exponents close together: rounding, cancellation
                                                 * 지수가 비슷한 경우 반올림과 상쇄를 확인한다. */
                b = (a & 0x7FF0000000000000) + ((uint64_t)(rnd() % 5) << 52) + (b & 0x800FFFFFFFFFFFFF);
            arithmetic(d_of(a), d_of(b), f_of((uint32_t)a), f_of((uint32_t)(b >> 7)));
        }
        show("random %d: %08lx\n", block, (unsigned long)hash);
    }
    for (int i = 0; i < 200; i++) {
        int e = (int)(rnd() % 400) - 200, exponent;
        double d = ldexp((double)(int32_t)rnd(), e), fraction = frexp(d, &exponent), whole;
        hash = 0;
        mix_d(d); mix_d(fraction); mix((uint32_t)exponent); mix_d(modf(d, &whole)); mix_d(whole); mix_d(fmod(d, 3.7)); mix_d(rint(fmod(d, 1e6)));
        show("exact %08lx  %.17g %.3f %e\n", (unsigned long)hash, d, fmod(d, 1e9), d);
    }
}

static void test_text(void)
{
    static const char *const numbers[] = {"0.1", "1e23", "9007199254740993", "2.2250738585072011e-308", "4.9406564584124654e-324",
        "1.7976931348623157e308", "123456789012345678901234567890", "-3.14159265358979323846", "0.5000000000000000277", "1e-7"};
    for (size_t i = 0; i < COUNT(numbers); i++) {
        hash = 0;
        mix_d(strtod(numbers[i], NULL)); mix_f(strtof(numbers[i], NULL));
        show("%s -> %08lx %.17g %g\n", numbers[i], (unsigned long)hash, strtod(numbers[i], NULL), strtod(numbers[i], NULL));
    }
    show("%d %+d %u %x %#x %08X %lld %llu %5d|%-5d|%05d %c %s %.3s %%\n", -42, 42, 4000000000u, 0xBEEFu, 0xBEEFu, 0xCAFEu,
         -1234567890123456789LL, 18446744073709551615ULL, 77, 77, 77, 'x', "text", "truncated");
    show("%ld %lu %ld\n", strtol("-0x7fffffff", NULL, 16), strtoul("4294967295", NULL, 10), strtol("  0755xyz", NULL, 0));
}

static int by_value(const void *a, const void *b)
{
    int32_t x = *(const int32_t *)a, y = *(const int32_t *)b;
    return x < y ? -1 : x > y;
}

static void test_memory(void)
{
    static uint8_t a[160], b[160];
    static int32_t numbers[300];
    for (int n = 0; n < 70; n++)
        for (int from = 0; from < 4; from++)
            for (int to = 0; to < 4; to++) {
                for (size_t i = 0; i < sizeof a; i++) { a[i] = (uint8_t)rnd(); b[i] = (uint8_t)(i * 7); }
                memcpy(b + 40 + to, a + 40 + from, (size_t)n);
                memmove(a + 8 + to, a + 20 + from, (size_t)n);
                memmove(a + 80 + from, a + 70 + to, (size_t)n);
                memset(b + 8 + from, n, (size_t)(n / 3));
                for (size_t i = 0; i < sizeof a; i++) mix(a[i] | (uint32_t)b[i] << 8);
                mix((uint32_t)(memcmp(a + from, b + to, (size_t)n) < 0));
                a[60 + n + from] = 0;
                mix((uint32_t)strlen((char *)a + 60 + from));
                memcpy(b + 60 + to, a + 60 + from, (size_t)n + 1);
                mix((uint32_t)strcmp((char *)b + 60 + to, (char *)a + 60 + from) + 1);
                b[60 + to + n / 2]++;
                mix((uint32_t)(strcmp((char *)b + 60 + to, (char *)a + 60 + from) > 0));
                mix(memchr(a, n, sizeof a) ? (uint32_t)((uint8_t *)memchr(a, n, sizeof a) - a) : 999);
            }
    show("memory %08lx\n", (unsigned long)hash);
    for (size_t i = 0; i < COUNT(numbers); i++) numbers[i] = (int32_t)rnd() >> (i % 20);
    qsort(numbers, COUNT(numbers), sizeof numbers[0], by_value);
    for (size_t i = 0; i < COUNT(numbers); i++) mix((uint32_t)numbers[i]);
    show("qsort %08lx %d %d\n", (unsigned long)hash, (int)numbers[0], (int)numbers[299]);
}

int test_main(void)
{
    test_float();
    test_text();
    test_memory();
    put("done\n");
    return 0;
}
