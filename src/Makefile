# Build the SM-J320FN bring-up payload.
#
# Toolchain: Arm GNU Toolchain (arm-none-eabi-gcc/objcopy) in $PATH or
# pass CROSS=/path/to/arm-none-eabi- on the make command line.

CROSS     ?= arm-none-eabi-
CC        := $(CROSS)gcc
OBJCOPY   := $(CROSS)objcopy
SIZE      := $(CROSS)size
PYTHON    ?= python3
HOSTCC    ?= cc

ROOT      := $(abspath ..)
OUT       := $(ROOT)/out

C_SRCS := \
	main.c \
	cpu.c \
	traps.c \
	log.c \
	lib/string.c \
	lib/printf.c \
	console/fbcon.c \
	console/font8x8.c \
	drivers/gic.c \
	drivers/timer.c \
	drivers/watchdog.c \
	drivers/clocks.c \
	drivers/dispc.c \
	drivers/emmc.c

S_SRCS := start.S vectors.S

OBJS := $(addprefix $(OUT)/obj/,$(C_SRCS:.c=.o) $(S_SRCS:.S=.o))
LIBGCC := $(shell $(CC) -print-libgcc-file-name)

CFLAGS := -mcpu=cortex-a7 -marm -mfpu=neon-vfpv4 \
	-mfloat-abi=soft -ffreestanding -nostdlib -fno-builtin \
	-fno-stack-protector -fno-pic -fno-pie -fno-common -O2 -g \
	-Wall -Wextra -Werror -MMD -MP -I$(CURDIR)

DEPS := $(OBJS:.o=.d)
-include $(DEPS)

LDFLAGS := -nostdlib -T $(CURDIR)/j3boot.ld -Wl,--build-id=none \
	-Wl,-Map=$(OUT)/j3boot.map

BOOT_CMD := $(ROOT)/tools/mkbootimg.py
CMD_LINE ?= console=ttyS1,115200n8

.PHONY: all clean check

all: $(OUT)/boot.img

$(OUT)/obj/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(OUT)/obj/%.o: %.S
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(OUT)/j3boot.elf: $(OBJS) j3boot.ld
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $(OBJS) $(LIBGCC)

$(OUT)/j3boot.bin: $(OUT)/j3boot.elf
	$(OBJCOPY) -O binary $< $@
	$(PYTHON) $(ROOT)/tools/check_image.py elf $(OUT)/j3boot.elf
	$(SIZE) $<

$(OUT)/boot.img: $(OUT)/j3boot.bin $(BOOT_CMD)
	$(PYTHON) $(BOOT_CMD) \
		--kernel $(OUT)/j3boot.bin \
		--output $@ \
		--odin-tar $(OUT)/j3boot-odin.tar \
		--cmdline "$(CMD_LINE)" \
		--board "j3boot"
	$(PYTHON) $(ROOT)/tools/check_image.py boot $@

check: $(OUT)/boot.img
	$(PYTHON) -m unittest discover -s $(ROOT)/tests -v
	$(HOSTCC) -O2 -Wall -Wextra -Werror -I$(CURDIR)/lib \
		$(ROOT)/tests/test_printf.c lib/printf.c lib/string.c \
		-o $(OUT)/test_printf
	$(OUT)/test_printf

clean:
	rm -rf $(OUT)
