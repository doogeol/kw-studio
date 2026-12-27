/* The host CPU as a reference: this program executes 32-bit AArch64 instructions whose results and NZCV flags are
 * defined exactly like those of the ARMv6-M instructions (both use AddWithCarry()).  It reads records of three words
 * (a, b, carry in) and writes for every operation two words: the result and NZCV.  A last block of 14 * 16 words
 * tells for every condition and every NZCV value whether the condition holds.
 * 호스트 CPU를 기준으로 삼는다. 이 프로그램은 결과와 NZCV 플래그 정의가 ARMv6-M 명령과 같은 AArch64의 32비트 명령을
 * 실행한다(둘 다 AddWithCarry() 사용). 3워드 레코드(a, b, 입력 캐리)를 읽어 연산마다 결과와 NZCV 두 워드를 쓴다. 마지막 14 *
 * 16워드 블록은 각 조건과 NZCV 값의 조합에서 조건이 성립하는지 알려 준다. */
#include <stdint.h>
#include <stdio.h>

#define RUN(insn) do { uint64_t flags_; uint32_t result_; \
    __asm__ volatile("msr nzcv, %x3\n\t" insn "\n\tmrs %x1, nzcv" \
                     : "=&r"(result_), "=&r"(flags_) : "r"(a), "r"(carry << 29), "r"(b) : "cc"); \
    uint32_t record_[2] = {result_, (uint32_t)(flags_ >> 28)}; fwrite(record_, 4, 2, stdout); } while (0)

#define COND(name) do { uint32_t holds_; \
    __asm__ volatile("msr nzcv, %x1\n\tcset %w0, " name : "=r"(holds_) : "r"(nzcv << 28) : "cc"); \
    fwrite(&holds_, 4, 1, stdout); } while (0)

int main(void)
{
    uint32_t in[3];
    while (fread(in, 4, 3, stdin) == 3) {
        uint32_t a = in[0], b = in[1];
        uint64_t carry = in[2] & 1;
        RUN("adds %w0, %w2, %w4");
        RUN("subs %w0, %w2, %w4");
        RUN("adcs %w0, %w2, %w4");
        RUN("sbcs %w0, %w2, %w4");
        RUN("negs %w0, %w4");
        RUN("mul %w0, %w2, %w4");
        RUN("and %w0, %w2, %w4");
        RUN("orr %w0, %w2, %w4");
        RUN("eor %w0, %w2, %w4");
        RUN("bic %w0, %w2, %w4");
        RUN("mvn %w0, %w4");
        RUN("lsl %w0, %w2, %w4");       /* shifts: only the result, and only for counts below 32
                                         * 시프트는 이동량이 32 미만일 때 결과만 확인한다. */
        RUN("lsr %w0, %w2, %w4");
        RUN("asr %w0, %w2, %w4");
        RUN("ror %w0, %w2, %w4");
        RUN("sxth %w0, %w4");
        RUN("sxtb %w0, %w4");
        RUN("uxth %w0, %w4");
        RUN("uxtb %w0, %w4");
        RUN("rev %w0, %w4");
        RUN("rev16 %w0, %w4");
        RUN("rev16 %w0, %w4\n\tsxth %w0, %w0");
    }
    for (uint64_t nzcv = 0; nzcv < 16; nzcv++) {
        COND("eq"); COND("ne"); COND("cs"); COND("cc"); COND("mi"); COND("pl"); COND("vs"); COND("vc");
        COND("hi"); COND("ls"); COND("ge"); COND("lt"); COND("gt"); COND("le");
    }
    return 0;
}
