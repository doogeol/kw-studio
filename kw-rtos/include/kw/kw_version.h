/**
 * @file
 * \~english @brief The version of kw-rtos, in one place.
 *           Tools read the numbers with a regular expression (scripts/kw version, scripts/kw release), C and assembly include the
 *           file, and the identity block of an image (KW_CFG_IMAGE_INFO) carries them. It is the version of this source tree;
 *           that of a product firmware is KW_CFG_BOOT_VERSION. Preprocessor lines only.
 * \~korean  @brief kw-rtos 버전을 한곳에서 정의한다.
 *           도구는 정규식으로 숫자를 읽고(scripts/kw version, scripts/kw release), C와 어셈블리는 이 파일을 포함한다. 이미지 식별
 *           블록(KW_CFG_IMAGE_INFO)에도 이 숫자가 들어간다. 이 버전은 소스 트리의 버전이며 제품 펌웨어의 버전은
 *           KW_CFG_BOOT_VERSION이다. 전처리기 지시문만 쓴다.
 */
#ifndef KW_VERSION_H
#define KW_VERSION_H

/**
 * \~english @brief Changes that break programs written for the version before; 0: every version may.
 *           0..255.
 * \~korean  @brief 이전 버전용 프로그램과 호환되지 않는 변경이다.
 *           0이면 매 버전마다 호환성이 깨질 수 있다. 범위는 0..255다.
 */
#define KW_VERSION_MAJOR 0
/**
 * \~english @brief New functions, old programs keep working.
 *           0..255.
 * \~korean  @brief 기존 프로그램의 동작을 유지하면서 기능을 추가한다.
 *           범위는 0..255다.
 */
#define KW_VERSION_MINOR 1
/**
 * \~english @brief Corrections only.
 *           0..255.
 * \~korean  @brief 수정만 포함한다.
 *           범위는 0..255다.
 */
#define KW_VERSION_PATCH 0
/**
 * \~english @brief What follows the numbers: "-dev" between two releases, "" in a release.
 *           A string literal.
 * \~korean  @brief 숫자 뒤에 붙이는 문자열 리터럴이다.
 *           릴리스 사이에는 "-dev", 릴리스에서는 ""다.
 */
#define KW_VERSION_EXTRA "-dev"

/**
 * \~english @brief The three numbers as one that grows with every version: major << 16 | minor << 8 | patch.
 *           For #if as well:
 *           #if KW_VERSION_NUMBER >= 0x000200. KW_VERSION_EXTRA is not in it.
 * \~korean  @brief 세 숫자를 major << 16 | minor << 8 | patch로 합쳐 버전마다 커지는 값으로 만든다.
 *           #if KW_VERSION_NUMBER >= 0x000200처럼 #if에서도 쓸 수 있다. KW_VERSION_EXTRA는 포함하지 않는다.
 */
#define KW_VERSION_NUMBER ((KW_VERSION_MAJOR << 16) | (KW_VERSION_MINOR << 8) | KW_VERSION_PATCH)

/**
 * \~english @brief The value of a macro as a string literal (two steps, so that the argument is expanded first).
 * \~korean  @brief 매크로 값을 문자열 리터럴로 만든다.
 *           인자를 먼저 확장하도록 두 단계로 처리한다.
 */
#define KW_VERSION_STR_(x) #x
#define KW_VERSION_STR(x)  KW_VERSION_STR_(x)

/**
 * \~english @brief The version for people, a string literal such as "0.1.0-dev".
 * \~korean  @brief 사람이 읽을 수 있는 버전 문자열 리터럴이다.
 *           예를 들면 "0.1.0-dev"다.
 */
#define KW_VERSION_STRING  KW_VERSION_STR(KW_VERSION_MAJOR) "." KW_VERSION_STR(KW_VERSION_MINOR) "." \
                           KW_VERSION_STR(KW_VERSION_PATCH) KW_VERSION_EXTRA

#endif /* KW_VERSION_H / KW_VERSION_H 끝 */
