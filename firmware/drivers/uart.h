#ifndef HP_UART_H
#define HP_UART_H
#include <stdint.h>
#include "board.h"

int  hp_uart_init(hp_uart_id_t id, uint32_t baud);
/* Full frame format: parity 0=none,1=odd,2=even;
 * stop 0=1 bit, 1=1.5 bits, 2=2 bits (CDC SET_LINE_CODING encoding);
 * databits 7 or 8 (other values fall back to 8). */
int  hp_uart_init_ex(hp_uart_id_t id, uint32_t baud, int parity, int stop, int databits);
void hp_uart_break(hp_uart_id_t id, int on);
/* RX error counters per UART: [0]=ORE [1]=FE [2]=NE [3]=PE */
void hp_uart_stats_get(hp_uart_id_t id, uint32_t out[4]);
void hp_uart_stats_reset(hp_uart_id_t id);
void hp_uart_putc(hp_uart_id_t id, char c);
void hp_uart_puts(hp_uart_id_t id, const char *s);
int  hp_uart_getc(hp_uart_id_t id);    /* -1 if none */
int  hp_uart_readable(hp_uart_id_t id);

#endif
