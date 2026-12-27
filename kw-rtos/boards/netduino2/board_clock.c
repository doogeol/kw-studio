/* Clocks and console pins of the Netduino 2: crystal 25 MHz, CPU 120 MHz, APB1 30 MHz, APB2 60 MHz, as soc.dtsi says; USART1 on
 * PA9 and PA10. Registers: ST RM0033, chapters RCC, GPIO and flash interface.
 *
 * NEVER RUN ON A CHIP. QEMU has none of these blocks and starts with the clocks as they should be, so there this function ends at
 * its first line.
 * Netduino 2의 클록과 콘솔 핀이다. soc.dtsi에 명시된 대로 크리스털은 25 MHz, CPU는 120 MHz, APB1은 30 MHz, APB2는 60 MHz다.
 * USART1은 PA9와 PA10을 쓴다. 레지스터는 ST RM0033의 RCC, GPIO, 플래시 인터페이스 장을 참고한다. 실제 칩에서 실행해 본 적은
 * 없다. QEMU에는 이 블록들이 없고 처음부터 클록이 필요한 값으로 설정돼 있어 이 함수는 첫 줄에서 끝난다. */
#include <kw/board_clock.h>
#include <kw/reg.h>

#define RCC         0x40023800u
#define RCC_CR          (RCC + 0x00u)
#define CR_HSION            KW_BIT(0)
#define CR_HSIRDY           KW_BIT(1)
#define CR_HSEON            KW_BIT(16)
#define CR_HSERDY           KW_BIT(17)
#define CR_PLLON            KW_BIT(24)
#define CR_PLLRDY           KW_BIT(25)
#define RCC_PLLCFGR     (RCC + 0x04u)
#define PLL_120MHZ          (25u | 240u << 6 | 0u << 16 | 1u << 22 | 5u << 24)  /* 25 MHz of HSE / M 25 * N 240 / P 2; Q 5: 48 MHz
     * HSE 25 MHz / M 25 * N 240 / P 2. Q 5로 48 MHz를 얻는다. */
#define PLL_FIELDS          0x0F437FFFu
#define RCC_CFGR        (RCC + 0x08u)
#define CFGR_SW             KW_MASK(1, 0)       /* 0: HSI, 2: PLL; the same two bits higher: what is in use
                                                 * 0은 HSI, 2는 PLL이다. 두 비트 위에는 현재 쓰는 클록이 같은 값으로 표시된다. */
#define CFGR_SW_PLL         2u
#define CFGR_DIVIDERS       KW_MASK(15, 4)      /* HPRE, PPRE1, PPRE2 */
#define CFGR_DIV_1_4_2      (5u << 10 | 4u << 13)
#define RCC_AHB1ENR     (RCC + 0x30u)
#define AHB1_GPIOA          KW_BIT(0)
#define RCC_APB2ENR     (RCC + 0x44u)
#define APB2_USART1         KW_BIT(4)
#define FLASH_ACR   0x40023C00u
#define ACR_LATENCY         KW_MASK(2, 0)
#define ACR_3WS_CACHES      (3u | 7u << 8)      /* 120 MHz at 2.7 V or more; prefetch, instruction and data cache
                                                 * 2.7 V 이상에서 120 MHz. 프리페치, 명령어 캐시와 데이터 캐시 */
#define GPIOA       0x40020000u
#define GPIO_MODER      (GPIOA + 0x00u)
#define GPIO_PUPDR      (GPIOA + 0x0Cu)
#define GPIO_AFRH       (GPIOA + 0x24u)

/* Reads that a wait may take: at 16 MHz more than 100 ms, the crystal needs some milliseconds.
 * 대기 중 허용하는 최대 읽기 횟수다. 16 MHz에서 이만큼 읽으려면 100 ms가 넘게 걸린다. 크리스털에는 몇 ms가 필요하다. */
#define WAIT_READS 400000u

static int wait_for(uintptr_t reg, uint32_t mask, uint32_t value)
{
    uint32_t i;

    for (i = 0; i < WAIT_READS; i++)
        if ((kw_reg_read32(reg) & mask) == value)
            return KW_OK;
    return KW_ETIMEOUT;
}

int kw_board_clock_init(void)
{
    if (kw_reg_read32(RCC_CR) == 0u)    /* no such block: a chip that runs has an oscillator on
                                         * 해당 블록이 없다. 칩이 동작 중이면 발진기가 켜져 있어야 한다. */
        return KW_OK;

    /* The internal oscillator is safe in every state; then the PLL may be set anew.
     * 내부 발진기는 어떤 상태에서도 안전하다. 내부 발진기로 전환한 뒤 PLL을 다시 설정할 수 있다. */
    kw_reg_update32(RCC_CR, CR_HSION, CR_HSION);
    if (wait_for(RCC_CR, CR_HSIRDY, CR_HSIRDY) != KW_OK)
        return KW_ETIMEOUT;
    kw_reg_update32(RCC_CFGR, CFGR_SW, 0u);
    if (wait_for(RCC_CFGR, CFGR_SW << 2, 0u) != KW_OK)
        return KW_ETIMEOUT;
    kw_reg_update32(RCC_CR, CR_PLLON | CR_HSEON, CR_HSEON);
    if (wait_for(RCC_CR, CR_PLLRDY | CR_HSERDY, CR_HSERDY) != KW_OK)
        return KW_ETIMEOUT;
    kw_reg_update32(RCC_PLLCFGR, PLL_FIELDS, PLL_120MHZ);
    kw_reg_update32(RCC_CR, CR_PLLON, CR_PLLON);
    if (wait_for(RCC_CR, CR_PLLRDY, CR_PLLRDY) != KW_OK)
        return KW_ETIMEOUT;

    /* Wait states and dividers before the speed.
     * 속도를 높이기 전에 대기 상태 수와 분주값을 설정한다. */
    kw_reg_update32(FLASH_ACR, ACR_LATENCY | ACR_3WS_CACHES, ACR_3WS_CACHES);
    if (wait_for(FLASH_ACR, ACR_LATENCY, ACR_3WS_CACHES & ACR_LATENCY) != KW_OK)
        return KW_ETIMEOUT;
    kw_reg_update32(RCC_CFGR, CFGR_DIVIDERS, CFGR_DIV_1_4_2);
    kw_reg_update32(RCC_CFGR, CFGR_SW, CFGR_SW_PLL);
    if (wait_for(RCC_CFGR, CFGR_SW << 2, CFGR_SW_PLL << 2) != KW_OK)
        return KW_ETIMEOUT;

    /* USART1: PA9 sends, PA10 receives and is pulled up, both alternate function 7.
     * USART1은 PA9로 송신하고 풀업한 PA10으로 수신한다. 두 핀 모두 대체 기능 7을 쓴다. */
    kw_reg_update32(RCC_AHB1ENR, AHB1_GPIOA, AHB1_GPIOA);
    kw_reg_update32(RCC_APB2ENR, APB2_USART1, APB2_USART1);
    (void)kw_reg_read32(RCC_APB2ENR);   /* the clock of a block is there two cycles after the write
                                         * 레지스터에 쓰고 두 사이클 뒤부터 블록에 클록이 공급된다. */
    kw_reg_update32(GPIO_AFRH, 0xFFu << 4, 0x77u << 4);
    kw_reg_update32(GPIO_PUPDR, 0xFu << 18, 1u << 20);
    kw_reg_update32(GPIO_MODER, 0xFu << 18, 0xAu << 18);
    return KW_OK;
}
