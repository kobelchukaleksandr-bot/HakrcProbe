/* Minimal STM32F405RG register definitions (bare-metal, no HAL). */
#ifndef STM32F405_H
#define STM32F405_H

#include <stdint.h>

#define __IO volatile

typedef struct {
    __IO uint32_t MODER, OTYPER, OSPEEDR, PUPDR, IDR, ODR, BSRR, LCKR, AFR[2];
} GPIO_TypeDef;

typedef struct {
    __IO uint32_t SR, DR, BRR, CR1, CR2, CR3, GTPR;
} USART_TypeDef;

typedef struct {
    __IO uint32_t CR, PLLCFGR, CFGR, CIR;
    __IO uint32_t AHB1RSTR, AHB2RSTR, AHB3RSTR, RESERVED0;
    __IO uint32_t APB1RSTR, APB2RSTR, RESERVED1[2];
    __IO uint32_t AHB1ENR, AHB2ENR, AHB3ENR, RESERVED2;
    __IO uint32_t APB1ENR, APB2ENR, RESERVED3[2];
    __IO uint32_t AHB1LPENR, AHB2LPENR, AHB3LPENR, RESERVED4;
    __IO uint32_t APB1LPENR, APB2LPENR, RESERVED5[2];
    __IO uint32_t BDCR, CSR, RESERVED6[2];
    __IO uint32_t SSCGR, PLLI2SCFGR;
} RCC_TypeDef;

typedef struct {
    __IO uint32_t ACR, KEYR, OPTKEYR, SR, CR, OPTCR;
} FLASH_TypeDef;

typedef struct {
    __IO uint32_t CTRL, LOAD, VAL, CALIB;
} SysTick_Type;

typedef struct {
    __IO uint32_t CR1, CR2, SMCR, DIER, SR, EGR, CCMR1, CCMR2, CCER;
    __IO uint32_t CNT, PSC, ARR, RCR, CCR1, CCR2, CCR3, CCR4;
} TIM_TypeDef;

typedef struct {
    __IO uint32_t SR, CR1, CR2, SMPR1, SMPR2;
    __IO uint32_t JOFR1, JOFR2, JOFR3, JOFR4, HTR, LTR;
    __IO uint32_t SQR1, SQR2, SQR3, JSQR, JDR1, JDR2, JDR3, JDR4, DR;
} ADC_TypeDef;

#define PERIPH_BASE      0x40000000UL
#define AHB1PERIPH_BASE  (PERIPH_BASE + 0x00020000UL)
#define APB1PERIPH_BASE  (PERIPH_BASE + 0x00000000UL)
#define APB2PERIPH_BASE  (PERIPH_BASE + 0x00010000UL)

#define GPIOA_BASE (AHB1PERIPH_BASE + 0x0000UL)
#define GPIOB_BASE (AHB1PERIPH_BASE + 0x0400UL)
#define GPIOC_BASE (AHB1PERIPH_BASE + 0x0800UL)
#define GPIOD_BASE (AHB1PERIPH_BASE + 0x0C00UL)
#define GPIOH_BASE (AHB1PERIPH_BASE + 0x1C00UL)
#define RCC_BASE   (AHB1PERIPH_BASE + 0x3800UL)
#define FLASH_R_BASE (AHB1PERIPH_BASE + 0x3C00UL)
#define PWR_BASE   (APB1PERIPH_BASE + 0x7000UL)

#define USART1_BASE (APB2PERIPH_BASE + 0x1000UL)
#define USART2_BASE (APB1PERIPH_BASE + 0x4400UL)
#define USART3_BASE (APB1PERIPH_BASE + 0x4800UL)
#define UART4_BASE  (APB1PERIPH_BASE + 0x4C00UL)
#define UART5_BASE  (APB1PERIPH_BASE + 0x5000UL)
#define USART6_BASE (APB2PERIPH_BASE + 0x1400UL)
#define TIM5_BASE  (APB1PERIPH_BASE + 0x0C00UL)
#define ADC1_BASE  (APB2PERIPH_BASE + 0x2000UL)

#define GPIOA ((GPIO_TypeDef *)GPIOA_BASE)
#define GPIOB ((GPIO_TypeDef *)GPIOB_BASE)
#define GPIOC ((GPIO_TypeDef *)GPIOC_BASE)
#define GPIOD ((GPIO_TypeDef *)GPIOD_BASE)
#define GPIOH ((GPIO_TypeDef *)GPIOH_BASE)
#define RCC   ((RCC_TypeDef *)RCC_BASE)
#define FLASH_R ((FLASH_TypeDef *)FLASH_R_BASE)
#define PWR_CR (*(volatile uint32_t *)(PWR_BASE))

#define USART1 ((USART_TypeDef *)USART1_BASE)
#define USART2 ((USART_TypeDef *)USART2_BASE)
#define USART3 ((USART_TypeDef *)USART3_BASE)
#define UART4  ((USART_TypeDef *)UART4_BASE)
#define UART5  ((USART_TypeDef *)UART5_BASE)
#define USART6 ((USART_TypeDef *)USART6_BASE)
#define TIM5 ((TIM_TypeDef *)TIM5_BASE)
#define ADC1 ((ADC_TypeDef *)ADC1_BASE)

#define SysTick ((SysTick_Type *)(0xE000E010UL))
#define NVIC_ST_CTRL_CLKSOURCE (1UL << 2)
#define NVIC_ST_CTRL_TICKINT   (1UL << 1)
#define NVIC_ST_CTRL_ENABLE    (1UL << 0)

/* RCC */
#define RCC_AHB1ENR_GPIOAEN (1UL<<0)
#define RCC_AHB1ENR_GPIOBEN (1UL<<1)
#define RCC_AHB1ENR_GPIOCEN (1UL<<2)
#define RCC_AHB1ENR_GPIODEN (1UL<<3)
#define RCC_AHB1ENR_GPIOHEN (1UL<<7)
#define RCC_AHB2ENR_OTGFSEN (1UL<<7)
#define RCC_APB1ENR_PWREN   (1UL<<28)
#define RCC_APB1ENR_TIM5EN  (1UL<<3)
#define RCC_APB2ENR_ADC1EN  (1UL<<8)
#define RCC_APB1ENR_USART2EN (1UL<<17)
#define RCC_APB1ENR_USART3EN (1UL<<18)
#define RCC_APB1ENR_UART4EN  (1UL<<19)
#define RCC_APB1ENR_UART5EN  (1UL<<20)
#define RCC_APB2ENR_USART1EN (1UL<<4)
#define RCC_APB2ENR_USART6EN (1UL<<5)
#define RCC_APB2ENR_SYSCFGEN (1UL<<14)

/* PWR */
#define PWR_CR_VOS (1UL<<14)

/* FLASH */
#define FLASH_ACR_PRFTEN      (1UL<<8)
#define FLASH_ACR_ICEN        (1UL<<9)
#define FLASH_ACR_DCEN        (1UL<<10)
#define FLASH_ACR_LATENCY_5WS (5UL<<0)

/* USART */
#define USART_SR_TXE  (1UL<<7)
#define USART_SR_RXNE (1UL<<5)
#define USART_CR1_RE  (1UL<<2)
#define USART_CR1_TE  (1UL<<3)
#define USART_CR1_UE  (1UL<<13)

static inline void cpu_nop(void) { __asm volatile ("nop" ::: "memory"); }

#endif /* STM32F405_H */
