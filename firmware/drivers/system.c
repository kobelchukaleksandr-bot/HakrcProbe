#include "system.h"
#include "stm32f405.h"
#include "board.h"
#include "hp_os.h"
#include "drivers/usb_cdc.h"

static volatile uint32_t g_ticks_ms = 0;

void SysTick_Handler(void) { g_ticks_ms++; }
uint32_t hp_ticks_ms(void) { return g_ticks_ms; }

void hp_delay_ms(uint32_t ms)
{
    uint32_t start = g_ticks_ms;
    while ((uint32_t)(g_ticks_ms - start) < ms) cpu_nop();
}

static int clock_wait_bit(volatile uint32_t *reg, uint32_t mask, uint32_t tries)
{
    while (tries > 0) {
        if ((*reg & mask) != 0) return 1;
        tries--;
    }
    return 0;
}

/* SYSCLK 168MHz + USB 48MHz from the PLL (PLLN336 PLLP2 PLLQ7), sourced
 * from HSE 8MHz (M=8) normally, or from HSI 16MHz (M=16) if the crystal
 * does not start -- same VCO/output clocks either way, so no hang. */
void hp_system_clock_init(void)
{
    RCC->CR |= (1UL << 0); /* HSION (always available as fallback) */
    (void)clock_wait_bit(&RCC->CR, (1UL << 1), 100000U); /* HSIRDY */

    RCC->CR |= (1UL << 16);                    /* HSEON */
    int use_hse = clock_wait_bit(&RCC->CR, (1UL << 17), 2000000U); /* HSERDY */

    RCC->APB1ENR |= RCC_APB1ENR_PWREN;         /* PWR clock */
    PWR_CR |= PWR_CR_VOS;                      /* voltage scale 1 */

    FLASH_R->ACR = FLASH_ACR_PRFTEN | FLASH_ACR_ICEN | FLASH_ACR_DCEN |
                   FLASH_ACR_LATENCY_5WS;

    /* HPRE=/1 (bits7:4=0), PPRE1=/4 (101<<10), PPRE2=/2 (100<<13) */
    RCC->CFGR &= ~0xFDF0UL;
    RCC->CFGR |= (5UL << 10) | (4UL << 13);

    /* PLL: src=HSE(1<<22)+M8 or HSI+M16, N=336, P=/2 (00<<16), Q=7 */
    RCC->PLLCFGR = (use_hse ? (8UL | (1UL << 22)) : 16UL) |
                   (336UL << 6) | (7UL << 24);
    RCC->CR |= (1UL << 24);                    /* PLLON */
    if (!clock_wait_bit(&RCC->CR, (1UL << 25), 2000000U)) {
        /* PLL never locked: stay on HSI (degraded clocks, no USB 48MHz,
         * but the UART1 fallback console keeps the board usable). */
        RCC->CFGR &= ~3UL;                     /* SW = HSI */
        return;
    }

    RCC->CFGR &= ~3UL;
    RCC->CFGR |= 2UL;                          /* SW = PLL */
    uint32_t tries = 2000000U;
    while (((RCC->CFGR >> 2) & 3UL) != 2UL && tries > 0) tries--;
}

void hp_systick_init(void)
{
    SysTick->LOAD = (SYSCLK_HZ / 1000UL) - 1UL;
    SysTick->VAL = 0;
    SysTick->CTRL = NVIC_ST_CTRL_CLKSOURCE | NVIC_ST_CTRL_TICKINT |
                    NVIC_ST_CTRL_ENABLE;
}

/* Enter the STM32F405 ROM DFU bootloader without pressing BOOT or
 * replugging USB: leave a magic word in (reset-surviving) SRAM and system-
 * reset. Reset_Handler (startup asm) checks the magic before any stack use
 * or clock setup and jumps to the DFU entry in system memory from a clean
 * reset state. Recovery is always possible with BOOT+RESET buttons. */
#define DFU_MAGIC_ADDR 0x2001F000UL
#define DFU_MAGIC      0xD15E5EEDUL

void hp_enter_system_dfu(void)
{
    hp_log("Entering DFU bootloader...\n");
    hp_delay_ms(100); /* let the message transmit */
    hp_usb_cdc_soft_disconnect();
    *(volatile uint32_t *)DFU_MAGIC_ADDR = DFU_MAGIC;
    __asm volatile ("dsb" ::: "memory");
    *(volatile uint32_t *)0xE000ED0CUL = (0x5FAUL << 16) | (1UL << 2); /* AIRCR SYSRESETREQ */
    __builtin_unreachable();
}

void hp_kernel_init(void)
{
    hp_system_clock_init();
    hp_systick_init();
    RCC->AHB1ENR |= RCC_AHB1ENR_GPIOAEN | RCC_AHB1ENR_GPIOBEN |
                    RCC_AHB1ENR_GPIOCEN | RCC_AHB1ENR_GPIODEN |
                    RCC_AHB1ENR_GPIOHEN;
    RCC->APB2ENR |= RCC_APB2ENR_SYSCFGEN;
}
