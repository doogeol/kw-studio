/**
 * @file
 * \~english @brief CPU kinds: one byte, shared by the header of a packed firmware image, the .kwm header and the build
 *           (KW_CPU_KIND in kw_autoconf.h).
 *           An image or a module runs only on exactly its kind. scripts/kwconf.py reads the rows: the first word of each comment
 *           is the name that KW_CPU and --cpu take. The table KINDS of scripts/kwmod.py repeats name and number, because that
 *           script is also shipped without the tree; its test compares them. cmake/kw_cpu.cmake holds the compiler flags of every
 *           row.
 * \~korean  @brief CPU 종류는 패킹한 펌웨어 이미지 헤더, .kwm 헤더, 빌드(kw_autoconf.h의 KW_CPU_KIND)가 공유하는 1바이트다.
 *           이미지나 모듈은 종류가 정확히 일치할 때만 실행된다. scripts/kwconf.py가 각 행을 읽으며 주석의 첫 단어가 KW_CPU와
 *           --cpu가 받는 이름이다. scripts/kwmod.py는 소스 트리 없이도 배포하므로 KINDS 표에 이름과 번호를 다시 적고 테스트로
 *           비교한다. 각 행의 컴파일러 플래그는 cmake/kw_cpu.cmake에 있다.
 */
#ifndef KW_CPU_KIND_H
#define KW_CPU_KIND_H

#define KW_CPU_KIND_NONE     0x00u  /* never valid */
#define KW_CPU_KIND_CM0      0x01u  /* cortex-m0      -mcpu=cortex-m0 -mthumb */
#define KW_CPU_KIND_CM0P     0x02u  /* cortex-m0plus  -mcpu=cortex-m0plus -mthumb */
#define KW_CPU_KIND_CM3      0x03u  /* cortex-m3      -mcpu=cortex-m3 -mthumb */
#define KW_CPU_KIND_CM4      0x04u  /* cortex-m4      -mcpu=cortex-m4 -mthumb -mfloat-abi=soft */
#define KW_CPU_KIND_CM4F     0x05u  /* cortex-m4f     ... -mfloat-abi=hard -mfpu=fpv4-sp-d16 */
#define KW_CPU_KIND_CM7      0x06u  /* cortex-m7      -mcpu=cortex-m7 -mthumb -mfloat-abi=soft */
#define KW_CPU_KIND_CM7F     0x07u  /* cortex-m7f     ... -mfloat-abi=hard -mfpu=fpv5-sp-d16 */
#define KW_CPU_KIND_CM7FD    0x08u  /* cortex-m7fd    ... -mfloat-abi=hard -mfpu=fpv5-d16 */
#define KW_CPU_KIND_RV32IMC  0x10u  /* rv32imc        -march=rv32imc_zicsr_zifencei -mabi=ilp32 */
#define KW_CPU_KIND_HOST     0x7Fu  /* host           simulation */

/**
 * \~english @brief Function addresses of this kind carry bit 0.
 * \~korean  @brief 이 종류의 함수 주소에는 비트 0이 설정된다.
 */
#define KW_CPU_KIND_IS_THUMB(k) ((k) >= 0x01u && (k) <= 0x0Fu)

#endif /* KW_CPU_KIND_H / KW_CPU_KIND_H 끝 */
