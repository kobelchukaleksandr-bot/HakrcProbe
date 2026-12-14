/*
 * HakrcProbe board: HAKRC F405 WING V1 (STM32F405RGT6)
 * Pin map from manual probing (docs/pinout.md). Logic level 3.3V.
 */
#ifndef HAKRCPROBE_BOARD_H
#define HAKRCPROBE_BOARD_H

#include <stdint.h>

#define HAKRCPROBE_BOARD_NAME "HAKRC F405 WING V1"
#define HAKRCPROBE_MCU        "STM32F405RGT6"
#define HAKRCPROBE_OS_NAME    "HakrcProbe_OS"
#define HAKRCPROBE_OS_VERSION "0.3.0-beta"

/* Clocks: HSE 8MHz -> PLL -> SYSCLK 168MHz, USB 48MHz (PLLQ=7) */
#define HSE_VALUE_HZ  8000000UL
#define SYSCLK_HZ     168000000UL
#define AHB_HZ        168000000UL
#define APB1_HZ       42000000UL
#define APB2_HZ       84000000UL

/* GPIO pin encoding: port<<4 | pin */
#define HP_GPIO(port, pin) ((uint8_t)(((port) << 4) | ((pin) & 0x0F)))
#define HP_GPIO_PORT(x)    ((uint8_t)((x) >> 4))
#define HP_GPIO_PIN(x)     ((uint8_t)((x) & 0x0F))
enum { HP_PORT_A = 0, HP_PORT_B = 1, HP_PORT_C = 2, HP_PORT_D = 3, HP_PORT_H = 7 };

/* LEDs (per probing: PA13 blue-label, PA14 green-label; colours on PCB may differ)
 * PA13/PA14 are also this MCU's own SWDIO/SWCLK: RESERVED for debugging
 * HakrcProbe itself. TABOO: never use them for target SWD (target SWD is
 * bitbanged on S1/S2, see HP_SWD_* below), and firmware must NEVER init or
 * drive them as GPIO -- doing so muxes the pins away from SWD and makes
 * any board running this OS unreachable over SWD. Kept for reference only. */
#define HP_LED1 HP_GPIO(HP_PORT_A, 13)  /* PA13 / own SWDIO - reserved, do not drive */
#define HP_LED2 HP_GPIO(HP_PORT_A, 14)  /* PA14 / own SWCLK - reserved, do not drive */
#define HP_BEEPER HP_GPIO(HP_PORT_C, 15)
#define HP_PINIO1 HP_GPIO(HP_PORT_C, 2)
#define HP_PINIO2 HP_GPIO(HP_PORT_C, 3)

/* USB OTG FS */
#define HP_USB_DM HP_GPIO(HP_PORT_A, 11)
#define HP_USB_DP HP_GPIO(HP_PORT_A, 12)

/* UARTs */
#define HP_UART1_TX HP_GPIO(HP_PORT_A, 9)
#define HP_UART1_RX HP_GPIO(HP_PORT_A, 10)
#define HP_UART2_TX HP_GPIO(HP_PORT_A, 2)
#define HP_UART2_RX HP_GPIO(HP_PORT_A, 3)
#define HP_UART3_TX HP_GPIO(HP_PORT_C, 10)
#define HP_UART3_RX HP_GPIO(HP_PORT_C, 11)
#define HP_UART4_TX HP_GPIO(HP_PORT_A, 0)
#define HP_UART4_RX HP_GPIO(HP_PORT_A, 1)
#define HP_UART5_TX HP_GPIO(HP_PORT_C, 12)
#define HP_UART5_RX HP_GPIO(HP_PORT_D, 2)
#define HP_UART6_TX HP_GPIO(HP_PORT_C, 6)
#define HP_UART6_RX HP_GPIO(HP_PORT_C, 7)

typedef enum {
    HP_UART_1 = 0, HP_UART_2, HP_UART_3, HP_UART_4, HP_UART_5, HP_UART_6,
    HP_UART_COUNT
} hp_uart_id_t;

/* SPI / I2C / SD / ADC (for future modules; pins fixed from probing) */
#define HP_SPI1_SCK  HP_GPIO(HP_PORT_A, 5)
#define HP_SPI1_MISO HP_GPIO(HP_PORT_A, 6)
#define HP_SPI1_MOSI HP_GPIO(HP_PORT_A, 7)
#define HP_IMU_CS    HP_GPIO(HP_PORT_A, 4)
#define HP_SPI2_SCK  HP_GPIO(HP_PORT_B, 13)
#define HP_OSD_CS    HP_GPIO(HP_PORT_B, 12)
#define HP_SPI3_SCK  HP_GPIO(HP_PORT_B, 3)
#define HP_SPI3_MISO HP_GPIO(HP_PORT_B, 4)
#define HP_SPI3_MOSI HP_GPIO(HP_PORT_B, 5)
#define HP_SDCARD_CS HP_GPIO(HP_PORT_C, 14)
/* Target I2C bus (bus-tools module): designated for external target devices */
#define HP_I2C1_SCL  HP_GPIO(HP_PORT_B, 8)  /* PB8: target I2C1_SCL */
#define HP_I2C1_SDA  HP_GPIO(HP_PORT_B, 9)  /* PB9: target I2C1_SDA */
#define HP_ADC_VBAT      HP_GPIO(HP_PORT_C, 0)
#define HP_ADC_CURR      HP_GPIO(HP_PORT_C, 1)
#define HP_ADC_RSSI      HP_GPIO(HP_PORT_C, 4)
#define HP_ADC_AIRSPEED  HP_GPIO(HP_PORT_C, 5)

/* SWD probe pins (bitbang to TARGET, on servo output pads):
 * SWCLK=S1(PB7), SWDIO=S2(PB6), nRESET=S3(PB0). PINIO1/PINIO2 stay free. */
#define HP_SWD_CLK    HP_S1
#define HP_SWD_IO     HP_S2
#define HP_SWD_nRESET HP_S3

/* JTAG probe pins (bitbang to TARGET, servo pads): TCK=S4(PB1),
 * TMS=S5(PC8), TDI=S6(PC9), TDO=S7(PB10), nTRST=S8(PB11);
 * core nRESET shared with SWD (S3/PB0). S9..S11 stay free (e.g. SWO in). */
#define HP_JTAG_TCK HP_S4
#define HP_JTAG_TMS HP_S5
#define HP_JTAG_TDI HP_S6
#define HP_JTAG_TDO HP_S7
#define HP_JTAG_nTRST HP_S8

/* Servo/PWM outputs (timer outputs on FC; reusable as GPIO) */
#define HP_S1  HP_GPIO(HP_PORT_B, 7)
#define HP_S2  HP_GPIO(HP_PORT_B, 6)
#define HP_S3  HP_GPIO(HP_PORT_B, 0)
#define HP_S4  HP_GPIO(HP_PORT_B, 1)
#define HP_S5  HP_GPIO(HP_PORT_C, 8)
#define HP_S6  HP_GPIO(HP_PORT_C, 9)
#define HP_S7  HP_GPIO(HP_PORT_B, 10)
#define HP_S8  HP_GPIO(HP_PORT_B, 11)
#define HP_S9  HP_GPIO(HP_PORT_A, 15)
#define HP_S10 HP_GPIO(HP_PORT_B, 14)
#define HP_S11 HP_GPIO(HP_PORT_B, 15)

#endif /* HAKRCPROBE_BOARD_H */
