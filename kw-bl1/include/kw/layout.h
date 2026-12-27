/**
 * @file
 * \~english @brief kw-bl1: where this image lives, from the facts of the devicetree.
 *           No C code: the linker script includes this file.
 * \~korean  @brief kw-bl1의 이미지 위치를 devicetree 정보로 정한다.
 *           링커 스크립트가 이 파일을 포함하므로 C 코드를 넣지 않는다.
 */
#ifndef KW_LAYOUT_H
#define KW_LAYOUT_H
#include <devicetree_facts.h>
#define KW_BL1_BASE (KW_DT_CODE_RAM_BASE + KW_DT_CODE_RAM_SIZE - KW_DT_LOADER_RAM_SIZE)     /**<
     * \~english @brief first byte of this image
     * \~korean  @brief 이 이미지의 첫 바이트
     */
#endif
