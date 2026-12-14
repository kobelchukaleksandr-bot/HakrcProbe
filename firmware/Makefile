# HakrcProbe_OS minimal build (USB + core)
TARGET  = hakrcprobe
CC      = arm-none-eabi-gcc
OBJCOPY = arm-none-eabi-objcopy
SIZE    = arm-none-eabi-size

CPU     = -mcpu=cortex-m4 -mthumb -mfpu=fpv4-sp-d16 -mfloat-abi=soft
CFLAGS  = $(CPU) -DSTM32F405xx -DHAKRCPROBE \
          -I. -Iinclude -Idrivers -Icore \
          -Wall -Wextra -Werror -Wno-unused-parameter \
          -Os -ffunction-sections -fdata-sections -g3 -std=gnu11
ASFLAGS = $(CPU) -x assembler-with-cpp
LDFLAGS = $(CPU) -Tlinker/STM32F405RGTX_FLASH.ld \
          -Wl,-Map=build/$(TARGET).map -Wl,--gc-sections \
          -nostartfiles -nostdlib -lgcc

SRC_C = \
  main.c \
  core/kernel.c \
  core/shell.c \
  core/settings.c \
  core/gdb_server.c \
  drivers/system.c \
  drivers/gpio.c \
  drivers/uart.c \
  drivers/usb_cdc.c \
  drivers/swd.c \
  drivers/jtag.c

SRC_S = startup/startup_stm32f405.s

OBJ = $(SRC_C:%.c=build/%.o) build/startup/startup_stm32f405.o

all: build/$(TARGET).elf build/$(TARGET).bin build/$(TARGET).hex size

build/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

build/%.o: %.s
	@mkdir -p $(dir $@)
	$(CC) $(ASFLAGS) -c $< -o $@

build/$(TARGET).elf: $(OBJ)
	@mkdir -p build
	$(CC) $(OBJ) $(LDFLAGS) -o $@
	@echo "--- HakrcProbe_OS built ---"

build/$(TARGET).bin: build/$(TARGET).elf
	$(OBJCOPY) -O binary $< $@

build/$(TARGET).hex: build/$(TARGET).elf
	$(OBJCOPY) -O ihex $< $@

size: build/$(TARGET).elf
	$(SIZE) $<

flash-dfu: build/$(TARGET).bin
	dfu-util -a 0 -s 0x08000000:leave -D build/$(TARGET).bin

clean:
	rm -rf build

.PHONY: all clean flash-dfu size
