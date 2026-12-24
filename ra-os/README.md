# Ra OS — 64-bit AArch64 Operating System for Raspberry Pi 3 Model B+

*[Leer en Español](README.es.md)*

**Ra OS** is a clean-slate 64-bit (AArch64), multi-core, graphical operating system targeting real **Raspberry Pi 3 Model B+** hardware (**BCM2837B0**, quad-core ARM Cortex-A53, 1 GB RAM, MMIO base `0x3F000000`).

Conceptually, Ra OS evolves the clean architectural pillars of **MS-DOS 4.0** (preserved untouched in `../v4.0/` as historical reference under Microsoft's original MIT license) into a modern 64-bit operating system with virtual memory, SMP, FAT32 microSD storage, an `INT 21h`-inspired syscall layer, and a lightweight XFCE-style desktop with a native Konsole/xfce4-terminal-inspired ANSI terminal.

> **License Notice**: All code inside `ra-os/` is licensed under **GNU GPL-2.0** (see [`ra-os/LICENSE`](LICENSE)). The historical Microsoft MS-DOS source trees (`../v1.25/`, `../v2.0/`, `../v4.0/`) remain completely untouched under their original MIT license.

---

## Project Architecture

```text
ra-os/
├── LICENSE                 # GNU GPL-2.0 license for Ra OS
├── Makefile                # Portable GNU Makefile (generates kernel8.img)
├── README.md               # English documentation
├── README.es.md            # Spanish documentation
├── boot/
│   ├── boot.S              # AArch64 entry at 0x80000, EL2->EL1, BSS clear, SMP entry
│   ├── vectors.S           # AArch64 EL1 exception vector table (VBAR_EL1)
│   └── linker.ld           # Linker script (0x80000 load address, 4x 64 KiB core stacks)
├── kernel/
│   ├── main.c              # Kernel bootstrap, subsystem bring-up & interactive shell
│   ├── exceptions.c        # EL1 fault diagnostic handler (ESR/ELR/FAR)
│   ├── smp.c               # 4-core Cortex-A53 SMP bring-up & LDAXR/STLXR spinlocks
│   ├── mmu.c               # 64-bit MMU (4 KiB granule, L1/L2 identity paging + caches)
│   ├── mm.c                # 4 KiB physical page allocator (bitmap) & 4 MiB kernel heap
│   ├── syscall.c           # MS-DOS INT 21h-inspired 64-bit syscall dispatcher
│   └── string.c            # Freestanding memory, string, and k_snprintf utilities
├── drivers/
│   ├── uart.c              # PL011 UART0 serial console & 1 MHz BCM2837 System Timer
│   ├── mailbox.c           # VideoCore IV Property Mailbox (cache-coherent DMA)
│   ├── fb.c                # 32-bpp HDMI Framebuffer driver (1024x768 default)
│   ├── emmc.c              # BCM2837 EMMC/SDHCI microSD block reader (SDv2/SDHC)
│   ├── fat32.c             # Initial read-only FAT32 parser (MBR/BPB/root dir/file read)
│   └── usb.c               # DWC2 USB OTG power-on, register probe & HID event queues
├── gui/
│   ├── font8x16.c          # Embedded 8x16 monospace bitmap font (zero external deps)
│   ├── terminal.c          # Native ANSI/VT100 terminal (cell matrix + 256-line scrollback)
│   └── desktop.c           # Lightweight XFCE-style desktop (top panel, terminal window, cursor)
├── include/ra/             # Public kernel, driver, and GUI headers
└── docs/
    └── ARCHITECTURE.md     # Memory map, MMU layout, SMP flow & INT 21h syscall table
```

For deep technical details, see [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md).

---

## Building `kernel8.img`

Ra OS is written strictly in **C11** + **AArch64 Assembly** with zero third-party binary dependencies. The `Makefile` defaults to `CROSS_COMPILE=aarch64-none-elf-`.

### 1. Debian 13 (Trixie) / Ubuntu

**Option A — Official Arm GNU Toolchain (`aarch64-none-elf-gcc`, recommended):**
1. Download the `aarch64-none-elf` tarball from Arm Developer (`arm-gnu-toolchain-*-x86_64-aarch64-none-elf.tar.xz`).
2. Extract it and add its `bin/` directory to your `PATH`.
3. Build:
   ```bash
   sudo apt-get update && sudo apt-get install -y make qemu-system-arm
   cd ra-os
   make
   ```

**Option B — Debian/Ubuntu repository cross-compiler (`gcc-aarch64-linux-gnu`):**
```bash
sudo apt-get update && sudo apt-get install -y make gcc-aarch64-linux-gnu binutils-aarch64-linux-gnu qemu-system-arm
cd ra-os
make CROSS_COMPILE=aarch64-linux-gnu-
```

### 2. Windows 10

1. Install **Arm GNU Toolchain** for Windows (`arm-gnu-toolchain-*-mingw-w64-i686-aarch64-none-elf.exe`) and check **"Add path to environment variable"**.
2. Install **MSYS2** (or Git for Windows + GNU `make` via `winget install GnuWin32.Make` or MSYS2 `pacman -S make`).
3. Open a terminal in `ra-os/` and run:
   ```bash
   make
   ```
   This produces `ra-os/kernel8.img`.

### 3. macOS (Apple Silicon & Intel)

1. Install Homebrew if not already installed, then install the bare-metal AArch64 toolchain and QEMU:
   ```bash
   brew install --cask gcc-arm-embedded
   # Or via Homebrew tap / Formula:
   brew install aarch64-elf-gcc qemu
   ```
2. Build in `ra-os/`:
   ```bash
   cd ra-os
   make
   # If using Homebrew's aarch64-elf-gcc naming:
   make CROSS_COMPILE=aarch64-elf-
   ```

---

## Running in QEMU (Virtual Test)

Test `kernel8.img` directly with QEMU's Raspberry Pi 3B emulation:

```bash
cd ra-os
qemu-system-aarch64 -M raspi3b -kernel kernel8.img -serial stdio
```

To also test the **EMMC + FAT32 microSD driver** and `ls` / `cat` commands in QEMU, attach a FAT32 disk image:

```bash
qemu-system-aarch64 -M raspi3b -kernel kernel8.img -serial stdio -sd my_fat32.img
```

Type `help`, `ver`, `smp`, `mem`, `dos`, `ansi`, `ls`, or `cat <file>` in the serial console to interact with Ra Terminal live.

---

## Deploying to Real Hardware (Raspberry Pi 3 Model B+)

1. **Format a microSD card as FAT32** (MBR partition table, single primary FAT32 partition).
2. **Download the official Raspberry Pi firmware files** from the [raspberrypi/firmware](https://github.com/raspberrypi/firmware/tree/master/boot) repository and copy these three files to the root of the FAT32 partition:
   - `bootcode.bin`
   - `start.elf`
   - `fixup.dat`
3. **Copy `ra-os/kernel8.img`** to the root of the FAT32 partition.
4. **Create `config.txt`** in the root of the FAT32 partition with the following contents:
   ```ini
   # Boot in 64-bit AArch64 mode (loads kernel8.img at 0x80000)
   arm_64bit=1

   # Optional: enable PL011 UART0 on GPIO 14/15 for serial debugging
   enable_uart=1
   dtoverlay=disable-bt

   # Ensure HDMI framebuffer initializes cleanly even if monitor powers on late
   hdmi_force_hotplug=1
   gpu_mem=64
   ```
5. Insert the microSD card into your **Raspberry Pi 3 Model B+**, connect an **HDMI display**, and power on. You will see the **Ra OS** XFCE-style desktop with the top taskbar, mouse cursor, and integrated ANSI terminal.

---

## Roadmap

- **Phase 1 (Current MVP)**:
  - AArch64 EL2→EL1 boot at `0x80000`, exception vectors, 4-core SMP wake-up, 64-bit MMU + caches, physical page allocator + kernel heap, `INT 21h`-inspired syscall dispatcher, PL011 UART0, HDMI 32-bpp framebuffer, EMMC/SDHCI + read-only FAT32, DWC2 USB probe + HID queues, embedded 8x16 font, ANSI/VT100 terminal with scrollback, and lightweight XFCE-style desktop.
- **Phase 2 (Interactive Hardware & Multitasking)**:
  - Full Synopsys DWC2 USB host-channel DMA scheduling, LAN7515 hub enumeration, live USB HID keyboard & mouse drivers.
  - ARM Generic Timer IRQ (`CNTP_CTL_EL0`) + preemptive multi-core SMP scheduler across all 4 Cortex-A53 cores.
  - FAT32 write support (`mkdir`, `create`, `write`, `delete`) and VFS abstraction.
- **Phase 3 (User Space & DOS Compatibility)**:
  - EL0 user-mode processes with per-process address spaces (`TTBR0_EL1`), `SVC #0x21` syscall trap entry, ELF64 loader, and portable DOS API compatibility layer.
  - Multi-window desktop manager (dragging, focus switching, file manager, text editor).
