/**
 * @file
 * \~english @brief kw-rtos: the mark of an unfinished part of a port.
 * \~korean  @brief kw-rtos 포팅 작업에서 아직 끝나지 않은 부분을 표시한다.
 */
#ifndef KW_PORT_H
#define KW_PORT_H

#include <kw/kw_config.h>

/**
 * \~english @brief KW_PORT_TODO("soc.core_release"): inside a function or at file scope, followed by a semicolon.
 *           id: a string literal, the name of the open item or free text. 0 bytes in the image: the string goes into the section
 *           .kw_todo of the ELF file, which is not loaded and which tools list.
 * \~korean  @brief KW_PORT_TODO("soc.core_release")는 함수 안이나 파일 범위에서 뒤에 세미콜론을 붙여 쓴다.
 *           id는 미완료 항목 이름이나 자유 형식 텍스트를 담은 문자열 리터럴이다. 문자열은 ELF 파일의 .kw_todo 섹션에 들어간다. 이
 *           섹션은 로드하지 않고 도구로 목록을 확인하므로 이미지에서는 0바이트다.
 */
#if KW_CFG_SIM_BUS                  /* the object format of a host may have no such section names
                                     * 호스트 오브젝트 형식이 이런 섹션 이름을 지원하지 않을 수 있다. */
#define KW_PORT_TODO(id) _Static_assert(1, id)
#else
#define KW_PORT_TODO_(id, n) \
    static const char kw_port_todo_##n[] __attribute__((section(".kw_todo"), used)) = id
#define KW_PORT_TODO__(id, n) KW_PORT_TODO_(id, n)
/**
 * \~english @brief A counter, not the line: a header and the source that includes it may hold marks on equal line numbers.
 * \~korean  @brief 헤더와 이를 포함한 소스에서 같은 줄 번호에 표시가 있을 수 있어 줄 번호 대신 카운터를 쓴다.
 */
#define KW_PORT_TODO(id) KW_PORT_TODO__(id, __COUNTER__)
#endif

#endif /* KW_PORT_H / KW_PORT_H 끝 */
