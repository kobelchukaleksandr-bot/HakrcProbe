/* HakrcProbe_OS public API */
#ifndef HAKRCPROBE_OS_H
#define HAKRCPROBE_OS_H

#include <stdint.h>
#include <stddef.h>

#define HP_MAX_TASKS   16
#define HP_MAX_MODULES 16
#define HP_SHELL_LINE  96

typedef void (*hp_task_fn_t)(void *ctx);

typedef struct {
    const char *name;
    hp_task_fn_t fn;
    void *ctx;
    uint32_t period_ms;
    uint32_t last_run;
    uint8_t enabled;
} hp_task_t;

typedef struct {
    const char *name;
    const char *desc;
    int  (*init)(void);
    int  (*start)(void);
    int  (*stop)(void);
    void (*poll)(void);
    uint8_t inited;
    uint8_t running;
} hp_module_t;

/* system / kernel */
void     hp_kernel_init(void);
uint32_t hp_ticks_ms(void);
void     hp_delay_ms(uint32_t ms);
int      hp_task_add(const char *name, hp_task_fn_t fn, void *ctx,
                     uint32_t period_ms, uint8_t enabled);
void     hp_schedule(void);
void     hp_enter_system_dfu(void);

/* modules */
int           hp_module_register(hp_module_t *mod);
hp_module_t  *hp_module_find(const char *name);
size_t        hp_module_count(void);
hp_module_t  *hp_module_at(size_t i);

/* console (USB CDC when enumerated, UART1 fallback) + log */
void hp_log(const char *fmt, ...);
int  hp_console_getc(void);        /* -1 if none */
int  hp_console_readable(void);
void hp_console_putc(char c);
void hp_console_puts(const char *s);
int  hp_console_is_usb(void);

/* serial bridge module */
int      hp_serial_set_baud(uint32_t baud);
uint32_t hp_serial_get_baud(void);
void     hp_serial_get_format(int *parity, int *stop, int *databits);
void     hp_serial_set_format(int parity, int stop, int databits);

/* persistent settings (own flash sector 11) */
void     hp_settings_load(void);
int      hp_settings_save(void);

/* shell */
void hp_shell_init(void);
void hp_shell_poll(void);

#endif /* HAKRCPROBE_OS_H */
