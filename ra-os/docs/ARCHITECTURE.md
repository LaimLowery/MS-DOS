# Ra OS — Technical Architecture Reference

**Target Hardware**: Raspberry Pi 3 Model B+ (SoC BCM2837B0, 4x ARM Cortex-A53 @ 64-bit AArch64, 1 GiB LPDDR2 SDRAM, Peripheral Base `0x3F000000`).

---

## 1. Physical Memory Map & MMU Page Table Layout

Ra OS configures the AArch64 Stage-1 MMU (`kernel/mmu.c`) with a **4 KiB translation granule** (`TG0 = 0b00`) and a **39-bit virtual address space** (`T0SZ = 25`, 512 GiB), starting page-table walks at **Level 1**:

| Physical / Virtual Range | Size | Descriptor | MAIR Attribute | Purpose |
| :--- | :---: | :---: | :--- | :--- |
| `0x00000000 – 0x0007FFFF` | 512 KiB | L2 2 MiB Block | Normal WB Cacheable (IS) | Firmware stub & SMP spin-table (`0xE0`/`0xE8`/`0xF0`) |
| `0x00080000 – __kernel_end` | ~1 MiB | L2 2 MiB Block | Normal WB Cacheable (IS) | Ra OS `kernel8.img` (`.text`, `.rodata`, `.data`, `.bss`, 4x 64 KiB stacks) |
| `__kernel_end – 0x1FFFFFFF` | ~510 MiB | L2 2 MiB Block | Normal WB Cacheable (IS) | Physical Page Frame Allocator (4 KiB bitmap) & 4 MiB Kernel Heap |
| `0x20000000 – 0x37FFFFFF` | 384 MiB | L2 2 MiB Block | Normal WB Cacheable (IS) | Reserved for Phase 2/3 user-space process memory |
| `0x38000000 – 0x3EFFFFFF` | 112 MiB | L2 2 MiB Block | Normal Non-Cacheable (`PXN`/`UXN`) | VideoCore GPU split & linear 32-bpp HDMI Framebuffer |
| `0x3F000000 – 0x3FFFFFFF` | 16 MiB | L2 2 MiB Block | Device-nGnRnE (`PXN`/`UXN`) | BCM2837B0 Peripherals (Timer, Mailbox, GPIO, UART0, EMMC, DWC2 USB) |
| `0x40000000 – 0x7FFFFFFF` | 1 GiB | L1 1 GiB Block | Device-nGnRnE (`PXN`/`UXN`) | ARM Local Peripherals (core interrupt controllers & local timers) |

### Why Non-Cacheable for `0x38000000 – 0x3EFFFFFF`?
VideoCore allocates the HDMI framebuffer near the top of RAM (`gpu_mem` split). Mapping that window as **Normal Non-Cacheable** prevents stale pixel artifacts on real HDMI displays while still allowing fast burst writes, whereas VideoCore Mailbox property buffers in main RAM use explicit `DC CIVAC` cache maintenance (`mmu_clean_invalidate_range`).

---

## 2. Multi-Core (SMP) Bring-Up Flow

1. **Firmware entry**: `start.elf` (`arm_64bit=1`) starts Core 0 at `0x80000` (`_start`) in EL2 and parks Cores 1–3 in a `WFE` loop watching `0xE0`, `0xE8`, and `0xF0`.
2. **Core 0 early boot (`boot/boot.S`)**: Drops EL3/EL2 → EL1, installs `VBAR_EL1` (`ra_exception_vectors`), loads `__stack_core0_top`, zeroes `.bss`, and calls `kernel_main()`.
3. **Secondary release (`kernel/smp.c`)**: Before enabling caches on Core 0, `smp_init()` writes `&_secondary_entry` into `0xE0`, `0xE8`, `0xF0`, executes `DSB SY` + `SEV`, and waits for per-core check-in slots (`core_online[1..3]`) — avoiding ARMv8 exclusive instructions (`LDAXR`/`STLXR`) before caches are active.
4. **Synchronized MMU activation**: Core 0 builds the shared L1/L2 page tables directly in RAM, turns on its MMU (`mmu_init()`), flushes `mmu_release_flag` with `DC CIVAC`, and signals secondary cores via `SEV`. Cores 1–3 then call `mmu_enable_current_core()` and park in low-power `WFE` ready for Phase 2 SMP scheduling.

---

## 3. MS-DOS 4.0 `INT 21h` → Ra OS 64-bit Syscall Mapping

Inspired by `../v4.0/src/DOS/DISPATCH.ASM`, `kernel/syscall.c` implements `ra_dos_syscall(ra_dos_regs_t *regs)`:

| `AH` | MS-DOS 4.0 Service | Ra OS Implementation |
| :---: | :--- | :--- |
| `0x02` | Character Output (`DL`) | Routes to Ra Terminal + UART0 console sink |
| `0x09` | `$`-Terminated String Output (`DS:DX`) | Prints string at 64-bit `regs->ptr` until `$` |
| `0x30` | Get DOS Version | Returns `AX = 0x0004` (v4.00 lineage) + `BX = 0x5241` (`"RA"`) |
| `0x3D` | Open File | Opens file on mounted FAT32 microSD volume (handles `3..15`) |
| `0x3E` | Close File | Releases file handle slot |
| `0x3F` | Read File | Reads bytes from FAT32 cluster chain via `fat32_read()` |
| `0x40` | Write File | Writes to STDOUT/STDERR (`BX = 1` or `2`) |
| `0x48` | Allocate Memory (`BX` paragraphs) | Allocates `BX * 16` bytes via 64-bit `kmalloc()` |
| `0x49` | Free Memory | Releases block via `kfree()` |
| `0x4C` | Terminate Process | Records exit status code (Phase 2 process manager hook) |

---

## 4. GUI & Terminal Design

- **Zero external UI toolkits**: No X11, Wayland, Qt, or GTK. Everything draws directly onto the 32-bpp HDMI framebuffer via `drivers/fb.c`.
- **Terminal (`gui/terminal.c`)**: Maintains a `term_cell_t[256][120]` ring buffer storing character, foreground RGB, background RGB, and attribute flags per cell, paired with a stateful ANSI/VT100 CSI parser (`m`, `J`, `K`, `H`, `f`, `A`, `B`, `C`, `D`).
- **Desktop (`gui/desktop.c`)**: Renders a gradient wallpaper, an XFCE-style top panel (`Ra OS` badge, active terminal tab, SMP core count, FAT32 mount indicator, live uptime clock), a framed terminal window with scrollbar, and a save-under bitmap mouse cursor.
