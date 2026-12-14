#ifndef HP_USB_CDC_H
#define HP_USB_CDC_H
#include <stdint.h>

/* USB CDC ACM console (OTG FS device, polled). Call hp_usb_cdc_poll() often. */
void hp_usb_cdc_init(void);
void hp_usb_cdc_poll(void);
int  hp_usb_cdc_ready(void);      /* configured by host */
int  hp_usb_cdc_readable(void);
int  hp_usb_cdc_getc(void);       /* -1 if none */
void hp_usb_cdc_write(const uint8_t *data, uint32_t len); /* raw, blocking, no CR insertion */
int  hp_usb_cdc_try_write(const uint8_t *data, uint32_t len); /* one packet (<=64B), non-blocking; 1 if queued */
void hp_usb_cdc_putc(char c);     /* '\n' becomes "\r\n" */
void hp_usb_cdc_puts(const char *s);
void hp_usb_cdc_dump(void);       /* registers + event counters via hp_log */
int  hp_usb_cdc_dtr(void);
/* CDC line coding (baud/stop/parity/databits) as last set by the host via
 * SET_LINE_CODING. Version increments on every change (and on local set),
 * so consumers can poll for changes. stop/parity use CDC encodings:
 * stop 0=1bit,1=1.5,2=2; parity 0=none,1=odd,2=even. */
void hp_usb_cdc_get_line_coding(uint8_t out[7]);
uint32_t hp_usb_cdc_line_coding_version(void);
void hp_usb_cdc_set_line_coding(uint32_t baud, int stop, int parity, int databits);
void hp_usb_cdc_flush_rx(void);
void hp_usb_cdc_soft_disconnect(void);
void hp_usb_cdc_soft_reconnect(void); /* SDIS pulse: host re-enumerates, no cable pull */

#endif
