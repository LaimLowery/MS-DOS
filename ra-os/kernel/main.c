/*
 * Ra OS — Kernel Main Entry Point & Interactive Shell
 * Target: Raspberry Pi 3 Model B+ (BCM2837B0, 4x ARM Cortex-A53, 64-bit)
 * License: GPL-2.0 (see ra-os/LICENSE)
 *
 * Conceptual lineage:
 *   Ra OS evolves the clean architectural foundations of MS-DOS 4.0 (preserved
 *   intact in ../v4.0/) into a 64-bit AArch64, multi-core, graphical operating
 *   system designed for real Raspberry Pi 3 Model B+ hardware.
 */

#include "ra/bcm2837.h"
#include "ra/desktop.h"
#include "ra/fat32.h"
#include "ra/fb.h"
#include "ra/mailbox.h"
#include "ra/mm.h"
#include "ra/mmu.h"
#include "ra/sd.h"
#include "ra/smp.h"
#include "ra/string.h"
#include "ra/syscall.h"
#include "ra/terminal.h"
#include "ra/types.h"
#include "ra/uart.h"
#include "ra/usb.h"

#define RA_VERSION_STR "0.1.0-mvp"
#define CMD_BUF_SIZE   128

static bool g_gui_active = false;

/* Dual-sink output: prints to both the GUI terminal (if active) and UART0 */
static void console_putc(char c)
{
    if (c == '\n') {
        uart_putc('\r');
    }
    uart_putc(c);
    if (g_gui_active) {
        term_putc(c);
    }
}

static void console_puts(const char *s)
{
    while (*s) {
        console_putc(*s++);
    }
}

static void console_printf(const char *fmt, ...)
{
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    k_vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    console_puts(buf);
}

static void console_flush(void)
{
    if (g_gui_active) {
        desktop_refresh_terminal();
    }
}

static void run_dos_syscall_demo(void)
{
    ra_dos_regs_t r;

    /* 1. INT 21h AH=30h: Get DOS / Ra OS Version */
    memset(&r, 0, sizeof(r));
    r.ah = DOS_FN_GET_VERSION;
    ra_dos_syscall(&r);
    uint32_t major = r.ret_ax & 0xFFU;
    uint32_t minor = (r.ret_ax >> 8) & 0xFFU;
    console_printf("  \x1b[1;36mINT 21h AH=30h\x1b[0m -> DOS Lineage v%u.%02u (Sig=0x%04X 'RA')\n",
                   major, minor, r.ret_bx);

    /* 2. INT 21h AH=09h: Print '$'-terminated string */
    memset(&r, 0, sizeof(r));
    r.ah = DOS_FN_WRITE_STRING;
    r.ptr = (void *)"  \x1b[1;32mINT 21h AH=09h\x1b[0m -> Hello from Ra OS 64-bit DOS layer!\n$";
    ra_dos_syscall(&r);

    /* 3. INT 21h AH=48h / AH=49h: Allocate & Free memory paragraphs */
    memset(&r, 0, sizeof(r));
    r.ah = DOS_FN_ALLOC_MEM;
    r.bx = 16; /* 16 paragraphs = 256 bytes */
    ra_dos_syscall(&r);
    if (r.carry_flag == 0 && r.ptr != NULL) {
        console_printf("  \x1b[1;33mINT 21h AH=48h\x1b[0m -> Allocated 256 B at %p\n", r.ptr);
        void *blk = r.ptr;
        memset(&r, 0, sizeof(r));
        r.ah = DOS_FN_FREE_MEM;
        r.ptr = blk;
        ra_dos_syscall(&r);
        console_printf("  \x1b[1;33mINT 21h AH=49h\x1b[0m -> Freed block (CF=%u)\n", r.carry_flag);
    } else {
        console_puts("  INT 21h AH=48h -> Allocation failed\n");
    }
}

static void cmd_ls(void)
{
    if (!fat32_is_mounted()) {
        console_puts("  \x1b[33mNo FAT32 microSD volume mounted.\x1b[0m\n");
        console_puts("  (Boot with a FAT32 microSD or pass `-sd disk.img` to QEMU.)\n");
        return;
    }

    const fat32_volume_t *vol = fat32_get_volume();
    console_printf("  Volume: \x1b[1;36m%s\x1b[0m (LBA %u, %u sec/cluster)\n",
                   vol->volume_label, vol->part_lba, vol->sectors_per_cluster);

    fat32_dirent_t entries[32];
    int32_t n = fat32_list_root(entries, RA_ARRAY_LEN(entries));
    if (n <= 0) {
        console_puts("  (Root directory is empty.)\n");
        return;
    }

    for (int32_t i = 0; i < n; i++) {
        if (entries[i].is_dir) {
            console_printf("  \x1b[1;34m<DIR>\x1b[0m      %s\n", entries[i].name);
        } else {
            console_printf("  %9u  %s\n", entries[i].size, entries[i].name);
        }
    }
}

static void cmd_cat(const char *filename)
{
    if (!filename || *filename == '\0') {
        console_puts("  Usage: cat <FILENAME.EXT>\n");
        return;
    }
    if (!fat32_is_mounted()) {
        console_puts("  \x1b[33mNo FAT32 microSD volume mounted.\x1b[0m\n");
        return;
    }

    /* Demonstrate reading through our INT 21h file-handle syscall layer! */
    ra_dos_regs_t r;
    memset(&r, 0, sizeof(r));
    r.ah  = DOS_FN_OPEN_FILE;
    r.ptr = (void *)filename;
    ra_dos_syscall(&r);
    if (r.carry_flag != 0) {
        console_printf("  \x1b[31mFile not found:\x1b[0m %s\n", filename);
        return;
    }
    uint32_t handle = r.ret_ax;

    char buf[257];
    uint32_t total = 0;
    while (total < 4096) {
        memset(&r, 0, sizeof(r));
        r.ah  = DOS_FN_READ_FILE;
        r.bx  = handle;
        r.cx  = 256;
        r.ptr = buf;
        ra_dos_syscall(&r);
        if (r.carry_flag != 0 || r.ret_ax == 0) {
            break;
        }
        buf[r.ret_ax] = '\0';
        console_puts(buf);
        total += r.ret_ax;
    }
    console_putc('\n');

    memset(&r, 0, sizeof(r));
    r.ah = DOS_FN_CLOSE_FILE;
    r.bx = handle;
    ra_dos_syscall(&r);
}

static void cmd_ansi_demo(void)
{
    console_puts("  ANSI/VT100 16-Color Palette:\n  ");
    for (int i = 30; i <= 37; i++) {
        console_printf("\x1b[%dm[%d]\x1b[0m ", i, i);
    }
    console_puts("\n  ");
    for (int i = 90; i <= 97; i++) {
        console_printf("\x1b[%dm[%d]\x1b[0m ", i, i);
    }
    console_puts("\n");
}

static void execute_command(const char *line)
{
    while (*line == ' ') {
        line++;
    }
    if (*line == '\0') {
        return;
    }

    if (ra_strcasecmp(line, "help") == 0) {
        console_puts("  \x1b[1;36mRa OS Built-in Commands:\x1b[0m\n");
        console_puts("    help          Show this help summary\n");
        console_puts("    ver           Show Ra OS version & MS-DOS 4.0 lineage\n");
        console_puts("    smp           Show 4-core Cortex-A53 SMP & MMU status\n");
        console_puts("    mem           Show physical pages & kernel heap stats\n");
        console_puts("    ls | dir      List root directory of FAT32 microSD\n");
        console_puts("    cat <file>    Read a FAT32 file via INT 21h syscalls\n");
        console_puts("    usb           Show BCM2837 DWC2 USB controller status\n");
        console_puts("    dos           Run INT 21h syscall layer self-test\n");
        console_puts("    ansi          Display ANSI/VT100 color demo\n");
        console_puts("    scrollup/dn   Test terminal scrollback buffer\n");
        console_puts("    clear | cls   Clear terminal screen\n");
    } else if (ra_strcasecmp(line, "ver") == 0) {
        console_printf("  \x1b[1;33mRa OS %s\x1b[0m (AArch64 EL%u, BCM2837B0 / Raspberry Pi 3B+)\n",
                       RA_VERSION_STR, ra_current_el());
        console_puts("  License: GPL-2.0 | Conceptual lineage: MS-DOS 4.0 (MIT ref in ../v4.0/)\n");
    } else if (ra_strcasecmp(line, "smp") == 0) {
        console_printf("  Cores online : %u / %u (mask 0x%x)\n",
                       smp_online_count(), RA_MAX_CORES, smp_online_mask());
        console_printf("  MMU active   : %u / %u cores (SCTLR_EL1.M=%u)\n",
                       smp_mmu_count(), RA_MAX_CORES, mmu_is_enabled() ? 1U : 0U);
    } else if (ra_strcasecmp(line, "mem") == 0) {
        mm_stats_t st;
        mm_get_stats(&st);
        console_printf("  PMM pages    : %lu total (%lu MiB), %lu used, %lu free\n",
                       st.total_pages, (st.total_pages * 4UL) / 1024UL,
                       st.used_pages, st.free_pages);
        console_printf("  Kernel heap  : %lu KiB total, %lu B used, %lu KiB free\n",
                       st.heap_total_bytes / 1024UL, st.heap_used_bytes,
                       st.heap_free_bytes / 1024UL);
    } else if (ra_strcasecmp(line, "ls") == 0 || ra_strcasecmp(line, "dir") == 0) {
        cmd_ls();
    } else if (strncmp(line, "cat ", 4) == 0 || strncmp(line, "type ", 5) == 0) {
        const char *arg = (line[0] == 'c' || line[0] == 'C') ? (line + 4) : (line + 5);
        while (*arg == ' ') {
            arg++;
        }
        cmd_cat(arg);
    } else if (ra_strcasecmp(line, "usb") == 0) {
        const usb_info_t *u = usb_get_info();
        console_printf("  DWC2 Power   : %s | Core detected: %s\n",
                       u->powered_on ? "ON" : "OFF",
                       u->controller_detected ? "YES" : "NO");
        console_printf("  GSNPSID      : 0x%08x | Host channels: %u | Root port: %s\n",
                       u->snps_id, u->host_channels,
                       u->port_connected ? "CONNECTED" : "IDLE");
        console_puts("  HID stack    : Event queues active (Phase 2: hub & HID reports)\n");
    } else if (ra_strcasecmp(line, "dos") == 0) {
        run_dos_syscall_demo();
    } else if (ra_strcasecmp(line, "ansi") == 0) {
        cmd_ansi_demo();
    } else if (ra_strcasecmp(line, "scrollup") == 0) {
        term_scroll_up(5);
        desktop_refresh_terminal();
        return;
    } else if (ra_strcasecmp(line, "scrolldn") == 0) {
        term_scroll_down(5);
        desktop_refresh_terminal();
        return;
    } else if (ra_strcasecmp(line, "clear") == 0 || ra_strcasecmp(line, "cls") == 0) {
        term_clear();
        desktop_refresh_terminal();
        return;
    } else {
        console_printf("  \x1b[31mUnknown command:\x1b[0m '%s' (type 'help')\n", line);
    }
}

static void print_prompt(void)
{
    console_puts("\x1b[1;32mra@rpi3b\x1b[0m:\x1b[1;34mC:\\\x1b[0m> ");
    console_flush();
}

void kernel_main(void)
{
    /* 1. Initialize PL011 UART0 for immediate serial diagnostics */
    uart_init();
    uart_puts("\n============================================================\n");
    uart_printf(" Ra OS %s — Raspberry Pi 3 Model B+ (BCM2837B0, AArch64)\n", RA_VERSION_STR);
    uart_printf(" Booted on CPU%u in EL%u (load address 0x80000)\n",
                ra_cpu_id(), ra_current_el());
    uart_puts("============================================================\n");

    /* 2. Wake secondary Cortex-A53 cores (1, 2, 3) before turning MMU on */
    uint32_t online = smp_init();
    uart_printf("[SMP] %u / %u Cortex-A53 cores online (mask=0x%x)\n",
                online, RA_MAX_CORES, smp_online_mask());

    /* 3. Build 64-bit AArch64 MMU page tables and enable MMU on all cores */
    mmu_init();
    uint32_t mmu_cores = smp_enable_secondary_mmu();
    uart_printf("[MMU] 64-bit identity paging enabled on %u / %u cores\n",
                mmu_cores, RA_MAX_CORES);

    /* 4. Initialize physical page frame allocator & kernel heap */
    mm_init();
    mm_stats_t mem_st;
    mm_get_stats(&mem_st);
    uart_printf("[MM ] Managed %lu pages (%lu MiB), heap %lu KiB ready\n",
                mem_st.total_pages, (mem_st.total_pages * 4UL) / 1024UL,
                mem_st.heap_total_bytes / 1024UL);

    /* 5. Initialize MS-DOS INT 21h-inspired syscall abstraction layer */
    syscall_init();

    /* 6. Initialize HDMI Framebuffer via VideoCore IV Mailbox */
    uint32_t board_rev = mailbox_get_board_revision();
    bool fb_ok = fb_init(RA_FB_DEFAULT_WIDTH, RA_FB_DEFAULT_HEIGHT);
    if (fb_ok) {
        const ra_fb_info_t *fb = fb_get_info();
        uart_printf("[FB ] HDMI %ux%u @ 32bpp ready (phys=%p, pitch=%u, rev=0x%x)\n",
                    fb->width, fb->height, (void *)fb->pixels,
                    fb->pitch_bytes, board_rev);
    } else {
        uart_puts("[FB ] Framebuffer unavailable (continuing on UART console)\n");
    }

    /* 7. Probe microSD via BCM2837 EMMC & mount initial FAT32 volume */
    int sd_rc = sd_init();
    int fat_rc = (sd_rc == RA_OK) ? fat32_mount() : RA_ERR_IO;
    if (sd_rc == RA_OK && fat_rc == RA_OK) {
        uart_printf("[SD ] EMMC %s card ready | FAT32 volume '%s' mounted\n",
                    sd_get_info()->is_sdhc ? "SDHC" : "SDSC",
                    fat32_get_volume()->volume_label);
    } else if (sd_rc == RA_OK) {
        uart_puts("[SD ] EMMC card detected (no FAT32 partition found)\n");
    } else {
        uart_puts("[SD ] No microSD card detected (non-fatal)\n");
    }

    /* 8. Power on & probe Synopsys DWC2 USB host controller */
    int usb_rc = usb_init();
    const usb_info_t *uinfo = usb_get_info();
    uart_printf("[USB] DWC2 %s (GSNPSID=0x%08x, channels=%u, port=%s)\n",
                (usb_rc == RA_OK) ? "detected" : "not detected",
                uinfo->snps_id, uinfo->host_channels,
                uinfo->port_connected ? "connected" : "idle");

    /* 9. Launch lightweight XFCE-style desktop + integrated Ra Terminal */
    if (fb_ok && desktop_init()) {
        g_gui_active = true;
        uart_puts("[GUI] Ra Desktop + embedded ANSI Terminal rendered on HDMI\n");
    }

    /* Route DOS INT 21h console output to both Terminal and UART */
    syscall_set_console_sink(console_putc);

    /* Display welcome banner and hardware status inside Ra Terminal */
    console_puts("\x1b[1;33m  ____           ___  ____  \x1b[0m\n");
    console_puts("\x1b[1;33m |  _ \\ __ _    / _ \\/ ___| \x1b[0m  \x1b[1;37mRa OS " RA_VERSION_STR " (64-bit AArch64)\x1b[0m\n");
    console_puts("\x1b[1;33m | |_) / _` |  | | | \\___ \\ \x1b[0m  Raspberry Pi 3 Model B+ (BCM2837B0)\n");
    console_puts("\x1b[1;33m |  _ < (_| |  | |_| |___) |\x1b[0m  GPL-2.0 | Inspired by MS-DOS 4.0\n");
    console_puts("\x1b[1;33m |_| \\_\\__,_|   \\___/|____/ \x1b[0m\n\n");

    console_printf(" \x1b[1;32m[OK]\x1b[0m CPU/SMP : %u/4 Cortex-A53 cores online in EL%u (MMU active on %u/4)\n",
                   online, ra_current_el(), mmu_cores);
    console_printf(" \x1b[1;32m[OK]\x1b[0m Memory  : %lu MiB managed pages | %lu KiB kernel heap\n",
                   (mem_st.total_pages * 4UL) / 1024UL, mem_st.heap_total_bytes / 1024UL);
    if (fb_ok) {
        const ra_fb_info_t *fb = fb_get_info();
        console_printf(" \x1b[1;32m[OK]\x1b[0m Display : HDMI %ux%u 32bpp Framebuffer (XFCE-style Desktop)\n",
                       fb->width, fb->height);
    }
    console_printf(" %s Storage : %s\n",
                   fat32_is_mounted() ? "\x1b[1;32m[OK]\x1b[0m" : "\x1b[1;33m[--]\x1b[0m",
                   fat32_is_mounted() ? fat32_get_volume()->volume_label : "No FAT32 microSD mounted");
    console_printf(" %s USB HCD : DWC2 GSNPSID=0x%08x (%u channels, Phase 2 HID ready)\n\n",
                   uinfo->controller_detected ? "\x1b[1;32m[OK]\x1b[0m" : "\x1b[1;33m[--]\x1b[0m",
                   uinfo->snps_id, uinfo->host_channels);

    console_puts(" \x1b[1;36mSelf-test of INT 21h-inspired Syscall Layer:\x1b[0m\n");
    run_dos_syscall_demo();
    console_puts("\n Type \x1b[1;37mhelp\x1b[0m for available commands.\n\n");
    print_prompt();

    /* 10. Interactive Desktop + Terminal main loop */
    char cmd_buf[CMD_BUF_SIZE];
    uint32_t cmd_len = 0;

    for (;;) {
        usb_poll();
        desktop_tick();

        /* Consume any USB HID mouse events */
        usb_mouse_event_t mev;
        while (usb_pop_mouse_event(&mev)) {
            desktop_move_cursor(mev.dx, mev.dy);
        }

        /* Accept characters from USB HID keyboard queue or UART0 console */
        char ch = 0;
        bool has_char = false;
        usb_key_event_t kev;
        if (usb_pop_key_event(&kev) && kev.pressed && kev.ascii != 0) {
            ch = kev.ascii;
            has_char = true;
        } else if (uart_try_getc(&ch)) {
            has_char = true;
        }

        if (!has_char) {
            continue;
        }

        if (ch == '\r' || ch == '\n') {
            console_putc('\n');
            cmd_buf[cmd_len] = '\0';
            execute_command(cmd_buf);
            cmd_len = 0;
            print_prompt();
        } else if (ch == '\b' || ch == 0x7F) {
            if (cmd_len > 0) {
                cmd_len--;
                console_puts("\b \b");
                console_flush();
            }
        } else if (ch >= 0x20 && ch <= 0x7E && cmd_len + 1 < CMD_BUF_SIZE) {
            cmd_buf[cmd_len++] = ch;
            console_putc(ch);
            console_flush();
        }
    }
}
