# SPDX-License-Identifier: GPL-3.0-only
# Makefile — LumaOS Root Build
#
# Usage :
#   make build    — Compile le kernel + bootloader + user programs + disk image
#   make run      — Build + lance QEMU avec OVMF + disk image
#   make debug    — Build + QEMU avec gdbstub (freeze au boot, port 1234)
#   make userprogs — Build standalone ELF64 user programs
#   make disk     — Create FAT32 disk image (Phase 6)
#   make clean    — Nettoie tout
#
# Prérequis :
#   - LLVM/Clang + LLD dans le PATH
#   - QEMU (qemu-system-x86_64) dans le PATH
#   - OVMF_CODE.fd et OVMF_VARS.fd dans tools/ovmf/
#   - Python 3 dans le PATH

# --- Chemins ---
BUILD_DIR := build
OVMF_DIR  := tools/ovmf
EFI_ROOT  := $(BUILD_DIR)/efi_root
DISK_IMG  := $(BUILD_DIR)/disk.img
NVME_IMG  := $(BUILD_DIR)/nvme.img

# --- Toolchain ---
CC      := clang
LD      := ld.lld
PYTHON  := python3
QEMU    := qemu-system-x86_64

# --- User programs ---
USERPROG_DIR  := userprogs
USERPROG_ELF  := $(BUILD_DIR)/userprogs/hello.elf

# --- Binaries ---
EFI_BIN    := $(BUILD_DIR)/boot/BOOTX64.EFI
KERNEL_BIN := $(BUILD_DIR)/kernel/kernel.elf

.PHONY: all build run debug clean kernel bootloader image disk userprogs

all: build

# build : tout compiler + créer l'image FAT virtuelle + disk image
build: kernel bootloader image disk

kernel:
	@echo "=== Building Kernel ==="
	$(MAKE) -C kernel

bootloader:
	@echo "=== Building Bootloader ==="
	$(MAKE) -C boot/efi

# userprogs : build standalone ELF64 user programs
userprogs: $(USERPROG_ELF) $(BUILD_DIR)/userprogs/input.elf $(BUILD_DIR)/userprogs/paint.elf $(BUILD_DIR)/userprogs/surftest.elf $(BUILD_DIR)/userprogs/desktop.elf $(BUILD_DIR)/userprogs/multi.elf $(BUILD_DIR)/userprogs/appa.elf $(BUILD_DIR)/userprogs/appb.elf

$(USERPROG_ELF): $(USERPROG_DIR)/hello.S $(USERPROG_DIR)/userprog.ld
	@echo "=== Building user program (ELF64) ==="
	@mkdir -p $(BUILD_DIR)/userprogs
	$(CC) --target=x86_64-unknown-none -ffreestanding -nostdlib -c $(USERPROG_DIR)/hello.S -o $(BUILD_DIR)/userprogs/hello.o
	$(LD) -T $(USERPROG_DIR)/userprog.ld -nostdlib --oformat elf64-x86-64 -o $@ $(BUILD_DIR)/userprogs/hello.o
	@echo "  hello.elf → $@"

# image : copier BOOTX64.EFI + kernel.elf dans le FAT root pour QEMU
image: kernel bootloader
	@mkdir -p $(EFI_ROOT)/EFI/BOOT
	@cp $(EFI_BIN) $(EFI_ROOT)/EFI/BOOT/BOOTX64.EFI
	@cp $(KERNEL_BIN) $(EFI_ROOT)/kernel.elf
	@echo "=== Image ready ==="
	@echo "  BOOTX64.EFI → $(EFI_ROOT)/EFI/BOOT/BOOTX64.EFI"
	@echo "  kernel.elf  → $(EFI_ROOT)/kernel.elf"

# disk : create FAT32 disk image with user programs (Phase 6)
disk: userprogs
	@echo "=== Creating FAT32 disk image ==="
	@# Phase 7f.5: firmware loader test file (pattern checked by kernel/firmware.c)
	$(PYTHON) -c "import sys; n=196613; open(sys.argv[1],'wb').write(bytes(((i*131+(i>>8)*7+0x5A)&0xFF) for i in range(n)))" $(BUILD_DIR)/fwtest.bin
	$(PYTHON) tools/create_disk.py $(DISK_IMG) $(USERPROG_ELF) $(BUILD_DIR)/userprogs/input.elf $(BUILD_DIR)/userprogs/paint.elf $(BUILD_DIR)/userprogs/surftest.elf $(BUILD_DIR)/userprogs/desktop.elf $(BUILD_DIR)/userprogs/multi.elf $(BUILD_DIR)/userprogs/appa.elf $(BUILD_DIR)/userprogs/appb.elf $(BUILD_DIR)/fwtest.bin

# run : build + QEMU avec OVMF + data disk
# Empty USB hub is an enumeration fixture; keyboard/mouse stay on PS/2.
# USB HID input is not implemented yet.
run: build
	@cp $(OVMF_DIR)/OVMF_VARS.fd $(BUILD_DIR)/ovmf_vars.fd
	@cp $(DISK_IMG) $(NVME_IMG)
	@echo "=== Launching QEMU + OVMF ==="
	$(QEMU) \
	  -drive if=pflash,format=raw,unit=0,file=$(OVMF_DIR)/OVMF_CODE.fd,readonly=on \
	  -drive if=pflash,format=raw,unit=1,file=$(BUILD_DIR)/ovmf_vars.fd \
	  -drive file=fat:rw:$(EFI_ROOT),format=raw,media=disk \
	  -drive file=$(DISK_IMG),format=raw,if=ide,index=1 \
	  -device qemu-xhci,id=xhci \
	  -device usb-hub,bus=xhci.0 \
	  -device ich9-ahci,id=ahci \
	  -drive file=$(NVME_IMG),if=none,id=nvm0,format=raw \
	  -device nvme,serial=deadbeef,drive=nvm0 \
	  -netdev user,id=net0 \
	  -device e1000,netdev=net0 \
	  -device intel-hda \
	  -device hda-duplex \
	  -serial stdio

# debug : build + QEMU freeze au boot (gdbstub, port 1234)
debug: build
	@cp $(OVMF_DIR)/OVMF_VARS.fd $(BUILD_DIR)/ovmf_vars.fd
	@cp $(DISK_IMG) $(NVME_IMG)
	@echo "=== Launching QEMU (debug mode, waiting for GDB on port 1234) ==="
	$(QEMU) \
	  -drive if=pflash,format=raw,unit=0,file=$(OVMF_DIR)/OVMF_CODE.fd,readonly=on \
	  -drive if=pflash,format=raw,unit=1,file=$(BUILD_DIR)/ovmf_vars.fd \
	  -drive file=fat:rw:$(EFI_ROOT),format=raw,media=disk \
	  -drive file=$(DISK_IMG),format=raw,if=ide,index=1 \
	  -device qemu-xhci,id=xhci \
	  -device usb-hub,bus=xhci.0 \
	  -device ich9-ahci,id=ahci \
	  -drive file=$(NVME_IMG),if=none,id=nvm0,format=raw \
	  -device nvme,serial=deadbeef,drive=nvm0 \
	  -netdev user,id=net0 \
	  -device e1000,netdev=net0 \
	  -device intel-hda \
	  -device hda-duplex \
	  -serial stdio \
	  -s -S

# clean : tout nettoyer
clean:
	$(MAKE) -C kernel clean
	$(MAKE) -C boot/efi clean
	@rm -rf $(BUILD_DIR)
	@echo "=== Clean: build/ removed ==="

$(BUILD_DIR)/userprogs/%.elf: $(USERPROG_DIR)/%.c $(USERPROG_DIR)/api.h $(USERPROG_DIR)/userprog.ld include/graphics_abi.h include/input_abi.h include/surface_abi.h include/route_abi.h $(USERPROG_DIR)/scene.h $(USERPROG_DIR)/client.h $(USERPROG_DIR)/desktop.c
	@mkdir -p $(BUILD_DIR)/userprogs
	$(CC) --target=x86_64-unknown-none -ffreestanding -nostdlib -O2 -Wall -Wextra -Werror -mno-red-zone -mno-sse -mno-sse2 -fno-stack-protector -fno-pic -c $< -o $(BUILD_DIR)/userprogs/$*.o
	$(LD) -T $(USERPROG_DIR)/userprog.ld -nostdlib --oformat elf64-x86-64 -o $@ $(BUILD_DIR)/userprogs/$*.o
