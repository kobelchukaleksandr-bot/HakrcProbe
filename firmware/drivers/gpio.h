#ifndef HP_GPIO_H
#define HP_GPIO_H
#include <stdint.h>
#include "board.h"
#include "stm32f405.h"

typedef enum { HP_GPIO_IN = 0, HP_GPIO_OUT = 1, HP_GPIO_AF = 2, HP_GPIO_ANALOG = 3 } hp_gpio_mode_t;
typedef enum { HP_PUPD_NONE = 0, HP_PUPD_UP = 1, HP_PUPD_DOWN = 2 } hp_pupd_t;

void    hp_gpio_init_pin(uint8_t gpio, hp_gpio_mode_t mode, hp_pupd_t pupd, uint8_t af);
void    hp_gpio_write(uint8_t gpio, uint8_t val);
void    hp_gpio_toggle(uint8_t gpio);
uint8_t hp_gpio_read(uint8_t gpio);

/* Fast pin handle for bitbang drivers: resolve port/mask once, then direct
 * BSRR/IDR/MODER access (no per-bit function-call + port switch overhead). */
typedef struct {
    GPIO_TypeDef *port;
    uint32_t mask;
    uint32_t shift; /* MODER bit position (pin*2) */
} hp_pin_t;

hp_pin_t hp_gpio_pin_fast(uint8_t gpio);
static inline void hp_pin_write(const hp_pin_t *p, int v)
{
    p->port->BSRR = v ? p->mask : (p->mask << 16);
}
static inline int hp_pin_read(const hp_pin_t *p)
{
    return (p->port->IDR & p->mask) ? 1 : 0;
}
static inline void hp_pin_dir(const hp_pin_t *p, int output)
{
    uint32_t m = p->port->MODER & ~(3UL << p->shift);
    if (output) m |= (1UL << p->shift);
    p->port->MODER = m;
}

#endif
