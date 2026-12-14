# Архитектура HakrcProbe_OS

## Цели

- **Своя** лёгкая ОС/фреймворк для STM32F405 (без тяжёлых зависимостей).
- **Модульность**: функция = модуль с единым интерфейсом, можно включать/выключать.
- **Расширяемость**: новые протоколы/насадки добавляются без переписывания ядра.
- **Портативность внутри проекта**: вся HW-специфика в `board.h` + драйверах.

## Слои

```
+---------------------------+
|        apps / modes       |  (serial-probe, swd-probe, bus-scanner, ...)
+---------------------------+
|         modules/          |  probe_module_t реализации
+---------------------------+
|      core (HakrcProbe_OS) |  scheduler, shell, log, config, events
+---------------------------+
|         drivers/          |  gpio, uart, usb_cdc, swd, jtag, spi, i2c, sd, adc, pwm
+---------------------------+
|      board.h / HAL        |  пины, clock, регистры
+---------------------------+
|        STM32F405 HW       |
+---------------------------+
```

## Ядро (core)

- **scheduler**: кооперативный, тик от SysTick (1 мс). Задачи — периодические/готовые к запуску.
- **task**: `name`, `period_ms`, `fn(ctx)`, `enabled`.
- **event bus (простой)**: очередь событий (кнопка, команда shell, RX данные).
- **shell**: CLI по USB CDC (или UART) — `help`, `lsmod`, `mod start/stop`, `uart ...`, `sd ...`.
- **log**: кольцевой буфер + вывод в shell / запись на SD.
- **config**: key-value конфиг (позже — файл на SD).

## Интерфейс модуля

```c
typedef struct {
    const char *name;
    const char *desc;
    int  (*init)(void);
    int  (*start)(void);
    int  (*stop)(void);
    void (*poll)(void);      // вызывается из планировщика
} probe_module_t;
```

Модули регистрируются статически (таблица в `.modules` секции или простой массив).

## MVP (первый рабочий срез)

1. Загрузка, clock 168 МГц, SysTick.
2. GPIO: BEEPER, PINIO. LED_BLUE/GREEN на PA13/PA14 никогда не дёргаются:
   это собственные SWD-пины платы, прошивка оставляет их в reset-состоянии.
3. USB CDC shell (или fallback на USART1).
4. Лог на SD (SPI3) — после стабилизации USB/UART.
5. Модуль `serial`: USB <-> UART1 мост.
6. Модуль `uart_sniffer`: лог UART на SD.

## Уже реализовано

- SWD probe (bitbang SWD + GDB RSP поверх USB) — референс: Black Magic Probe.
- JTAG-DP транспорт (тот же GDB RSP поверх JTAG) с общими примитивами TAP
  для будущего generic-скана.
- Прошивка флеша цілі по SWD/JTAG (FPEC): блоки ≤256 Б, wait BSY між
  блоками, readback-верифікація кожного блоку, TAR-стрими не перетинають
  межі 4 КБ (інакше AHB-AP уводить адреси на +4 КБ).
- GDB: FPU-регістри за наявності FPU в цілі, DWT-watchpoints (Z2–Z4),
  `qMonitor` (reset/halt/resume/swdstat), X-бінарні пакети, `qCRC`, `p/P`.
- RAM-драйвер флешу цілі (stub у RAM, mailbox-протокол): erase/program
  на швидкості CPU; BKPT-патчі у флеші — лише clear-only заміни слова.
  FPB-компаратори на тестовому STM32F4 зупинки не давали (readback коректний).
- Bus-tools: бітбанг I2C (PB8/PB9) і SPI (SPI1-пини) із shell-командами.
- Signal-tools: TIM5 1 МГц, захоплення/генерація PWM і PPM, SBUS-декодер
  (loopback-самоперевірки на перемичці між серво-падами), ADC на бортових входах.
- AVR ISP: класичні AVR (ATmega/ATtiny) бітбангом на S9/S10/S11/S3.

## Дальше

- Generic JTAG TAP-скан, SWO-трейс.
- I2C/SPI сканер и дампер flash.
- HID-макросы.
- RF-насадки (CC1101/nRF24/ESP32) как внешние модули.

## Ограничения

- 192 КБ RAM — аккуратно с буферами (кольцевые буферы, без malloc в горячем пути).
- 1 МБ Flash — модули компонуются по фиче-флагам.
- USB FS (12 Мбит) — достаточно для CDC/SWD/HID, но не high-speed.
