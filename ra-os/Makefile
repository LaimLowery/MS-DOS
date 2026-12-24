# =============================================================================
# Ra OS — Makefile for Raspberry Pi 3 Model B+ (BCM2837B0, AArch64)
# License: GPL-2.0 (see ra-os/LICENSE)
#
# Portable build system for Windows 10 (MSYS2/MinGW), Debian 13, and macOS.
# Default cross-compiler: aarch64-none-elf-gcc
# Override example (e.g. on Debian/Ubuntu with linux-gnu toolchain):
#   make CROSS_COMPILE=aarch64-linux-gnu-
# =============================================================================

CROSS_COMPILE ?= aarch64-none-elf-

CC      := $(CROSS_COMPILE)gcc
AS      := $(CROSS_COMPILE)gcc
LD      := $(CROSS_COMPILE)ld
OBJCOPY := $(CROSS_COMPILE)objcopy
OBJDUMP := $(CROSS_COMPILE)objdump
SIZE    := $(CROSS_COMPILE)size

BUILD_DIR := build
TARGET_ELF := $(BUILD_DIR)/kernel8.elf
TARGET_IMG := kernel8.img
LINKER_SCRIPT := boot/linker.ld

# Architecture and freestanding flags for BCM2837B0 (ARM Cortex-A53, AArch64)
# -mgeneral-regs-only prevents GCC from emitting SIMD/FP instructions before
# FP/SIMD context switching is implemented.
ARCH_FLAGS := -mcpu=cortex-a53 -mgeneral-regs-only -mstrict-align
COMMON_FLAGS := -ffreestanding -nostdlib -nostartfiles -nodefaultlibs \
                -fno-pie -fno-pic -fno-stack-protector -fno-common \
                -Wall -Wextra -Wshadow -Wpointer-arith \
                -O2 -g -Iinclude $(ARCH_FLAGS)

CFLAGS  := -std=c11 $(COMMON_FLAGS)
ASFLAGS := $(COMMON_FLAGS)
LDFLAGS := -T $(LINKER_SCRIPT) -nostdlib -Wl,--build-id=none -Wl,-Map=$(BUILD_DIR)/kernel8.map

ASM_SRCS := \
	boot/boot.S \
	boot/vectors.S

C_SRCS := \
	kernel/main.c \
	kernel/exceptions.c \
	kernel/string.c \
	kernel/smp.c \
	kernel/mmu.c \
	kernel/mm.c \
	kernel/syscall.c \
	drivers/uart.c \
	drivers/mailbox.c \
	drivers/fb.c \
	drivers/emmc.c \
	drivers/fat32.c \
	drivers/usb.c \
	gui/font8x16.c \
	gui/terminal.c \
	gui/desktop.c

OBJS := $(patsubst %.S,$(BUILD_DIR)/%.o,$(ASM_SRCS)) \
        $(patsubst %.c,$(BUILD_DIR)/%.o,$(C_SRCS))

.PHONY: all clean dump run-qemu run-qemu-headless info

all: $(TARGET_IMG)

$(BUILD_DIR)/%.o: %.S
	@mkdir -p $(dir $@)
	$(AS) $(ASFLAGS) -c $< -o $@

$(BUILD_DIR)/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(TARGET_ELF): $(OBJS) $(LINKER_SCRIPT)
	@mkdir -p $(dir $@)
	$(CC) $(ARCH_FLAGS) $(LDFLAGS) $(OBJS) -o $@
	$(SIZE) $@

$(TARGET_IMG): $(TARGET_ELF)
	$(OBJCOPY) -O binary $< $@
	@echo "Built $(TARGET_IMG) successfully (entry: 0x80000)."

dump: $(TARGET_ELF)
	$(OBJDUMP) -d -S $(TARGET_ELF) > $(BUILD_DIR)/kernel8.dis
	@echo "Disassembly written to $(BUILD_DIR)/kernel8.dis"

run-qemu: $(TARGET_IMG)
	qemu-system-aarch64 -M raspi3b -kernel $(TARGET_IMG) -serial stdio

run-qemu-headless: $(TARGET_IMG)
	qemu-system-aarch64 -M raspi3b -kernel $(TARGET_IMG) -serial stdio -display none

info:
	@echo "CROSS_COMPILE = $(CROSS_COMPILE)"
	@echo "CC            = $(CC)"
	@echo "TARGET_IMG    = $(TARGET_IMG)"

clean:
	rm -rf $(BUILD_DIR) $(TARGET_IMG)
