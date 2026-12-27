/**
 * @file
 * \~english @brief SPI NOR flash: numbers for the devicetree, and for C code that reads kw_flash_info.part.
 *
 *               #include <kw/dt-bindings/spi_nor.h>
 *               nor0: flash@0 { compatible = "jedec,spi-nor"; kw,part = <KW_NOR_GD25Q64H>; ... };
 *
 *           Nothing but #define lines: the devicetree compiler step reads this file, too. A number, once given, keeps its
 *           meaning.
 * \~korean  @brief SPI NOR 플래시의 devicetree와 kw_flash_info.part를 읽는 C 코드에서 쓰는 번호다.
 *           #include <kw/dt-bindings/spi_nor.h> 뒤에 nor0: flash@0 { compatible = "jedec,spi-nor"; kw,part = <KW_NOR_GD25Q64H>;
 *           ... };처럼 쓴다. devicetree 컴파일 단계에서도 이 파일을 읽으므로 #define 줄만 둔다. 한 번 지정한 번호의 의미는 바꾸지
 *           않는다.
 */
#ifndef KW_DT_BINDINGS_SPI_NOR_H
#define KW_DT_BINDINGS_SPI_NOR_H

/**
 * \~english @brief kw,part: the exact part.
 *           Needed where the ID does not tell (marked "shared"): without it the driver takes what all parts with that ID have in
 *           common and refuses permanent locks. 0: not named. 0xC0 to 0xFF: parts of the board, defined in
 *           boards/<board>/nor_parts.c.
 * \~korean  @brief kw,part는 정확한 부품을 지정한다.
 *           ID로 구별되지 않는 경우("shared" 표시)에 필요하다. 생략하면 드라이버는 같은 ID를 쓰는 부품의 공통 기능만 쓰고 영구
 *           잠금을 거부한다. 0은 미지정이다. 0xC0부터 0xFF까지는 boards/<board>/nor_parts.c에 정의한 보드 부품이다.
 */
#define KW_NOR_UNKNOWN          0
/**
 * \~english @brief Winbond
 * \~korean  @brief Winbond 부품
 */
#define KW_NOR_W25Q32JV         1       /**<
     * \~english @brief 4 MiB, ID EF 40 16
     * \~korean  @brief 용량 4 MiB, ID EF 40 16
     */
#define KW_NOR_W25Q32JV_M       2       /**<
     * \~english @brief EF 70 16
     * \~korean  @brief 식별자 EF 70 16
     */
#define KW_NOR_W25Q64JV         3       /**<
     * \~english @brief 8 MiB, EF 40 17
     * \~korean  @brief 용량 8 MiB, EF 40 17
     */
#define KW_NOR_W25Q64JV_M       4       /**<
     * \~english @brief EF 70 17
     * \~korean  @brief 식별자 EF 70 17
     */
#define KW_NOR_W25Q128JV        5       /**<
     * \~english @brief 16 MiB, EF 40 18
     * \~korean  @brief 용량 16 MiB, EF 40 18
     */
#define KW_NOR_W25Q128JV_M      6       /**<
     * \~english @brief EF 70 18
     * \~korean  @brief 식별자 EF 70 18
     */
#define KW_NOR_W25Q64JW_M       7       /**<
     * \~english @brief 1.8 V, EF 80 17
     * \~korean  @brief 전압 1.8 V, EF 80 17
     */
/**
 * \~english @brief GigaDevice
 * \~korean  @brief GigaDevice 부품
 */
#define KW_NOR_GD25Q32E         17      /**<
     * \~english @brief 4 MiB, C8 40 16; GD25B32E, too
     * \~korean  @brief 4 MiB, C8 40 16은 GD25B32E에도 해당한다.
     */
#define KW_NOR_GD25Q64E         18      /**<
     * \~english @brief 8 MiB, C8 40 17, shared
     * \~korean  @brief 8 MiB, C8 40 17 공유
     */
#define KW_NOR_GD25Q64H         19      /**<
     * \~english @brief the same ID
     * \~korean  @brief 같은 ID
     */
#define KW_NOR_GD25Q128E        20      /**<
     * \~english @brief 16 MiB, C8 40 18
     * \~korean  @brief 용량 16 MiB, C8 40 18
     */
#define KW_NOR_GD25LQ128E       21      /**<
     * \~english @brief 1.8 V, C8 60 18
     * \~korean  @brief 전압 1.8 V, C8 60 18
     */
#define KW_NOR_GD25Q16E         22      /**<
     * \~english @brief 2 MiB, C8 40 15
     * \~korean  @brief 용량 2 MiB, C8 40 15
     */
/**
 * \~english @brief Puya
 * \~korean  @brief Puya 부품
 */
#define KW_NOR_P25Q16H          33      /**<
     * \~english @brief 2 MiB, 85 60 15; P25Q16LE, too
     * \~korean  @brief 2 MiB, 85 60 15는 P25Q16LE에도 해당한다.
     */
#define KW_NOR_P25Q80H          34      /**<
     * \~english @brief 1 MiB, 85 60 14
     * \~korean  @brief 용량 1 MiB, 85 60 14
     */
#define KW_NOR_P25Q32H          35      /**<
     * \~english @brief 4 MiB, 85 60 16, shared
     * \~korean  @brief 4 MiB, 85 60 16 공유
     */
#define KW_NOR_P25Q32SH         36      /**<
     * \~english @brief the same ID
     * \~korean  @brief 같은 ID
     */
#define KW_NOR_P25Q32H_D        41      /**<
     * \~english @brief the same ID: P25Q32H with ordering option "D".
     *           Such a board MUST name it
     * \~korean  @brief 같은 ID다.
     *           주문 옵션이 "D"인 P25Q32H를 쓰는 보드는 반드시 부품을 지정해야 한다.
     */
#define KW_NOR_P25Q128H         37      /**<
     * \~english @brief 16 MiB, 85 60 18
     * \~korean  @brief 용량 16 MiB, 85 60 18
     */
#define KW_NOR_PY25Q32HB        38      /**<
     * \~english @brief 4 MiB, 85 20 16
     * \~korean  @brief 용량 4 MiB, 85 20 16
     */
#define KW_NOR_PY25Q64HA        39      /**<
     * \~english @brief 8 MiB, 85 20 17
     * \~korean  @brief 용량 8 MiB, 85 20 17
     */
#define KW_NOR_PY25Q128HA       40      /**<
     * \~english @brief 16 MiB, 85 20 18
     * \~korean  @brief 용량 16 MiB, 85 20 18
     */
/**
 * \~english @brief Macronix
 * \~korean  @brief Macronix 부품
 */
#define KW_NOR_MX25L3233F       49      /**<
     * \~english @brief 4 MiB, C2 20 16
     * \~korean  @brief 용량 4 MiB, C2 20 16
     */
#define KW_NOR_MX25L6433F       50      /**<
     * \~english @brief 8 MiB, C2 20 17
     * \~korean  @brief 용량 8 MiB, C2 20 17
     */
#define KW_NOR_MX25L12835F      51      /**<
     * \~english @brief 16 MiB, C2 20 18, shared
     * \~korean  @brief 16 MiB, C2 20 18 공유
     */
#define KW_NOR_MX25L12833F      52      /**<
     * \~english @brief the same ID
     * \~korean  @brief 같은 ID
     */
#define KW_NOR_MX25U6432F       53      /**<
     * \~english @brief 1.8 V, C2 25 37
     * \~korean  @brief 전압 1.8 V, C2 25 37
     */
#define KW_NOR_MX25U12832F      54      /**<
     * \~english @brief 1.8 V, C2 25 38
     * \~korean  @brief 전압 1.8 V, C2 25 38
     */
#define KW_NOR_MX25R6435F       55      /**<
     * \~english @brief 8 MiB, low power, C2 28 17
     * \~korean  @brief 8 MiB, 저전력, C2 28 17
     */

#endif /* KW_DT_BINDINGS_SPI_NOR_H / KW_DT_BINDINGS_SPI_NOR_H 끝 */
