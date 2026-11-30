# Smart BS queue display firmware (STM32F107 + HUB75 64x32 + RTL8201BL).
#
# Everything is built from this directory; lwIP comes from ../third_party/lwip.
# Requires arm-none-eabi-gcc, python3 (to embed the web page) and, for
# flashing, st-flash from stlink-tools.

TARGET  := smartbs
BUILD   := build
LWIP    := ../third_party/lwip

CC      := arm-none-eabi-gcc
OBJCOPY := arm-none-eabi-objcopy
SIZE    := arm-none-eabi-size
PYTHON  := python3

CPU     := -mcpu=cortex-m3 -mthumb

DEFS    := -DSTM32F10X_CL -DUSE_STDPERIPH_DRIVER
INC     := -I. -I$(BUILD) -Icmsis -Ispl/inc -Ieth -Iarch \
           -I$(LWIP)/src/include

CFLAGS  := $(CPU) -O2 -g -Wall -Wextra -ffreestanding -fno-builtin \
           -fno-common -ffunction-sections -fdata-sections $(DEFS) $(INC)
ASFLAGS := $(CPU) -g

LDSCRIPT := linker.ld
LDFLAGS  := $(CPU) -T $(LDSCRIPT) -nostdlib -Wl,--gc-sections \
            -Wl,-Map=$(BUILD)/$(TARGET).map

# ---------------------------------------------------------------------
# Sources
# ---------------------------------------------------------------------
APP_SRC := \
  main.c board.c display.c content.c font.c fmt.c util.c libc.c \
  netconf.c ethernetif.c httpd.c proto.c \
  cmsis/system_stm32f10x.c \
  spl/src/misc.c spl/src/stm32f10x_gpio.c spl/src/stm32f10x_rcc.c \
  eth/stm32_eth.c

# Only the lwIP modules this firmware uses (see lwipopts.h): IPv4, TCP, UDP,
# ICMP, ARP, Ethernet. DHCP/DNS/IPv6/PPP/altcp are compiled out.
LWIP_SRC := \
  $(LWIP)/src/core/def.c \
  $(LWIP)/src/core/inet_chksum.c \
  $(LWIP)/src/core/init.c \
  $(LWIP)/src/core/ip.c \
  $(LWIP)/src/core/mem.c \
  $(LWIP)/src/core/memp.c \
  $(LWIP)/src/core/netif.c \
  $(LWIP)/src/core/pbuf.c \
  $(LWIP)/src/core/sys.c \
  $(LWIP)/src/core/tcp.c \
  $(LWIP)/src/core/tcp_in.c \
  $(LWIP)/src/core/tcp_out.c \
  $(LWIP)/src/core/timeouts.c \
  $(LWIP)/src/core/udp.c \
  $(LWIP)/src/core/ipv4/etharp.c \
  $(LWIP)/src/core/ipv4/icmp.c \
  $(LWIP)/src/core/ipv4/ip4.c \
  $(LWIP)/src/core/ipv4/ip4_addr.c \
  $(LWIP)/src/netif/ethernet.c

APP_OBJ  := $(patsubst %.c,$(BUILD)/%.o,$(APP_SRC))
LWIP_OBJ := $(patsubst $(LWIP)/src/%.c,$(BUILD)/lwip/%.o,$(LWIP_SRC))
OBJ      := $(APP_OBJ) $(LWIP_OBJ) $(BUILD)/startup_stm32f10x_cl.o

# ---------------------------------------------------------------------
# Rules
# ---------------------------------------------------------------------
all: $(BUILD)/$(TARGET).bin

$(BUILD)/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/lwip/%.o: $(LWIP)/src/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/startup_stm32f10x_cl.o: startup_stm32f10x_cl.s
	@mkdir -p $(dir $@)
	$(CC) $(ASFLAGS) -c $< -o $@

# The control page is embedded into flash as a byte array.
$(BUILD)/webpage.h: web/index.html ../tools/embed_html.py
	@mkdir -p $(dir $@)
	$(PYTHON) ../tools/embed_html.py $< $@ s_index_html

$(BUILD)/httpd.o: $(BUILD)/webpage.h

$(BUILD)/$(TARGET).elf: $(OBJ) $(LDSCRIPT)
	$(CC) $(LDFLAGS) $(OBJ) -lgcc -o $@
	$(SIZE) $@

$(BUILD)/$(TARGET).bin: $(BUILD)/$(TARGET).elf
	$(OBJCOPY) -O binary $< $@

flash: $(BUILD)/$(TARGET).bin
	st-flash --reset write $< 0x08000000

# Host-side unit tests for the platform-independent code (util.c, fmt.c).
HOSTCC := cc
TEST_BIN := $(BUILD)/test_util

$(TEST_BIN): ../tests/test_util.c util.c fmt.c util.h fmt.h
	@mkdir -p $(dir $@)
	$(HOSTCC) -std=c99 -O1 -g -Wall -Wextra -I. \
	  ../tests/test_util.c util.c fmt.c -o $@

test: $(TEST_BIN)
	./$(TEST_BIN)

restore:
	st-flash --reset write $(HOME)/stm32_tablo/smart_bs_backup.bin 0x08000000

clean:
	rm -rf $(BUILD)

.PHONY: all flash test restore clean
.DELETE_ON_ERROR:
