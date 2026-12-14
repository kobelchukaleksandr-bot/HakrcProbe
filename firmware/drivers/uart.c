#include "uart.h"
#include "gpio.h"
#include "stm32f405.h"

typedef struct {
    USART_TypeDef *reg;
    uint8_t tx_pin;
    uint8_t rx_pin;
    uint8_t af;
    uint32_t pclk;
} uart_hw_t;

static const uart_hw_t uart_hw[HP_UART_COUNT] = {
    [HP_UART_1] = { USART1, HP_UART1_TX, HP_UART1_RX, 7, APB2_HZ },
    [HP_UART_2] = { USART2, HP_UART2_TX, HP_UART2_RX, 7, APB1_HZ },
    [HP_UART_3] = { USART3, HP_UART3_TX, HP_UART3_RX, 7, APB1_HZ },
    [HP_UART_4] = { UART4,  HP_UART4_TX, HP_UART4_RX, 8, APB1_HZ },
    [HP_UART_5] = { UART5,  HP_UART5_TX, HP_UART5_RX, 8, APB1_HZ },
    [HP_UART_6] = { USART6, HP_UART6_TX, HP_UART6_RX, 8, APB2_HZ },
};

static void uart_clock_enable(hp_uart_id_t id)
{
    switch (id) {
    case HP_UART_1: RCC->APB2ENR |= RCC_APB2ENR_USART1EN; break;
    case HP_UART_2: RCC->APB1ENR |= RCC_APB1ENR_USART2EN; break;
    case HP_UART_3: RCC->APB1ENR |= RCC_APB1ENR_USART3EN; break;
    case HP_UART_4: RCC->APB1ENR |= RCC_APB1ENR_UART4EN;  break;
    case HP_UART_5: RCC->APB1ENR |= RCC_APB1ENR_UART5EN;  break;
    case HP_UART_6: RCC->APB2ENR |= RCC_APB2ENR_USART6EN; break;
    default: break;
    }
}

int hp_uart_init_ex(hp_uart_id_t id, uint32_t baud, int parity, int stop, int databits)
{
    if ((uint32_t)id >= HP_UART_COUNT || baud == 0) return -1;
    const uart_hw_t *hw = &uart_hw[id];
    uart_clock_enable(id);
    hp_gpio_init_pin(hw->tx_pin, HP_GPIO_AF, HP_PUPD_UP, hw->af);
    hp_gpio_init_pin(hw->rx_pin, HP_GPIO_AF, HP_PUPD_UP, hw->af);

    hw->reg->CR1 = 0;
    /* BRR, oversampling by 16, rounded to nearest (divider*16 rounded). */
    uint32_t d16 = (hw->pclk * 16UL + baud / 2U) / baud;
    uint32_t mant = d16 / 16U;
    uint32_t frac = d16 % 16U;
    hw->reg->BRR = (mant << 4) | (frac & 0xFUL);
    /* CR2 STOP[13:12]: 00=1 bit, 11=1.5 bits, 10=2 bits */
    uint32_t stop_bits = (stop == 1) ? 3UL : (stop == 2) ? 2UL : 0UL;
    hw->reg->CR2 = stop_bits << 12;
    hw->reg->CR3 = 0;
    /* CR1: PCE(10), PS(9), M[13:12] (00=8 bits, 10=7 bits) */
    uint32_t cr1 = USART_CR1_TE | USART_CR1_RE | USART_CR1_UE;
    if (parity == 1 || parity == 2) {
        cr1 |= (1UL << 10);                    /* PCE */
        if (parity == 1) cr1 |= (1UL << 9);    /* PS=odd */
    }
    if (databits == 7) cr1 |= (2UL << 12);     /* M=10: 7 data bits */
    hw->reg->CR1 = cr1;
    return 0;
}

int hp_uart_init(hp_uart_id_t id, uint32_t baud)
{
    return hp_uart_init_ex(id, baud, 0, 0, 8);
}

static uint32_t uart_err[HP_UART_COUNT][4];

void hp_uart_break(hp_uart_id_t id, int on)
{
    if ((uint32_t)id >= HP_UART_COUNT) return;
    if (on) uart_hw[id].reg->CR1 |= (1UL << 0);       /* SBK */
    else    uart_hw[id].reg->CR1 &= ~(1UL << 0);
}

void hp_uart_stats_get(hp_uart_id_t id, uint32_t out[4])
{
    if ((uint32_t)id >= HP_UART_COUNT) { out[0] = out[1] = out[2] = out[3] = 0; return; }
    for (int i = 0; i < 4; i++) out[i] = uart_err[id][i];
}

void hp_uart_stats_reset(hp_uart_id_t id)
{
    if ((uint32_t)id >= HP_UART_COUNT) return;
    for (int i = 0; i < 4; i++) uart_err[id][i] = 0;
}

void hp_uart_putc(hp_uart_id_t id, char c)
{
    if ((uint32_t)id >= HP_UART_COUNT) return;
    USART_TypeDef *u = uart_hw[id].reg;
    while ((u->SR & USART_SR_TXE) == 0) {}
    u->DR = (uint32_t)(uint8_t)c;
}

void hp_uart_puts(hp_uart_id_t id, const char *s)
{
    while (*s) {
        if (*s == '\n') hp_uart_putc(id, '\r');
        hp_uart_putc(id, *s++);
    }
}

int hp_uart_readable(hp_uart_id_t id)
{
    if ((uint32_t)id >= HP_UART_COUNT) return 0;
    return (uart_hw[id].reg->SR & USART_SR_RXNE) != 0;
}

int hp_uart_getc(hp_uart_id_t id)
{
    if ((uint32_t)id >= HP_UART_COUNT) return -1;
    USART_TypeDef *u = uart_hw[id].reg;
    uint32_t sr = u->SR;
    if ((sr & USART_SR_RXNE) == 0) return -1;
    if (sr & (1UL << 3)) uart_err[id][0]++; /* ORE */
    if (sr & (1UL << 1)) uart_err[id][1]++; /* FE  */
    if (sr & (1UL << 2)) uart_err[id][2]++; /* NE  */
    if (sr & (1UL << 0)) uart_err[id][3]++; /* PE  */
    return (int)(u->DR & 0xFFU);
}
