/* kw-rtos: English text of a result code (kw/kw_err.h). Component err.
 * kw-rtos 결과 코드의 영문 설명이다(kw/kw_err.h). err 컴포넌트에 속한다. */
#include <stdint.h>
#include <kw/kw_err.h>
#include <kw/kw_export.h>

const char *kw_err_text(int code)
{
    /* In the order of the codes, from KW_OK down; a new code of kw/kw_err.h gets its text at the end. One string costs no
     * table of pointers, and a module that is relocated would not want one either.
     * KW_OK부터 코드가 작아지는 순서로 둔다. kw/kw_err.h에 새 코드를 추가하면 설명을 맨 뒤에 붙인다. 문자열 하나로 두면 포인터
     * 테이블이 필요 없고 재배치되는 모듈에도 유리하다. */
    static const char text[] =
        "ok\0" "timeout\0" "would block\0" "invalid argument\0" "not allowed here\0" "not permitted\0" "out of memory\0"
        "busy\0" "already exists\0" "not a valid module\0" "built for another CPU or module ABI\0"
        "no such file or directory\0" "no space left\0" "I/O error\0" "no such device\0" "not supported\0"
        "module needs a symbol this firmware does not have\0" "write-protected\0" "not possible exactly as asked\0"
        "too late\0" "stopped by a storage guard";
    const char *s = text;
    uint32_t n = 0u - (uint32_t)code;

    if (n > 0u - (uint32_t)KW_EGUARD)
        return "failed";
    while (n-- != 0u)
        while (*s++ != '\0') { }
    return s;
}
KW_EXPORT_HEADER(text, "kw/kw_err.h");
KW_EXPORT_RULE(text, "const " KW_EXPORT_CODES " KW_ENOEXEC KW_EVERSION KW_ENOSYM KW_ELATE");
KW_EXPORT(text, kw_err_text);
