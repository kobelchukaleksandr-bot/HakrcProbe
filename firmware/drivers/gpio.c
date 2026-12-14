#include "gpio.h"
#include "stm32f405.h"

static GPIO_TypeDef *port_base(uint8_t port)
{
    switch (port) {
    case HP_PORT_A: return GPIOA;
    case HP_PORT_B: return GPIOB;
    case HP_PORT_C: return GPIOC;
    case HP_PORT_D: return GPIOD;
    case HP_PORT_H: return GPIOH;
    default:        return GPIOA;
    }
}

void hp_gpio_init_pin(uint8_t gpio, hp_gpio_mode_t mode, hp_pupd_t pupd, uint8_t af)
{
    GPIO_TypeDef *p = port_base(HP_GPIO_PORT(gpio));
    uint32_t pin = HP_GPIO_PIN(gpio);
    uint32_t s2 = pin * 2U;

    p->MODER &= ~(3UL << s2);
    p->MODER |= ((uint32_t)mode & 3UL) << s2;
    p->PUPDR &= ~(3UL << s2);
    p->PUPDR |= ((uint32_t)pupd & 3UL) << s2;
    p->OSPEEDR |= (3UL << s2); /* high speed */

    uint32_t idx = (pin >> 3) & 1UL;
    uint32_t s4 = (pin & 7UL) * 4U;
    p->AFR[idx] &= ~(0xFUL << s4);
    p->AFR[idx] |= ((uint32_t)af & 0xFUL) << s4;
}

void hp_gpio_write(uint8_t gpio, uint8_t val)
{
    GPIO_TypeDef *p = port_base(HP_GPIO_PORT(gpio));
    uint32_t pin = HP_GPIO_PIN(gpio);
    p->BSRR = val ? (1UL << pin) : (1UL << (pin + 16U));
}

void hp_gpio_toggle(uint8_t gpio)
{
    GPIO_TypeDef *p = port_base(HP_GPIO_PORT(gpio));
    p->ODR ^= (1UL << HP_GPIO_PIN(gpio));
}

uint8_t hp_gpio_read(uint8_t gpio)
{
    GPIO_TypeDef *p = port_base(HP_GPIO_PORT(gpio));
    return (uint8_t)((p->IDR >> HP_GPIO_PIN(gpio)) & 1UL);
}

hp_pin_t hp_gpio_pin_fast(uint8_t gpio)
{
    hp_pin_t r;
    uint32_t pin = HP_GPIO_PIN(gpio);
    r.port = port_base(HP_GPIO_PORT(gpio));
    r.mask = 1UL << pin;
    r.shift = pin * 2U;
    return r;
}
