/* HakrcProbe_OS minimal entry point (UART console + USB CDC reserved for GDB). */
#include "hp_os.h"
#include "board.h"
#include "drivers/gpio.h"
#include "drivers/uart.h"
#include "drivers/usb_cdc.h"
#include "core/gdb_server.h"

int main(void)
{
    hp_kernel_init();

    hp_gpio_init_pin(HP_BEEPER, HP_GPIO_OUT, HP_PUPD_NONE, 0);
    hp_gpio_write(HP_BEEPER, 0);

    hp_uart_init(HP_UART_1, 115200);
    hp_log("\n[HP] boot %s\n", HAKRCPROBE_OS_VERSION);

    hp_settings_load();
    hp_usb_cdc_init(); /* GDB RSP server (BMP-like split) */
    gdb_server_init();
    hp_log("[HP] UART1 console ready. USB CDC = GDB RSP.\n");

    hp_shell_init();

    while (1) {
        hp_usb_cdc_poll();
        gdb_server_poll();
        hp_shell_poll();
        hp_schedule();
    }
}
