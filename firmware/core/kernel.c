/* HakrcProbe_OS kernel: tasks, modules, console, minimal printf. */
#include "hp_os.h"
#include "board.h"
#include "drivers/uart.h"
#include "drivers/usb_cdc.h"
#include <stdarg.h>
#include <string.h>

static hp_task_t tasks[HP_MAX_TASKS];
static size_t task_count;
static hp_module_t *modules[HP_MAX_MODULES];
static size_t module_count;

int hp_task_add(const char *name, hp_task_fn_t fn, void *ctx,
                uint32_t period_ms, uint8_t enabled)
{
    if (task_count >= HP_MAX_TASKS) return -1;
    hp_task_t *t = &tasks[task_count++];
    t->name = name; t->fn = fn; t->ctx = ctx;
    t->period_ms = period_ms; t->last_run = 0; t->enabled = enabled;
    return 0;
}

void hp_schedule(void)
{
    uint32_t now = hp_ticks_ms();
    for (size_t i = 0; i < task_count; i++) {
        hp_task_t *t = &tasks[i];
        if (!t->enabled || t->fn == 0) continue;
        if ((uint32_t)(now - t->last_run) >= t->period_ms) {
            t->last_run = now;
            t->fn(t->ctx);
        }
    }
    for (size_t i = 0; i < module_count; i++) {
        if (modules[i] != 0 && modules[i]->running && modules[i]->poll != 0)
            modules[i]->poll();
    }
}

int hp_module_register(hp_module_t *mod)
{
    if (mod == 0 || module_count >= HP_MAX_MODULES) return -1;
    modules[module_count++] = mod;
    return 0;
}
hp_module_t *hp_module_find(const char *name)
{
    for (size_t i = 0; i < module_count; i++)
        if (strcmp(modules[i]->name, name) == 0) return modules[i];
    return 0;
}
size_t hp_module_count(void) { return module_count; }
hp_module_t *hp_module_at(size_t i)
{
    return i < module_count ? modules[i] : (hp_module_t *)0;
}

/* Console: UART1 (service/debug). USB CDC is reserved for GDB server (BMP-like split). */
int hp_console_is_usb(void) { return 0; }

void hp_console_putc(char c)
{
    if (c == '\n') hp_uart_putc(HP_UART_1, '\r');
    hp_uart_putc(HP_UART_1, c);
}
void hp_console_puts(const char *s)
{
    hp_uart_puts(HP_UART_1, s);
}
int hp_console_readable(void)
{
    return hp_uart_readable(HP_UART_1);
}
int hp_console_getc(void)
{
    return hp_uart_getc(HP_UART_1);
}

/* Minimal printf: %[0][width]s %c %d %u %x %X %% */
static void outc(char c) { hp_console_putc(c); }

/* Format unsigned into tmp (LSB-first then reversed by caller via len). */
static uint32_t fmt_u32(char *tmp, unsigned long v, unsigned base, int upper)
{
    uint32_t n = 0;
    if (v == 0) { tmp[n++] = '0'; return n; }
    while (v != 0) {
        unsigned d = (unsigned)(v % base);
        tmp[n++] = (char)(d < 10U ? ('0' + d) : ((upper ? 'A' : 'a') + (d - 10U)));
        v /= base;
    }
    return n; /* digits in reverse order */
}

void hp_log(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    for (const char *p = fmt; *p; p++) {
        if (*p != '%') { outc(*p); continue; }
        p++;
        if (!*p) break;
        int zero_pad = 0;
        int width = 0;
        if (*p == '0') { zero_pad = 1; p++; }
        while (*p >= '0' && *p <= '9') { width = width * 10 + (*p - '0'); p++; }
        char conv = *p;
        char tmp[32];
        uint32_t tlen = 0;
        int neg = 0;
        const char *sval = 0;
        int is_num = 1;
        switch (conv) {
        case 's': sval = va_arg(ap, const char *); if (!sval) sval = "(null)"; is_num = 0; break;
        case 'c': tmp[0] = (char)va_arg(ap, int); tlen = 1; is_num = 0; break;
        case 'd': {
            long v = va_arg(ap, int);
            if (v < 0) { neg = 1; v = -v; }
            tlen = fmt_u32(tmp, (unsigned long)v, 10U, 0);
            break; }
        case 'u': tlen = fmt_u32(tmp, va_arg(ap, unsigned int), 10U, 0); break;
        case 'x': tlen = fmt_u32(tmp, va_arg(ap, unsigned int), 16U, 0); break;
        case 'X': tlen = fmt_u32(tmp, va_arg(ap, unsigned int), 16U, 1); break;
        case '%': tmp[0] = '%'; tlen = 1; is_num = 0; break;
        default: tmp[0] = '%'; tmp[1] = conv; tlen = 2; is_num = 0; break;
        }
        if (!is_num) {
            const char *str = sval ? sval : tmp;
            uint32_t slen = sval ? (uint32_t)strlen(sval) : tlen;
            for (int i = (int)slen; i < width; i++) outc(' ');
            for (uint32_t i = 0; i < slen; i++) outc(str[i]);
            continue;
        }
        uint32_t total = tlen + (neg ? 1U : 0U);
        int pad = width - (int)total;
        if (pad < 0) pad = 0;
        if (!zero_pad) { for (int i = 0; i < pad; i++) outc(' '); }
        if (neg) outc('-');
        if (zero_pad) { for (int i = 0; i < pad; i++) outc('0'); }
        for (uint32_t i = tlen; i > 0; i--) outc(tmp[i - 1U]);
    }
    va_end(ap);
}
