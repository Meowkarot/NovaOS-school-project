# Nova OS

Nova OS is a small, 64-bit operating system project for a school demonstration. It starts with a custom Nova splash screen, then shows a colorful command prompt with keyboard commands. The kernel is written in C and starts through the Limine bootloader.

See [PROJECT_DOCUMENTATION.md](PROJECT_DOCUMENTATION.md) for a simple explanation of how the project works, what tools and languages it uses, and which references it follows.

## Run it now

`NovaOS.iso` is included for quick demos. Rebuild it from the latest source to try the custom splash screen and text editor described below.

### VirtualBox

1. Open VirtualBox and choose **New**.
2. Name it **Nova OS**, select **Linux** and **Other Linux (64-bit)**.
3. Give it 128 MB of memory. Attach `NovaOS.iso` as the optical disk.
4. Open **Settings → System → Motherboard**, turn on **Enable EFI**, and put **Optical** first in the boot order.
5. Start the virtual machine. When the prompt appears, type `help` and press Enter.

The project uses the PS/2-compatible keyboard emulation provided by VirtualBox. Secure Boot should be off.

### USB stick

Use Rufus to write `NovaOS.iso` to an empty USB stick. Choose **GPT** and **UEFI (non-CSM)**. If Rufus asks whether to use ISO mode or DD mode, choose **ISO mode**. Then boot the computer from the USB stick using its one-time boot menu. UEFI mode must be enabled and Secure Boot turned off.

Writing an image erases the selected USB stick, so double-check the drive name before starting. A USB keyboard works only when the computer firmware exposes it as a PS/2-compatible keyboard; the VirtualBox instructions above are the most reliable demo setup.

## Build from source on Windows

Rebuild the image from source when you want to include the latest changes.

1. Install Python 3.10 or newer.
2. Open PowerShell in this folder.
3. Run:

   ```powershell
   .\build.ps1
   ```

The script downloads the pinned Clang/LLD toolchain and PyCdlib into the local `tools` folder, builds the kernel, and writes a new `NovaOS.iso`. No system-wide compiler installation is needed. Internet access is needed the first time.

## Commands

| Command | What it does |
| --- | --- |
| `HELP` | Lists commands |
| `ABOUT` | Explains the project and boot process |
| `ECHO HELLO` | Prints a message |
| `EDIT [NAME]` | Opens Text Studio. With no name, it opens `NOTE.TXT`. Press **Ctrl+S** to save. |
| `FILES` | Lists notes saved during this boot |
| `TYPE NAME` | Prints a saved note |
| `SNEK` | Starts a simple Snake game; use the arrow keys or WASD to move |
| `COLOR BLUE` | Changes the prompt text color; also accepts `GREEN`, `ORANGE`, and `WHITE` |
| `DISPLAY` | Shows the display server state and framebuffer size |
| `PCI` | Lists detected PCI devices with vendor, device, and class IDs |
| `CLEAR` | Clears the prompt area |
| `REBOOT` | Restarts the computer or virtual machine |
| `HALT` | Stops the kernel; close the virtual machine to exit |

The kernel display server keeps a software backbuffer and presents changed screen regions to Limine’s framebuffer. The shell, editor, and SNEK game share one full-screen display client because Nova OS does not have multitasking or inter-process communication yet. The `PCI` command scans conventional PCI configuration space and displays device IDs; it does not initialize devices or provide drivers. The kernel reads Set 1 scancodes from the PS/2 keyboard controller. Text Studio keeps up to eight named notes in RAM while Nova OS is running; notes reset on reboot because the kernel does not have a disk filesystem yet. Networking and multitasking are also not implemented.

In SNEK, eat the `@` apples to grow and earn points. The game ends if the snake hits a wall or itself. Press `R` to restart or `Q` to return to the terminal.

## Project files

- `src/kernel.c` — boot splash, shell, keyboard input, Text Studio, commands, and Snake game
- `src/display_server.c` and `include/display_server.h` — buffered framebuffer output and dirty-region presentation
- `src/pci.c` and `include/pci.h` — conventional PCI device inventory for future driver work
- `src/linker.ld` — places the kernel where Limine expects it
- `include/limine.h` — Limine boot protocol definitions
- `include/std*.h` — small freestanding C headers used by the kernel
- `include/font8x8_basic.h` — public-domain 8×8 font data
- `limine.conf` — boot menu configuration
- `build.ps1` — Windows build script
- `make_iso.py` — creates the UEFI ISO
- `third_party/` — the Limine UEFI boot files and their license notices

## References and credits

- The C kernel layout and Limine request setup follow the structure of the [official Limine C template](https://github.com/Limine-Bootloader/limine-c-template).
- The boot protocol definitions come from the [Limine protocol repository](https://github.com/Limine-Bootloader/limine-protocol).
- The bootloader files come from the [Limine v12.11.3 binary release](https://github.com/Limine-Bootloader/Limine/releases/tag/v12.11.3). Its license and third-party notices are in `third_party/`.
- The bitmap font is from [font8x8](https://github.com/dhepper/font8x8) and is public domain.
