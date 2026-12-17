# Nova OS: Project Documentation

## What is Nova OS?

Nova OS is a small, 64-bit operating system made as a learning and school demonstration project. It starts in a virtual machine or on a compatible UEFI computer and shows its own text screen and command prompt. It is not a version of Windows or Linux. It is a small kernel that runs directly on the computer after a bootloader starts it.

The kernel displays a custom splash screen as it starts. Nova OS also includes Text Studio and a simple Snake game. Type `EDIT` or `SNEK` at the prompt to start them.

## How it was made

The project uses the basic layout of the official Limine C template as a starting reference. The kernel asks Limine for a framebuffer, which is a memory area representing the screen. After Limine loads the kernel, the kernel checks that the screen is available, draws the Nova OS interface, and begins reading keyboard input.

The kernel display server owns a software backbuffer for the Limine framebuffer. The shell, Text Studio, and Snake game draw through the server; it tracks the changed screen area and copies that region to the display when a frame is ready. The kernel turns small bitmap letters into screen pixels, reads keyboard scan codes, and checks which command was typed. A small command loop runs continuously so it can respond to the keyboard and update the Snake game. The display server currently serves one full-screen kernel client because Nova OS does not yet have processes or inter-process communication.

The `PCI` command reads conventional PCI configuration space and lists each detected device's bus, slot, function, vendor ID, device ID, and class. This is an inventory step for future drivers; it does not configure or start the devices.

The build script compiles the C kernel into a file the computer can load, then a Python helper puts that file together with the UEFI boot files and boot menu into `NovaOS.iso`. The ISO is the ready-to-run image used by VirtualBox or a USB writing program.

## Languages and tools

- **C** is the main language. It contains the kernel, terminal, keyboard handling, shell commands, and Snake game.
- **x86-64 assembly instructions inside C** are used for a few low-level operations, such as reading and writing hardware ports and stopping the processor when the system halts.
- **PowerShell** runs the Windows build steps in `build.ps1`.
- **Python** runs `make_iso.py`, which packages the boot files into a UEFI ISO using the PyCdlib library.
- **Clang and LLD** compile and link the kernel. The build script downloads a pinned version when they are not already installed.
- **Limine** is the bootloader. It starts the kernel and passes it information about the screen.
- **font8x8** supplies the small bitmap font used to draw terminal text.
- **VirtualBox** can run the ISO as a virtual computer, without replacing the computer's normal operating system.

## What it can do

At the command prompt, Nova OS accepts these commands:

| Command | What it does |
| --- | --- |
| `HELP` | Shows the command list. |
| `ABOUT` | Gives a short explanation of Nova OS. |
| `ECHO HELLO` | Prints the words after `ECHO`. |
| `EDIT [NAME]` | Opens the text editor. With no name, it opens `NOTE.TXT`. |
| `FILES` | Lists notes saved during this boot. |
| `TYPE NAME` | Prints a note saved during this boot. |
| `SNEK` | Starts the Snake game. |
| `COLOR BLUE` | Changes the prompt text color. `GREEN`, `ORANGE`, and `WHITE` also work. |
| `DISPLAY` | Shows the display server state and framebuffer size. |
| `PCI` | Lists detected PCI devices and their hardware IDs. |
| `CLEAR` | Clears the terminal area. |
| `REBOOT` | Attempts to restart the virtual or physical computer. |
| `HALT` | Stops the operating system. Close the virtual machine to exit. |

### Text Studio

Run `EDIT` to open `NOTE.TXT`, or use `EDIT NAME.TXT` to open a different note. Type normally, use **Enter** for new lines and **Backspace** to erase, then press **Ctrl+S** to save. **Ctrl+Q** closes the editor; **Esc** closes it too. If there are unsaved edits, the first close request shows a warning and a second one discards them. `FILES` lists saved notes and `TYPE NAME.TXT` displays one in the terminal. The editor stores up to eight notes in RAM, with up to 2,047 characters per note. Notes last only until reboot because the kernel has no disk filesystem.

### The SNEK game

The game uses a 30-column by 14-row grid. The snake moves one grid square at a time. Use the **arrow keys** or **W, A, S, D** to steer. Eat the `@` apple to grow and earn 10 points. Hitting a wall or the snake's own body ends the game. Press `R` to restart after a game over, or `Q` to return to the terminal.

The kernel stores the position of each part of the snake in two small arrays: one for horizontal positions and one for vertical positions. On each move, it adds a new head position and moves the other body positions along. A hardware timer helps the kernel decide when the next move should happen. The apple placement code picks an empty square so the apple does not appear on the snake.

## A few important parts of the code

- `src/kernel.c` is the main program. It reads keys, runs commands, and contains the Snake game.
- `src/display_server.c` and `include/display_server.h` manage the shadow framebuffer and present dirty screen regions.
- `src/pci.c` and `include/pci.h` scan conventional PCI configuration space for device IDs and class codes.
- `src/linker.ld` tells the linker where to place the compiled kernel in memory.
- `include/limine.h` contains definitions the kernel needs to communicate with Limine.
- `include/font8x8_basic.h` contains the bitmap letters used by the terminal.
- `limine.conf` tells the bootloader which kernel to start and requests the screen size.
- `build.ps1` compiles the kernel and prepares the ISO on Windows.
- `make_iso.py` creates the bootable ISO from the prepared files.
- `third_party/` contains Limine boot files and their license and attribution notices.
- `NovaOS.iso` is the finished image that can be attached to a VirtualBox machine.

## How to build and run it

On Windows, install Python 3.10 or newer, open PowerShell in the project folder, and run:

```powershell
.\build.ps1
```

The script prepares the required compiler and ISO-making library if they are not already available, then creates `NovaOS.iso`. The first build needs an internet connection to download missing tools.

For VirtualBox, create a **Linux / Other Linux (64-bit)** virtual machine, enable **EFI**, assign 128 MB of memory, and attach `NovaOS.iso` as its optical disk. Start it, then type `HELP` at the prompt. These settings are for the provided small demo kernel; its code does not currently use a virtual hard disk.

## What it does not do yet

Nova OS is intentionally small. It does not currently save files to a disk, connect to a network, run multiple programs at once, or support a mouse or sound. The PCI command only inventories conventional PCI devices; the kernel does not yet include device drivers, a network stack, or audio support. The display server is kernel-resident and has one full-screen client; user-space display clients will need process and IPC support first. Text editor notes are held in RAM only and do not survive reboot. Its keyboard input is designed for the PS/2-compatible keyboard emulation normally provided by VirtualBox.

## References and credits

- [Limine C template](https://github.com/Limine-Bootloader/limine-c-template) — example structure for a small C kernel that boots with Limine.
- [Limine boot protocol](https://github.com/Limine-Bootloader/limine-protocol) — protocol definitions used for communication between the bootloader and kernel.
- [Limine v12.11.3 release](https://github.com/Limine-Bootloader/Limine/releases/tag/v12.11.3) — bootloader files included with this project; their notices are kept in `third_party/`.
- [font8x8](https://github.com/dhepper/font8x8) — bitmap font data used for terminal characters.
- [PyCdlib](https://pypi.org/project/pycdlib/) — Python library used to create the ISO image.

## Short presentation summary

Nova OS is a small 64-bit operating system project. Its kernel, display server, and PCI inventory are written mainly in C, and Limine starts the kernel using UEFI. The display server buffers the screen and presents changed regions for the shell, text editor, and `SNEK` game; the PCI command lists devices to support future driver work. PowerShell builds the kernel on Windows, and a Python script packages the boot files into an ISO that can run in VirtualBox.
