# HakrcProbe

**HakrcProbe** — открытый мультиинструмент («зонд») для реверс-инжиниринга и
аппаратного хакинга на базе полётного контроллера **HAKRC F405 WING V1**
(STM32F405RGT6). Прошивка — собственная модульная ОС **HakrcProbe_OS**
(bare-metal, без HAL и внешних USB-стеков).

> Только для легального использования: свои устройства, лаборатория, CTF,
> исследования с разрешения владельца.

## Что уже работает

- [x] Своя USB CDC-консоль (OTG FS, PA11/PA12) — виртуальный COM-порт без USB-TTL
- [x] Shell по USB CDC: `help`, `version`, `uptime`, `lsmod`, `usbinfo`,
      `mod start|stop`, `baud`, `swdstat`, `reboot` (`led1|led2` отключены:
      PA13/PA14 — собственные SWD-пины платы, прошивка их не трогает)
- [x] UART1 fallback-консоль (если USB не перечислился) — отладочный UART 115200
- [x] Модуль `serial`: міст USB ↔ UART1 (PA9/PA10, 3.3V) у режимі USB-TTL —
      baud/парність/стоп/біти від хост-термінала (SET_LINE_CODING) застосовуються
      до UART1 автоматично; baud також задається з shell; вихід `+++` (guard 1с)
- [x] Модуль `swd`: SWD-зонд (bitbang на серво-пинах S1/S2/S3) + GDB RSP по USB CDC:
      halt/continue/step (vCont), регистры, память, Ctrl-C, detach;
      breakpoint'ы: BKPT-патч в RAM (работает), FPB-компараторы программируются,
      DWT-watchpoints Z2/Z3/Z4; FPU-регістри (fpscr + d0–d15) — коли у цілі є FPU;
      `qMonitor` (reset/halt/resume/swdstat);
      прошивка флеша цілі (FPEC): erase/program по блоках 256 Б із wait BSY,
      перевіркою SR і readback-верифікацією кожного блоку (повтор при розбіжності),
      межі 4 КБ не перетинаються одним TAR-стримом.
      Швидкості на залізі: читання ~38 КБ/с, запис флеша через GDB ~9 КБ/с із верифікацією
      (`swdstat` — лічильники помилок, `swdstat reset` — скидання)
- [x] Модуль `jtag`: JTAG-DP-транспорт GDB RSP (TCK=S4, TMS=S5, TDI=S6, TDO=S7,
      nTRST=S8, nRESET общий S3) — тот же DP/AP слой, что SWD.
      На плате HAKRC F405 WING end-to-end не проверен: PB3/PB4 уходят под microSD-слот
- [x] Bus-tools у shell: I2C bitbang на PB8/PB9 (`i2c scan|read|write`, на платі
      знайдено 0x1e і 0x76) і SPI bitbang на пінах SPI1 (`spi id|read|write`;
      бортовий IMU на цій платі стартує не в SPI-режимі, тому не відповідає);
      дамп I2C EEPROM (`eeprom dump`), SPI NOR (`nor id|dump|erase|write`),
      монітор INA219 (`ina219`) і 1-Wire/DS18B20 (`onewire scan|temp`, пін S9,
      потрібна зовнішня підтяжка 4.7k до 3.3V)
- [x] AVR ISP: програмування класичних AVR (ATmega/ATtiny) бітбангом на сервопінах
      S9=SCK, S10=MOSI, S11=MISO, S3=RESET (`avr id|read|erase|write|eeread|eewrite`);
      ціль живиться окремо, спільний GND. Живий тест — на AVR-платі
- [x] Модуль `signal`: TIM5 1 МГц — захоплення PWM (`sig measure`), PPM-декодування,
      SBUS-декодування (100 кбод, автополярність), генератор PWM (`sig pwm`),
      loopback-самоперевірки (`sig loopback|ppmloop|sbusloop|scanloop`, потрібна
      перемичка між серво-падами на платі зонда), ADC (`adc avbat|curr|rssi|airspeed|vref`,
      VDDA оцінюється за VREFINT із fallback 3300 мВ)
- [x] RAM-драйвер флешу цілі: stub у RAM цілі програмує/стирає на швидкості CPU
      з опитуванням BSY по словах (fallback — AP-цикл); BKPT-патчі у флеші —
      коли нова половина слова виходить лише очищенням бітів, інакше потрібен
      FPB. Примітка: FPB-компаратори на тестовому STM32F4 програмуються коректно
      (readback), але зупинки на контрольному RAM-коді не давали — для флеш-точок
      використовуй BKPT там, де це можливо, і DWT-watchpoints для даних
- [x] Программное переключение без кнопок/USB: режимы по `+++`, `dfu` (ROM DFU
      без кнопки BOOT), `usbreset` (soft reconnect USB), `reboot`

## План развития

- [ ] Serial probe: выбор UART/baud, сниффер и лог на SD
- [ ] SWD/JTAG: BKPT-патчинг во flash, FPU-регистры в GDB, generic JTAG TAP-скан, SWO-трейс
- [ ] Bus tools: I2C/SPI scan, дамп EEPROM / SPI NOR flash
- [ ] Сигнальные инструменты: PWM/PPM/SBUS, ADC-замеры
- [ ] HID-макросы, CAN (SLCAN), IR
- [ ] RF-насадки: CC1101, nRF24, LoRa, ESP32 (Wi-Fi/BLE)

## Железо

| Параметр | Значение |
|---|---|
| MCU | STM32F405RGT6 (168 МГц, 1 МБ Flash, 192 КБ RAM) |
| USB | OTG FS (PA11/PA12), CDC ACM |
| UART | 6× (USART1–3, UART4–6) |
| SPI | SPI1 (IMU), SPI2 (OSD), SPI3 (MicroSD) |
| I2C | I2C1 (PB8/PB9) |
| Хранилище | MicroSD (SPI3, CS PC14) |
| ADC | VBAT, CURR, RSSI, AIRSPEED |
| GPIO/PWM | S1–S11, PINIO1/2, LED1/LED2, BEEPER |

Распиновка (прозвонка V1): [`docs/pinout.md`](docs/pinout.md).
Архитектура: [`docs/architecture.md`](docs/architecture.md).

Логика 3.3 В — большинство пинов не 5V-tolerant, внешние линии согласовывать.

## Структура

```
firmware/
├── main.c                  # точка входа
├── core/                   # HakrcProbe_OS: kernel, shell
├── drivers/                # system (clock), gpio, uart, usb_cdc, swd, jtag
├── modules/                # info, serial (мост), swd/jtag (GDB RSP + flash FPEC)
├── include/                # board.h, stm32f405.h, hp_os.h
├── linker/ · startup/      # STM32F405RGT6
└── Makefile
docs/                       # pinout, architecture
AGENTS.md                   # правила проекта: решения принимает владелец
```

## Сборка и прошивка

Требуется `arm-none-eabi-gcc`, `make`, `dfu-util`.

```bash
cd firmware
make            # сборка -> build/hakrcprobe.bin
make flash-dfu  # прошивка по DFU
```

Плата в DFU: зажать **BOOT**, нажать **RESET**, отпустить BOOT, затем `make flash-dfu`.

### Керування (поточна beta 0.3.0)

- **UART1 (PA9/PA10, 115200 8N1)** — консоль/shell (`help`, `version`, `reset`, `dfu`).
- **USB CDC (/dev/ttyACM0)** — GDB RSP сервер (BMP-like split).

Програмний вхід у DFU (без кнопки BOOT/перепідключення USB):
- з UART1 shell: `dfu`
- з GDB-порту (USB CDC), raw RSP monitor command:
  ```bash
  python3 -c "import serial,time; s=serial.Serial('/dev/ttyACM0',115200); s.write(b'$qRcmd,646675#6f'); time.sleep(0.2); s.close()"
  ```
  (`646675` = hex `dfu`)

## Использование

1. Подключить плату по USB (data-кабель).
2. Открыть COM-порт в **raw-режиме** (иначе host-termios ECHO будет дублировать ввод):
   - Linux: `picocom /dev/ttyACM0` или `stty -F /dev/ttyACM0 raw -echo`
   - Windows: любой терминал с raw-режимом; устройство видно как COM-порт (1209:484B, PID registration pending at pid.codes).
3. Shell-команды: `help`, `lsmod`, `usbinfo`, `mod start serial`.
   Стрілки вгору/вниз — історія команд; `swddelay`/`jtagdelay` — затримка бітбангу.
   В режиме моста `mod start serial` — трафик USB ↔ UART1 (`serial baud <n>` — скорость), выход **+++** после ≥1с тишины (плюсы не форвардятся).
   SWD: `mod start swd`, затем `gdb-multiarch -ex "target extended-remote /dev/ttyACM0"`.
   Проводка SWD: S1→SWCLK цели (PA14), S2→SWDIO цели (PA13), GND общий, S3→NRST опционально.
   JTAG: `mod start jtag`, проводка S4→TCK, S5→TMS, S6→TDI, S7→TDO, S8→nTRST цели.
   `mod start probe` — автопроба: спочатку SWD, при невдачі JTAG.
   PA13/PA14 платы зонда — собственные SWD для отладки, не трогать (табу);
   прошивка их никогда не инициализирует и не дёргает (LED на этих пинах отключены),
   иначе плата теряет собственный SWD.

UART1 (TX1/RX1) при недоступном USB — fallback-консоль 115200 8N1 (3.3V,
нужен USB-TTL только для этого пути).

## Статус

v0.2.0: USB CDC, shell, мост UART1, SWD/GDB-зонд с прошивкой флеша цели
и JTAG-DP-транспорт реализованы и проверены на железе (Linux host, цель STM32F405;
JTAG end-to-end — на платах с доступными PB3/PB4). Идёт развитие модулей зонда.
