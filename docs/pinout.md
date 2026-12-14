# Распиновка HAKRC F405 WING V1 (прозвонка)

Источник: ручная прозвонка платы (файл [`docs/pinout-probing-original.txt`](pinout-probing-original.txt)).
MCU: **STM32F405RGT6** (LQFP64).

> Примечание: это рабочая карта прозвонки. Перед использованием сверяй с конкретной платой/ревизией.

## Таблица пинов

| № | Пин МК | Сигнал | Назначение |
|---:|---|---|---|
| 1 | VBAT | VBAT | Питание резервных часов (RTC) |
| 2 | PC13 | ? | не определено |
| 3 | PC14 | SDCARD_CS | MicroSD chip select |
| 4 | PC15 | BEEPER | Буззер |
| 5 | PH0 / OSC_IN | OSC_IN | Кварц 8 МГц (вход) |
| 6 | PH1 / OSC_OUT | OSC_OUT | Кварц 8 МГц (выход) |
| 7 | NRST | NRST | Аппаратный сброс |
| 8 | PC0 | ADC_VBAT | Измерение напряжения батареи |
| 9 | PC1 | ADC_CURR | Измерение тока |
| 10 | PC2 | PINIO1 | C1 / C2 (user GPIO) |
| 11 | PC3 | PINIO2 | VTX / доп. нагрузка |
| 12 | VSSA | VSSA | Аналоговая земля |
| 13 | VDDA | VDDA | Аналоговое питание +3.3В |
| 14 | PA0 | UART4_TX | TX4 |
| 15 | PA1 | UART4_RX | RX4 |
| 16 | PA2 | UART2_TX | TX2 |
| 17 | PA3 | UART2_RX | RX2 |
| 18 | VSS | VSS | Земля |
| 19 | VDD | VDD | +3.3В |
| 20 | PA4 | IMU_CS | IMU (ICM-42688-P) CS |
| 21 | PA5 | SPI1_SCK | SPI1 (гироскоп) |
| 22 | PA6 | SPI1_MISO | SPI1 (гироскоп) |
| 23 | PA7 | SPI1_MOSI | SPI1 (гироскоп) |
| 24 | PC4 | ADC_RSSI | RSSI (ADC) |
| 25 | PC5 | ADC_AIRSPEED | Airspeed (ADC) |
| 26 | PB0 | S3 | PWM/Servo выход S3 |
| 27 | PB1 | S4 | PWM/Servo выход S4 |
| 28 | PB2 / BOOT1 | BOOT1 | Подтянут к земле |
| 29 | PB10 | S7 | PWM/Servo выход S7 |
| 30 | PB11 | S8 | PWM/Servo выход S8 |
| 31 | VCAP_1 | VCAP_1 | Конденсатор ядра (2.2 мкФ на землю) |
| 32 | VDD | VDD | +3.3В |
| 33 | PB12 | OSD_CS | OSD AT7456E CS |
| 34 | PB13 | SPI2_SCK | SPI2 (OSD) |
| 35 | PB14 | S10 | PWM/Servo выход S10 |
| 36 | PB15 | S11 | PWM/Servo выход S11 |
| 37 | PC6 | UART6_TX | TX6 |
| 38 | PC7 | UART6_RX | RX6 |
| 39 | PC8 | S5 | PWM/Servo выход S5 |
| 40 | PC9 | S6 | PWM/Servo выход S6 |
| 41 | PA8 | ? | не определено |
| 42 | PA9 | UART1_TX | TX1 |
| 43 | PA10 | UART1_RX | RX1 |
| 44 | PA11 | USB_D- | USB D- |
| 45 | PA12 | USB_D+ | USB D+ |
| 46 | PA13 / SWDIO | LED_BLUE | Синий LED (также SWDIO МК) |
| 47 | VCAP_2 | VCAP_2 | Конденсатор ядра (2.2 мкФ на землю) |
| 48 | VDD | VDD | +3.3В |
| 49 | PA14 / SWCLK | LED_GREEN | Зелёный LED (также SWCLK МК) |
| 50 | PA15 | S9 | PWM/Servo выход S9 |
| 51 | PC10 | UART3_TX | TX3 |
| 52 | PC11 | UART3_RX | RX3 |
| 53 | PC12 | UART5_TX | TX5 |
| 54 | PD2 | UART5_RX | RX5 |
| 55 | PB3 | SPI3_SCK | SPI3 (MicroSD) |
| 56 | PB4 | SPI3_MISO | SPI3 (MicroSD) |
| 57 | PB5 | SPI3_MOSI | SPI3 (MicroSD) |
| 58 | PB6 | S2 | PWM/Servo выход S2 |
| 59 | PB7 | S1 | PWM/Servo выход S1 |
| 60 | BOOT0 | BOOT0 | Кнопка BOOT |
| 61 | PB8 | I2C1_SCL | I2C1 SCL |
| 62 | PB9 | I2C1_SDA | I2C1 SDA |
| 63 | VSS | VSS | Земля |
| 64 | VDD | VDD | +3.3В |

## Сводка по периферии

- **UART:** USART1 (PA9/PA10), USART2 (PA2/PA3), USART3 (PC10/PC11), UART4 (PA0/PA1), UART5 (PC12/PD2), USART6 (PC6/PC7)
- **SPI:** SPI1 (PA5/6/7, CS PA4 — IMU), SPI2 (PB13 + OSD_CS PB12), SPI3 (PB3/4/5, CS PC14 — SD)
- **I2C:** I2C1 (PB8 SCL, PB9 SDA)
- **USB:** PA11 (DM), PA12 (DP)
- **ADC:** PC0 VBAT, PC1 CURR, PC4 RSSI, PC5 AIRSPEED
- **PWM/Servo:** S1 PB7, S2 PB6, S3 PB0, S4 PB1, S5 PC8, S6 PC9, S7 PB10, S8 PB11, S9 PA15, S10 PB14, S11 PB15
- **GPIO:** PC2 PINIO1, PC3 PINIO2, PC15 BEEPER
- **LED:** PA13 BLUE (SWDIO), PA14 GREEN (SWCLK)
- **SD:** SPI3 + PC14 CS

## Важные замечания для HakrcProbe

- **PA13/PA14 заняты под LED** — аппаратный SWD-разъём, скорее всего, не разведён штатно; для внешней отладки/прошивки использовать USB DFU (BOOT0) или аккуратно подпаяться к PA13/PA14/SWD. Прошивка HakrcProbe_OS эти пины никогда не инициализирует и не дёргает, чтобы не отбирать у платы собственный SWD.
- **Логика 3.3В**, большинство пинов не 5V-tolerant — использовать level-shifter при подключении к 5V UART/шинам.
- **S1-S11** — таймерные PWM-выходы, можно переиспользовать как GPIO/таймерные входы для захвата сигналов.
- **PINIO1/PINIO2** — свободные GPIO (удобно под режимные переключатели/питание модулей).
- **PC13, PA8** — не определены прозвонкой, проверить при ревизии.
