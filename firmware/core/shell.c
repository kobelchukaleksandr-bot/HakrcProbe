/* Minimal USB shell (USB+core build). */
#include "hp_os.h"
#include "board.h"
#include "drivers/usb_cdc.h"
#include "stm32f405.h"
#include <string.h>

static char line[128];
static size_t line_len;

static int streq(const char *a, const char *b) { return strcmp(a, b) == 0; }

static void prompt(void) { hp_console_puts("hp> "); }

static void cmd_help(void)
{
    hp_log("Commands:\n");
    hp_log("  help\n");
    hp_log("  version\n");
    hp_log("  reset\n");
    hp_log("  dfu\n");
}

static void cmd_reset(void)
{
    hp_log("Rebooting...\n");
    hp_delay_ms(50);
    /* SCB->AIRCR = VECTKEY | SYSRESETREQ */
    *(volatile uint32_t *)0xE000ED0CUL = 0x05FA0004UL;
    while (1) {}
}

static void cmd_dfu(void)
{
    hp_log("Entering ROM DFU bootloader...\n");
    hp_delay_ms(50);
    __asm volatile("cpsid i");
    /* Jump to system memory bootloader (STM32F405). */
    uint32_t addr = 0x1FFF0000UL;
    uint32_t sp = *(volatile uint32_t *)addr;
    uint32_t rh = *(volatile uint32_t *)(addr + 4UL);
    __asm volatile("msr msp, %0" :: "r"(sp));
    ((void (*)(void))rh)();
}

static void handle_line(char *s)
{
    while (*s == ' ' || *s == '\t') s++;
    if (*s == 0) return;
    if (streq(s, "help")) { cmd_help(); return; }
    if (streq(s, "version")) {
        hp_log("HakrcProbe_OS %s\nBoard: %s\nMCU: STM32F405RGT6 SYSCLK=%lu Hz\n",
               HAKRCPROBE_OS_VERSION, HAKRCPROBE_BOARD_NAME, (unsigned long)SYSCLK_HZ);
        return;
    }
    if (streq(s, "reset")) { cmd_reset(); return; }
    if (streq(s, "dfu")) { cmd_dfu(); return; }
    hp_log("unknown: %s (try 'help')\n", s);
}

void hp_shell_init(void)
{
    line_len = 0;
    hp_log("HakrcProbe_OS %s (%s)\n", HAKRCPROBE_OS_VERSION, HAKRCPROBE_BOARD_NAME);
    hp_log("Type 'help'.\n");
    prompt();
}

void hp_shell_poll(void)
{
    while (hp_console_readable()) {
        int c = hp_console_getc();
        if (c < 0) break;
        if (c == '\r' || c == '\n') {
            if (line_len == 0) { prompt(); continue; }
            hp_console_puts("\r\n");
            line[line_len] = 0;
            handle_line(line);
            line_len = 0;
            prompt();
            continue;
        }
        if (c == 0x08 || c == 0x7f) {
            if (line_len > 0) {
                line_len--;
                hp_console_puts("\b \b");
            }
            continue;
        }
        if (c >= 0x20 && c < 0x7f && line_len + 1 < sizeof(line)) {
            line[line_len++] = (char)c;
            char echo[2] = { (char)c, 0 };
            hp_console_puts(echo);
        }
    }
}
