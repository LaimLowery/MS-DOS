# Ra OS — Sistema Operativo de 64 bits (AArch64) para Raspberry Pi 3 Model B+

*[Read in English](README.md)*

**Ra OS** es un sistema operativo desde cero de **64 bits (AArch64)**, multinúcleo y con entorno de escritorio gráfico diseñado para hardware real **Raspberry Pi 3 Model B+** (**SoC BCM2837B0**, 4 núcleos ARM Cortex-A53, 1 GB de RAM, base de periféricos `0x3F000000`).

Conceptualmente, Ra OS evoluciona los pilares arquitectónicos de **MS-DOS 4.0** (conservado intacto en `../v4.0/` como referencia histórica bajo la licencia MIT original de Microsoft) hacia un sistema operativo moderno de 64 bits con memoria virtual (MMU), soporte SMP, almacenamiento microSD en FAT32, una capa de llamadas al sistema inspirada en `INT 21h` y un escritorio ligero estilo XFCE con terminal ANSI moderna nativa inspirada en Konsole / xfce4-terminal.

> **Aviso de licencia**: Todo el código nuevo dentro de `ra-os/` está licenciado bajo **GNU GPL-2.0** (ver [`ra-os/LICENSE`](LICENSE)). El código histórico de Microsoft en `../v1.25/`, `../v2.0/` y `../v4.0/` permanece intacto bajo su licencia MIT original.

---

## Arquitectura del proyecto

```text
ra-os/
├── LICENSE                 # Licencia GNU GPL-2.0 para Ra OS
├── Makefile                # Makefile clásico portable (genera kernel8.img)
├── README.md               # Documentación en inglés
├── README.es.md            # Documentación en español
├── boot/
│   ├── boot.S              # Arranque AArch64 en 0x80000, EL2->EL1, BSS y entrada SMP
│   ├── vectors.S           # Tabla de vectores de excepción EL1 (VBAR_EL1)
│   └── linker.ld           # Script de enlazado (carga en 0x80000 y 4 pilas de 64 KiB)
├── kernel/
│   ├── main.c              # Arranque principal del núcleo y shell interactiva
│   ├── exceptions.c        # Manejador de diagnóstico de excepciones EL1 (ESR/ELR/FAR)
│   ├── smp.c               # Activación de los 4 núcleos Cortex-A53 y spinlocks atómicos
│   ├── mmu.c               # MMU de 64 bits (gránulo 4 KiB, tablas L1/L2 y cachés)
│   ├── mm.c                # Asignador de páginas físicas de 4 KiB y heap de 4 MiB
│   ├── syscall.c           # Capa de llamadas al sistema inspirada en INT 21h (MS-DOS 4.0)
│   └── string.c            # Utilidades freestanding de memoria, cadenas y k_snprintf
├── drivers/
│   ├── uart.c              # Consola serie PL011 UART0 y temporizador de 1 MHz BCM2837
│   ├── mailbox.c           # VideoCore IV Property Mailbox con coherencia de caché
│   ├── fb.c                # Driver de Framebuffer HDMI 32 bpp (1024x768 por defecto)
│   ├── emmc.c              # Driver EMMC/SDHCI para lectura de bloques en microSD
│   ├── fat32.c             # Lector inicial de FAT32 (MBR, BPB, directorio raíz y archivos)
│   └── usb.c               # Encendido y sonda del controlador USB DWC2 + colas HID
├── gui/
│   ├── font8x16.c          # Fuente bitmap monoespaciada 8x16 embebida (sin librerías)
│   ├── terminal.c          # Terminal nativa ANSI/VT100 (matriz de celdas + scrollback)
│   └── desktop.c           # Escritorio ligero estilo XFCE (panel superior, ventana y cursor)
├── include/ra/             # Archivos de cabecera organizados por subsistema
└── docs/
    └── ARCHITECTURE.md     # Mapa de memoria, tablas MMU, flujo SMP y tabla INT 21h
```

Para detalles técnicos profundos, consulta [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md).

---

## Compilación de `kernel8.img`

Ra OS está escrito íntegramente en **C11** + **ensamblador AArch64**, sin dependencias de librerías externas cerradas ni de Qt/GTK/X11. El `Makefile` usa por defecto `CROSS_COMPILE=aarch64-none-elf-`.

### 1. Debian 13 (Trixie) / Ubuntu

**Opción A — Arm GNU Toolchain oficial (`aarch64-none-elf-gcc`, recomendado):**
1. Descarga el paquete `aarch64-none-elf` desde Arm Developer (`arm-gnu-toolchain-*-x86_64-aarch64-none-elf.tar.xz`).
2. Descomprímelo y añade su carpeta `bin/` al `PATH`.
3. Compila:
   ```bash
   sudo apt-get update && sudo apt-get install -y make qemu-system-arm
   cd ra-os
   make
   ```

**Opción B — Compilador cruzado de repositorios Debian/Ubuntu (`gcc-aarch64-linux-gnu`):**
```bash
sudo apt-get update && sudo apt-get install -y make gcc-aarch64-linux-gnu binutils-aarch64-linux-gnu qemu-system-arm
cd ra-os
make CROSS_COMPILE=aarch64-linux-gnu-
```

### 2. Windows 10

1. Instala **Arm GNU Toolchain** para Windows (`arm-gnu-toolchain-*-mingw-w64-i686-aarch64-none-elf.exe`) marcando la opción **"Add path to environment variable"**.
2. Instala **MSYS2** (o GNU `make` vía `winget install GnuWin32.Make` o `pacman -S make` en MSYS2).
3. Abre una terminal dentro de `ra-os/` y ejecuta:
   ```bash
   make
   ```
   Se generará el archivo `ra-os/kernel8.img`.

### 3. macOS (Apple Silicon e Intel)

1. Instala la toolchain bare-metal AArch64 y QEMU con Homebrew:
   ```bash
   brew install --cask gcc-arm-embedded
   # O mediante fórmula de Homebrew:
   brew install aarch64-elf-gcc qemu
   ```
2. Compila dentro de `ra-os/`:
   ```bash
   cd ra-os
   make
   # Si usas la fórmula aarch64-elf-gcc de Homebrew:
   make CROSS_COMPILE=aarch64-elf-
   ```

---

## Prueba virtual en QEMU

Puedes probar `kernel8.img` inmediatamente usando la emulación de Raspberry Pi 3B de QEMU:

```bash
cd ra-os
qemu-system-aarch64 -M raspi3b -kernel kernel8.img -serial stdio
```

Si además quieres probar el **driver EMMC + FAT32** y los comandos `ls` / `cat` en QEMU, adjunta una imagen de disco FAT32:

```bash
qemu-system-aarch64 -M raspi3b -kernel kernel8.img -serial stdio -sd mi_disco_fat32.img
```

Escribe `help`, `ver`, `smp`, `mem`, `dos`, `ansi`, `ls` o `cat <archivo>` en la consola para interactuar en vivo con la terminal de Ra OS.

---

## Preparación de la microSD para Hardware Real (Raspberry Pi 3 Model B+)

1. **Formatea una tarjeta microSD en FAT32** (tabla de particiones MBR, una partición primaria FAT32).
2. **Descarga el firmware oficial de Raspberry Pi** desde el repositorio [raspberrypi/firmware](https://github.com/raspberrypi/firmware/tree/master/boot) y copia estos tres archivos en la raíz de la microSD:
   - `bootcode.bin`
   - `start.elf`
   - `fixup.dat`
3. **Copia `ra-os/kernel8.img`** en la raíz de la partición FAT32.
4. **Crea el archivo `config.txt`** en la raíz de la microSD con el siguiente contenido:
   ```ini
   # Arrancar en modo AArch64 de 64 bits (carga kernel8.img en 0x80000)
   arm_64bit=1

   # Opcional: habilitar PL011 UART0 en GPIO 14/15 para depuración serie
   enable_uart=1
   dtoverlay=disable-bt

   # Garantizar la inicialización del framebuffer HDMI
   hdmi_force_hotplug=1
   gpu_mem=64
   ```
5. Inserta la microSD en tu **Raspberry Pi 3 Model B+**, conecta un monitor **HDMI** y enciéndela. Verás el escritorio gráfico **Ra OS** estilo XFCE con barra de tareas superior, cursor y terminal ANSI integrada.

---

## Hoja de ruta (Roadmap)

- **Fase 1 (MVP actual)**:
  - Arranque AArch64 EL2→EL1 en `0x80000`, vectores de excepción, activación de los 4 núcleos SMP, MMU de 64 bits + cachés, asignador de páginas físicas + heap del núcleo, capa de syscalls inspirada en `INT 21h`, PL011 UART0, framebuffer HDMI de 32 bpp, EMMC/SDHCI + lectura FAT32, sonda del controlador USB DWC2 + colas HID, fuente bitmap 8x16 embebida, terminal ANSI/VT100 con historial (*scrollback*) y escritorio ligero estilo XFCE.
- **Fase 2 (Entrada USB en vivo y multitarea real)**:
  - Planificador completo de canales DMA del controlador USB DWC2, enumeración del hub integrado LAN7515 y soporte en vivo de teclado y ratón USB HID.
  - Interrupciones del temporizador genérico ARM (`CNTP_CTL_EL0`) y planificador multitarea SMP preventivo sobre los 4 núcleos Cortex-A53.
  - Soporte de escritura FAT32 (`mkdir`, crear, escribir, eliminar) y capa VFS unificada.
- **Fase 3 (Espacio de usuario EL0 y compatibilidad DOS)**:
  - Procesos en espacio de usuario EL0 con espacios de direcciones aislados (`TTBR0_EL1`), entrada de syscalls mediante `SVC #0x21`, cargador ELF64 y capa de compatibilidad de programas DOS.
  - Gestor de ventanas múltiple (arrastre, foco, gestor de archivos y editor de texto).
