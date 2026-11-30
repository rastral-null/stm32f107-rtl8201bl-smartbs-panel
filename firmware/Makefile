CC      := arm-none-eabi-gcc
OBJCOPY := arm-none-eabi-objcopy
SIZE    := arm-none-eabi-size

CPU     := -mcpu=cortex-m3 -mthumb
CFLAGS  := $(CPU) -O2 -g -Wall -Wextra -ffreestanding -fno-common -nostdlib
LDFLAGS := -T linker.ld -nostdlib -Wl,--gc-sections -Wl,-Map=test.map

SRC := startup.c main.c

all: test.bin

test.elf: $(SRC) linker.ld
	$(CC) $(CFLAGS) $(SRC) $(LDFLAGS) -o $@
	$(SIZE) $@

test.bin: test.elf
	$(OBJCOPY) -O binary $< $@

flash: test.bin
	st-flash --reset write test.bin 0x08000000

restore:
	st-flash --reset write $(HOME)/stm32_tablo/smart_bs_backup.bin 0x08000000

clean:
	rm -f test.elf test.bin test.map

.PHONY: all flash restore clean
