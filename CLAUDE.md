# CLAUDE.md

This file tells Claude Code how to work in the E93 repository.

## Project

E93 is a hobby operating system for old PCs (i386 and later), written in C and
NASM assembly and booted by GRUB 2 from a CD image (`E93.iso`) or a hard disk
image (`E93.img`).

- `src/` holds the kernel (`cpu/`, `drivers/`, `fs/`, `kernel/`, `libc/`,
  `win32/`) and the programs that run in user mode: the shell (`shell/`),
  the applications (`apps/`, a directory each) and their library (`user/`).
- The kernel starts at `src/kernel/kernel_entry.asm` and `kernel_main.c`,
  sets up the devices and then runs the shell in user mode (ring 3,
  `src/cpu/usermode.c`). The shells and the applications each have code,
  data and stack segments from `USER_BASE` (0x40000000) that cover only
  their memory (selectors in `src/cpu/gdt.h`, one pair for the shells and
  one for the applications, whose limits are set for each program when it
  goes on), IOPL 0 and no I/O bitmap in the TSS. They call the kernel
  with `INT 80h` (`src/user/syscalls.h`, `src/kernel/syscall.c`), which
  checks every address against the program's memory. An exception in
  ring 3 stops the program (the first shell is started again).
- Paging (`src/cpu/paging.c`, 4 KB pages only, no INVLPG, as on the 386):
  the kernel's memory is mapped at its physical addresses for ring 0 (the
  RAM up to the heap's end when paging starts, in `app_loader_start_shell()`,
  and any other 4 MB when the kernel first touches it: the page fault
  handler of `isr.c` calls `paging_kernel_fault()`, so frame buffers and
  ACPI tables need no mapping of their own), and the heap ends below
  `USER_BASE`. Each process has a page directory with the kernel's tables
  and one page table of its own for `USER_BASE`, with as many pages as its
  program needs; the frames come from the heap and are given back to a
  free list when the process ends. `realmode_call.asm` turns paging off
  for the BIOS calls and on again.
- User-mode programs are ELF files linked at address 0 (`src/user/user.ld`,
  `start.asm`, `e93.h`), loaded by `src/kernel/app_loader.c` with the pure
  `app_elf.c`. The shell is not in `E93.elf`: its ELF file, `E93SHELL.elf`,
  is copied to `/apps` on both images with the applications, and each
  entry of `grub.cfg` loads it as a Multiboot module
  (`module /apps/E93SHELL.elf E93SHELL.elf`). `app_loader_find_shell()` finds the
  module by its name at startup and keeps the heap from giving its memory
  (`memory_reserve_until()`: the heap starts after it, and MEM and MEMMAP
  show it as the boot modules); without it E93 stops. Every shell is loaded
  from the module (its processes are named `E93SHELL.elf`), into at most
  64 KB of pages; an application into at most 256 KB. `RUN` adds `.ELF` to
  a name without an extension, and `RUN /B` runs the application in the
  background. `SHELL` starts another shell from the running one (at most
  `SHELL_LEVELS_MAX`, 4, run), which `END` or `EXIT` ends; the shell that
  started it goes on. The Hello, World! application is
  `src/apps/E93HELLO` (`E93HELLO.elf`). The C files of `src/user` are
  linked as an archive (`build/user/E93LIB.a`), so that a program gets
  only the parts that it uses.
- Applications draw with the graphics library `src/user/gfx.h` (points,
  lines, rectangles, circles, ellipses, arcs and text in the 16 console
  colors), on the system calls `E93_SYS_GFX_INFO`, `_SET_MODE`,
  `_FILL_RECT`, `_TEXT` and `_CLIP` (`src/user/syscalls.h`; the shells and the
  applications in the background may not make them). The kernel side is `src/drivers/graphics.c`, which clips
  (`video_clip_rect()`) and calls `display_fill_rect()`: each device fills
  rectangles itself (`framebuffer_fill_rect()`, `vga_fill_rect()` with
  write mode 2 in planar modes, `ibm8514_fill_rect()`, `pgc_fill_rect()`
  with IMAGEW runs); the InColor is drawn in two colors. `_SET_MODE` with
  `E93_GFX_DEFAULT_MODE` sets `display_default_graphics_mode()` (640x480
  of the primary device, or its first graphics mode). When an application
  that used them ends, `app_loader.c` sets the mode that it found again
  (`graphics_program_end()`), which also shows the console's text again.
  `src/apps/E93DEMO` (`E93DEMO.elf`) shows the library in the current
  mode, or in the default graphics mode from a text mode.
- The clip rectangle and the shapes: `E93_SYS_GFX_CLIP` (33;
  `e93_gfx_set_clip()`, `graphics_set_clip()`) keeps the rectangles and
  the text (a part of a character too) of an application within a
  rectangle, until a width or a height of 0, a new mode or the
  application's end; `gfx.c` cuts the rectangles itself too, so that
  those outside need no call. `src/user/gfx_shape.c` draws polygons
  (filled by the even-odd rule, at most 32 points), triangles, thick
  lines, rounded and dotted rectangles, cubic Bezier curves, 8x8
  patterns (which start at the screen's corner) and pictures of one bit
  or one byte a pixel with the rectangles of `gfx.c`, which also has the
  pies (`e93_gfx_fill_pie()`) and `e93_gfx_text_length()`.
- The GUI library (`src/user/gui.h`) looks like Windows 95 and is for
  one application, which has the screen to itself: its windows
  (`struct e93_gui_window`, at most 16 shown) and controls
  (`struct e93_gui_control`: label, button, check box, radio button,
  text box, list box, scroll bar, progress bar, group box, canvas) are
  the application's own static structs (the library has no heap), and
  `e93_gui_get_event()` gives it one event at a time (COMMAND, CHANGE,
  CLOSE, KEY and the mouse on a canvas). As E93 cannot read the screen,
  `gui.c` keeps at most 8 damaged rectangles and draws in each, with the
  clip rectangle, the desktop, the windows from the back, the taskbar,
  the open menu and at last the pointer (what is behind a window that
  has all of the rectangle is left out, and a control that has all of
  it is drawn alone); a window is moved as a frame of two lines. The
  controls are in `gui_control.c`, the menu bar, the menus and the
  taskbar (a button for each window and one that opens a menu) in
  `gui_menu.c`, the modal message and input boxes in `gui_dialog.c`;
  `gui_internal.h` is for these files only. The sizes follow the
  character height of the mode. Without a mouse the keys are used: Tab
  and the arrows for the control, Space and Enter, F1 for the menu bar,
  F2 for the taskbar's menu, F3 for the next window, F4 to close. The
  text boxes hold Latin-1 bytes, as the keys give them.
  `src/apps/E93GUI` (`E93GUI.elf`) shows the library and the shapes.
- The PS/2 mouse (`src/drivers/mouse.c`): `mouse_init()` is called by
  `irq_install()` with the interrupts off, before `init_keyboard()`, and
  starts the mouse only if bit 2 of the BIOS equipment word reports one
  (polled with bounded loops: ADh, A7h, the configuration byte with IRQ 12
  on and the second port's clock on, A8h, then F6h and F4h through D4h,
  each answered by FAh, and AEh; no FFh reset). IRQ 12 reads a byte when
  bit 5 of the controller's status (64h) is set, and the keyboard's IRQ 1
  hands such a byte to the mouse too (`mouse_take_byte()`). The packets
  are decoded by the pure `mouse_decode.c`, which also has the decoder of
  the serial and the bus mice. `mouse.c` is also the layer of all mice:
  E93 uses one, the first found of the PS/2 mouse, a bus mouse and a
  serial mouse (`mouse_init_ports()`, called by `irq_install()` after
  `sti`, as the probes wait with the timer; a line such as "Found a
  Microsoft serial mouse on COM1." is printed), and the other drivers
  give their packets to `mouse_report()`. The pointer stays in the current graphics mode:
  `graphics.c` calls `mouse_set_limits()` (which centers it) when an
  application starts and ends and when it sets a mode. System call 32,
  `E93_SYS_MOUSE` (`e93_mouse()`), gives the position, the buttons and a
  counter of the changes to applications in the foreground in a graphics
  mode (not the shells or those in the background), and with
  `E93_MOUSE_WAIT` waits in `process_wait()` until the counter differs
  from the one that the program passed or a key waits
  (`keyboard_has_char()`, which does not take it); without a mouse or in a
  text mode it returns `E93_SYS_ERROR`, but a waiting call still waits
  for a key.
- The serial mice (`src/drivers/serial_mouse.c`) use a port of
  `serial.c` that is not the serial console's (`serial_device_open()`,
  `_lines()`, `_read()`, `_listen()`, `_close()`: one device, whose IRQ
  handler is the console's too, as COM1/COM3 and COM2/COM4 share lines),
  at 1200 baud. Each free port's mouse is turned off and on with DTR and
  RTS (100 ms off, 200 ms for the answer; a port without a mouse gets its
  settings back): one that says `M` is a Microsoft mouse (7N1, 3-byte
  packets), `M3` a Logitech one with three buttons, `MZ` a wheel mouse
  (the wheel is not used). The middle button is in a fourth byte (20h
  while held on Logitech's, which `mouse_serial_idle()` lets go after 3
  ticks without a byte; 00h at each change on others; bit 4 on a wheel
  mouse). The Mouse Systems mouse (8N1, 5-byte packets) says nothing, so
  it is started only by the GRUB parameter `mouse=comN,mousesystems`;
  `mouse=comN` (or `,microsoft`, `,logitech`) names a Microsoft
  compatible one. With `mouse=`, the PS/2 and the bus mice are not looked
  for. SERDEVS marks the port with "mouse".
- The bus mice (`src/drivers/bus_mouse.c`), looked for in this order:
  the Microsoft InPort chip at 23Ch or 238h (its identity port gives DEh
  at every other read; it runs in its timer mode, 30 Hz, mode 11h, and
  the handler holds the counters with bit 5 of the mode while it reads
  them), the Mouse Systems bus mouse (a UART at 238h or 338h that is not
  a serial port, with a Mouse Systems serial mouse behind it:
  `serial_device_open_at()`, then `serial_mouse_listen()`), and the
  Logitech adapter at 23Ch or 238h, which the first Microsoft bus mouse
  works like (config 91h, the signature port keeps A5h and 5Ah; the
  timer interrupt reads its four nibbles with the hold bit, 50 times a
  second, and its IRQ stays off). The IRQ of the first two is set by a
  jumper: E93 puts a handler on each free line of 2 (9), 3, 4, 5, 7, 10,
  11 and 12 and lets the adapter interrupt (the InPort's timer, the
  UART's empty transmitter) for a tenth of a second; an InPort chip
  whose line does not answer is read by the timer too. The UART is
  looked for before the Logitech adapter, whose signature its registers
  would keep. A bus mouse must not share its IRQ with the Sound Blaster
  (both are IRQ 5 by default in 86Box), whose handler would replace it.
- `src/apps/E93PAINT` (`E93PAINT.elf`, `paint.c` and the pure
  `canvas.c`) is a paint program on it: as E93 cannot read the screen, it
  draws into a 4-bit canvas of at most 640x480 (150 KB of BSS; with its
  fill stack and the 16 KB stack it stays under the 256 KB of an
  application) and puts the changed runs on the screen with
  `_FILL_RECT`; the pointer is drawn on the screen only and put back from
  the canvas, and the texts of the tool bar are drawn again over what was
  put back. It saves 4-bit BMP files with the file calls.
- The standard C library of the applications (`src/clib`; its headers
  are in `src/clib/include`) is the archive `E93CLIB.a`
  (`build/clib/E93CLIB.a`), which is also `/lib/E93CLIB.a` on both
  images. The applications are compiled with its headers and GCC's own
  (`stddef.h`, `stdarg.h`, `stdint.h`, `stdbool.h`, `float.h`;
  `-nostdinc`) and linked with it and `E93LIB.a` in a group
  (`--start-group`), as each calls the other; the shell is not. It has
  `assert.h`, `ctype.h`, `errno.h`, `inttypes.h`, `limits.h`,
  `locale.h` (only "C"), `math.h`, `setjmp.h` (`setjmp.asm`),
  `signal.h` (`raise()` only), `stdio.h`, `stdlib.h`, `string.h` and
  `time.h`. `memcpy()`, `memmove()`, `memset()` and `memcmp()` are those
  of `libc/builtins.c`, whose object is a member of the archive too, and
  `div64.c` has GCC's 64-bit divisions (`__udivdi3`, ...; libgcc is not
  linked). Each part is a member of its own, so that a program gets only
  what it uses: `malloc()` (`malloc.c`, first fit with the free blocks
  joined) has a static heap of `CLIB_HEAP_SIZE` (64 KB) of BSS, as a
  program cannot get more memory. The streams (`file.c`): stdin reads a
  line of keys with `E93_SYS_READ_CHAR`, shown in `INPUT_COLOR`
  (Backspace, Enter; Ctrl+C is the end of the input), stdout (line
  buffered) and stderr (unbuffered) write with `E93_SYS_WRITE` in
  `OUTPUT_COLOR` and `ERROR_COLOR`, and `fopen()` opens the kernel's
  files (at most `FOPEN_MAX`, 8; "w" truncates, and every write appends,
  as the kernel does); errno is set from the `E93_FILE_ERROR_` results
  (`errno.c`). `printf()` (`format.c`) has the floating-point
  conversions with at most 17 digits that are not 0 (`float.c`, half to
  even), `scanf()` is `scan.c`, `strtod()` reads decimal and hexadecimal
  numbers, and `math.c` uses the 387's instructions in its 80-bit
  registers (a program that uses floating point needs an FPU).
  `e93_exit()` calls the weak `e93_clib_run_atexit()` and
  `e93_clib_flush_all()`, so that returning from `main()` runs the
  `atexit()` functions and writes out and closes the streams, as
  `exit()` does (`_Exit()` and `abort()` do not). `time()` reads the
  real-time clock with `E93_SYS_TIME` (34; `e93_time()`, local time: E93
  has no time zones) and `clock()` the timer ticks since the process
  started with `E93_SYS_CLOCK` (35; `e93_clock()`, `CLOCKS_PER_SEC` 50);
  `getenv()` returns NULL and `system()` runs nothing.
- Programs use files with the system calls 17-27 (`E93_SYS_FILE_OPEN`,
  `_READ`, `_WRITE`, `_CLOSE`, `_SEEK`, `_READ_DIR`, `_STAT`, `_DELETE`,
  `_MKDIR`, `_RMDIR`, `_RENAME` of `src/user/syscalls.h`; `e93_open()`,
  `e93_read()`, `e93_file_write()`, ... of `src/user/file.c`), which all
  programs may make, in the background too. `kernel/syscall.c` checks the
  addresses and copies the paths; `kernel/file_handle.c` keeps one table
  of 32 open files (`fs/vfs_file.c`, which keeps the volume, its media
  generation and the node) with the PID of their process (at most
  `E93_FILE_HANDLES_PER_PROCESS`, 8, each; the handle is the index + 1),
  and `process_exit()` closes them. Many handles read a file or one
  writes it (`E93_FILE_ERROR_BUSY` otherwise); writing always appends,
  as the drivers do, and each write updates the directory entry, so
  closing writes nothing. `vfs_set_in_use_check()` makes
  `vfs_delete_file()`, `vfs_rename()` and `vfs_remove_directory()` refuse
  an open entry with `VFS_ERROR_IN_USE` (so DEL, MOVE and COPY of the
  shell too). The results at or above `E93_FILE_ERROR_BASE`
  (0xFFFFFF00) are errors (`e93_is_error()`): `E93_FILE_ERROR(code)`
  with the VFS result code, or the handle errors from 0xF0, and
  `E93_SYS_ERROR` for a bad address. The calls print nothing.
- Full-screen text: `E93_SYS_PUT_TEXT` (28; EBX = column | row << 16,
  ECX = the bytes, EDX = length | attribute << 16) puts Latin-1 bytes,
  one cell each, with `screen_put_text_at()` of `screen.c`, clipped to
  the row, without moving the cursor or scrolling; `E93_SYS_SET_CURSOR_POS`
  (29) puts the cursor at a column and a row. Like the graphics calls,
  only applications in the foreground may make them. `E93_SYS_ARGUMENTS`
  (30) gives a program the text after its path on the RUN line (or after
  its name typed as a command; the shell then passes it on to RUN),
  which `app_loader.c` splits off the path (in double quotes, or up to
  the first blank) and keeps in the process (at most
  `E93_ARGUMENTS_SIZE` - 1, 127, characters). The keys that are not
  characters are mirrored as `E93_KEY_` in `syscalls.h` (they must stay the
  same as `KEY_CHAR_` of `keyboard.h`): the arrow keys,
  Insert and Delete (11h-16h), Home, End, Page Up, Page Down (17h-1Ah),
  Esc (1Bh) and F1-F4 (1Ch-1Fh), from the keys of their own (E0h
  scancodes) and from the keypad with Num Lock off; the shell's line
  input ignores them.
- `src/apps/E93EDIT` (`E93EDIT.elf`) is a full-screen text editor: a gap
  buffer of 176 KB in its BSS (`edit_buffer.c`; a larger file is not
  opened, never cut), the cursor and the scrolling (`edit_view.c`), both
  pure, and the screen and
  the keys (`e93edit.c`), which draws each row into an array, compares it
  with what the screen shows and sends the cells that changed with
  `E93_SYS_PUT_TEXT`. The text has LF endings: CRLF files (most lines
  CRLF, or none with an ending) lose their CRs when loaded and get them
  back when saved; other bytes are kept. F2 writes `NAME.$$$`, deletes
  the file and renames it.
- Each program that runs in user mode is a process (`src/kernel/process.c`,
  started by `app_loader.c`; at most `PROCESS_MAX`, 16): it has a PID of
  its own (from 1, not used again), its parent's PID (0 for the first
  shell), an address space and a 16 KB kernel stack (kept for the next
  process of its table entry). The processes run at the same time: the
  timer interrupt (50 Hz) in ring 3 calls `process_preempt()`, which
  switches to the next one in turn (`usermode_task_switch()` of
  `usermode_switch.asm` switches the kernel stacks and CR3; the FPU's
  state is kept with FNSAVE and FRSTOR). The kernel's code is not
  interrupted for another process: it goes on to the next one only in
  `process_wait()`, in loops that wait for a key (`read_char()` and
  `E93_SYS_READ_CHAR`) or for a process; when every task waits, the CPU
  halts until the next interrupt. The kernel's own code after startup is
  a task too, which waits for the first shell and starts it again.
  `SHELL` and `RUN` start a process in the foreground: the shell waits for
  it (Waiting in TASKLIST), and the last process of that chain gets the
  keys. `RUN /B` starts one in the background: nobody waits for it, it
  gets no keys (`E93_SYS_READ_CHAR` waits until it is ended) and no
  graphics, and the kernel removes it when it ends. `TASKLIST` lists them
  and `TASKKILL` or `KILL` ends one and the ones that it started, and
  theirs (`src/libc/process_libc.c`): they are marked, and each one ends
  when it goes on from a wait, from its system call (`kernel/syscall.c`)
  or from the timer interrupt; a waiting shell ends after the process that
  it waits for. The first shell is not ended. `E93_SYS_PROCESS_ID` and
  `E93_SYS_PARENT_ID` give a program its PID and its parent's.
- GRUB 2 for BIOS PCs is taken from the host (`/usr/lib/grub/i386-pc`,
  `grub-pc-bin`) by `src/Makefile`; it is not in the repository. Both
  images use the menu `src/grub.cfg` (`/boot/grub/grub.cfg`), whose paths
  have no device so that boot managers such as Ventoy can use it too.
- `E93.iso`: GRUB 2's El Torito image (`grub-mkimage -O i386-pc-eltorito`,
  `/boot/grub/i386-pc/eltorito.img`), with the GRUB 2 modules in
  `/boot/grub/i386-pc`. Its first sector is GRUB 2's `boot_hybrid.img` with
  a partition table (xorriso `--grub2-mbr --grub2-boot-info`), so that it
  also boots when written as it is to a USB stick or a hard disk (Rufus's
  DD mode).
- `E93.img` (`make img`): a 1 GB disk with GRUB 2's `boot.img` in the MBR,
  its `core.img` in sectors 1-2047 and one active FAT32 partition from
  sector 2048 to the end. `tools/mkimg.py` writes the MBR and `core.img` and
  makes the file 1 GB without writing the empty sectors (a sparse file);
  mkfs.fat (`--offset`) and mtools (`E93.img@@1M`) then make the file system
  in the image itself.
- The writable RAM disk (`src/drivers/ramdisk.c`): the menu entry
  "E93 (80x25 Text, RAM Disk)" of `grub.cfg` also loads
  `/boot/ramdisk.img` as the module `RAMDISK.IMG` (found by its name with
  `boot_module_find()` of `src/kernel/boot_module.c`, as the shell is).
  The image is an empty 64 MB FAT16 volume without a partition table,
  made by `src/Makefile` with mkfs.fat (`build/ramdisk.img`) and copied
  to both images.
  The kernel keeps the heap from giving its memory and registers it as a
  block device (`BLOCK_KIND_RAM`) that is read and written in that memory,
  after the CD-ROM drive; it always gets `Z:` (`vfs_add_ram_disk()`), and
  the other volumes end at `Y:`. MEM and MEMMAP count it with the boot
  modules. The RAM disk entry needs more than 64 MB of RAM (the other
  entries still need only 4 MB).
- GRUB 2 needs 4 MB of RAM to load E93, so 4 MB is the least that E93
  supports.
- `src/data/pci.ids` is the PCI ID database from https://pci-ids.ucw.cz/,
  used under the 3-clause BSD license (`LICENSE.BSD-3-Clause`). It is copied
  to the CD as `/etc/pci.ids`; do not add the project header to it.
- `src/data/fonts/` holds the fonts in the `.hex` format: Modern DOS
  (`moderndos-8x*.hex`, CC0 1.0, converted from TrueType with
  `tools/ttf2hex.py`) for text modes and Unscii (`unscii-*.hex`, public
  domain) for graphics modes. `tools/fontgen.py` makes `build/gen/font_data.c`
  from them during the build. Do not add the project header to them.
- The license files are copied to the CD and to `E93.img` with 8.3 names,
  so that the shell's `DIR` and `TYPE` commands show the same names:
  `LICENSE` as `/docs/license.txt`, `LICENSE.GPLv3` (for GRUB 2) as
  `/docs/gplv3.txt`, `LICENSE.BSD-3-Clause`
  as `/docs/bsd3.txt` and `LICENSE.CC0-1.0` as `/docs/cc0.txt`.
- Everything that the build makes is in `build/` at the top of the
  repository (ignored by git): the objects in the directories of their
  sources, `E93.elf`, `E93.iso`, `E93.img`, the files of the CD (`iso/`)
  and `gen/`, the files made during the build:
  `font_data.c` and `git_hash.h` (written by `src/Makefile` itself when make
  reads it, shown by the `VER` command), the user-mode programs
  (`shell/E93SHELL.elf`, `apps/*.elf`) and the standard C library
  (`clib/E93CLIB.a`). `make clean` removes `build/`. The
  version number is in `src/kernel/version.h`.
- A shell command is one entry in the `commands[]` table of
  `src/shell/command.c`, in alphabetical order, with its description, usage
  and argument help for `HELP`. The shell runs `END`, `EXIT`, `HELP`,
  `RUN`, `SHELL` and the batch file commands (`CALL`, `ECHO`, `GOTO`,
  `IF`, `PAUSE`, `REM`, `SET`, `SHIFT`) itself; the
  others run in the kernel, so they also need an entry in `services[]` of
  `src/kernel/command_service.c` (the two tables must agree). The shell reaches the console only through system
  calls (`src/shell/console.c`). Output that can be longer than a screen goes
  through the pager (`src/libc/pager.h`); switches such as `/V` are parsed
  with `src/libc/switches.h`.
- Batch files (`src/shell/batch.c`): a name that is neither a shell nor a
  kernel command runs `NAME.ELF` or else `NAME.BAT` (a name with an
  extension runs that file; the shell checks with `E93_SYS_FILE_STAT`, so
  a missing one is still "Unrecognized command"), and `RUN x.BAT` runs one
  too (not with `/B`). Only a file with the extension `.BAT` is a batch
  file: `CALL` adds `.BAT` to a name without an extension and refuses
  another extension (`command_call_batch()`), and does not run commands
  or applications. The shell keeps a stack of at most 4 running batch
  files (`CALL` adds one; another batch file without `CALL` takes the
  place of the running one), each read through a file handle a line at a
  time from its offset; `GOTO` reads it again from the start. The main loop
  of `shell_main.c` runs the next line instead of reading a typed one while
  a batch file runs. The pure parts (the lines, with LF, CR LF, CR and
  Ctrl+Z; labels, `@` and `REM`; `%0`-`%9`, `%NAME%` and `%%`; the
  environment block of `SET`; the conditions of `IF`) are
  `src/libc/batch.c`, which only the shell links (it is left out of
  `E93.elf`). Each shell has its own variables, ECHO state and last exit
  code (`IF ERRORLEVEL`). The first shell (PID 1, level 1) runs
  `\AUTOEXEC.BAT` of the current drive at startup; neither image has one.
  Ctrl+C (`keyboard.c` tracks both Ctrl keys: `keyboard_ctrl_pressed()`,
  and `ctrl_key_to_char()` gives the Ctrl keys their characters) puts
  `KEY_CHAR_BREAK` (03h) in the key buffer and sets a flag, which
  `E93_SYS_CHECK_BREAK` (31) gives to the process in the foreground and
  clears; the shell checks it before each line of a batch file and at
  `PAUSE`, and asks whether to stop them.
- Storage drivers register their devices through the block device layer
  (`src/drivers/block.h`) and return error codes; they do not print. The
  file systems (ISO 9660 with Rock Ridge and Joliet, UDF, FAT12/16/32,
  exFAT, FATX and XTAF) are behind the VFS (`src/fs/vfs.h`). `fs/cd_volume.c`
  chooses between UDF and ISO 9660 for the CD-ROM. FAT, exFAT and FATX/XTAF
  can be written: directories are made and removed, files are made, written
  at their end, renamed or moved (`vfs_rename`, which also fixes `..` on
  FAT) and deleted; ISO 9660 and UDF are read-only. A failed copy is deleted
  again; the free counts, FSInfo, the exFAT bitmap and checksums stay right.
- Video modes are numbered by `src/drivers/display.c` across devices: VGA
  (`vga.c`; 0-8 and the monochrome modes 9-11), Super VGA through VBE
  (`vbe.c`), 8514/A (`ibm8514.c`) and XGA (`xga.c`: the IBM XGA and XGA-2
  in a Micro Channel slot, or the INMOS XGA and XGA-2 on the ISA bus, whose
  POS registers are at the same ports and which E93 enables as instance 1
  if needed); `framebuffer.c` draws
  the console in packed-pixel modes. Without a VGA, an MCGA, EGA, CGA or
  MDA is found (`libc/video.c`: INT 10h AX=1A00h with display code 0Bh or
  0Ch for the MCGA, AH=12h BL=10h for the EGA, then the BIOS equipment
  word and a 6845 at 3B4h or 3D4h) and its modes are set by the video
  BIOS (`legacy_video.c`), as its registers cannot be read (the MCGA's are
  not those of the VGA); the MCGA's modes 11h and 13h are drawn by
  `framebuffer.c` at A0000h, and mode 13h gets the console colors in the
  first 16 entries of its DAC;
  EGA graphics modes are drawn by `vga.c` (`vga_use_ega_surface()`), CGA
  ones by `framebuffer.c` (the scan lines in two banks 8 KB apart).
  A Plantronics ColorPlus (a CGA whose memory at BC000h is its own in its
  modes) adds 320x200x16 and 640x200x4 through port 3DDh, drawn into its
  two planes. An IBM PGC (`pgc.c`, found by a warm restart of its shared
  memory at C6000h) is drawn with hexadecimal commands (IMAGEW, CLEARS,
  LUT) through its FIFO, and DISPLA switches between it and the CGA
  emulation. An MDA is checked for a Hercules card (`hercules.c`: bit 7 of
  3BAh changes, bits 4-6 tell the Graphics Card, the Plus and the InColor),
  whose 720x348 mode E93 sets itself (3BFh, 3B8h and the 6845): four banks
  of scan lines at B0000h, drawn by `framebuffer.c`; on the InColor the
  console writes one bit a pixel in write mode 0 and sets the colors in
  its read/write color register (6845 register 1Ah). A CGA whose status
  register (3DAh) has 10b in bits 4-5 is an Olivetti card (M24, AT&T 6300,
  OGC): its mode 40h (640x400, four banks at B8000h) is BIOS mode 06h with
  bit 0 of 3DEh set. Their pure parts are in `video_decode.c`. The VIDMODE command is in
  `src/libc/vidmode_libc.c`; the GRUB parameters are `video_mode=N`,
  `vga_mode=N` (the older name) and `mono=1` (the others are `console=` and `mouse=`). The console is at most 160x64
  cells.
- VBE calls go through `src/cpu/realmode.c` and `realmode_call.asm`, which
  switch to real mode and use conventional memory 0x600-0x1FFF; nothing
  else may use it, and the Multiboot information must be read before the
  first BIOS call (`display_init()`).
- SHUTDOWN and REBOOT are in `src/libc/ending.c`. `src/drivers/power.c`
  turns the computer off through ACPI (the S5 sleep type from the `\_S5_`
  package of the DSDT, written to the PM1 control registers), then the APM
  BIOS (INT 15h through `realmode.c`), and otherwise halts and says that
  the computer can be turned off; it restarts through the ACPI reset
  register, the keyboard controller and at last a triple fault. Its pure
  part (the RSDP, the RSDT/XSDT, the FADT and the AML of `\_S5_`) is
  `acpi_decode.c`.
- DEL/DELETE, COPY, MOVE and NEWFILE are in `src/libc/file_ops_libc.c`;
  wildcard matching is `fs_name_matches()` in `src/fs/fs_name.c`.
- `src/drivers/sb16.c` is the Sound Blaster driver (all the Creative cards
  that 86Box 6.0 has): it finds the DSP at 220h-280h, or activates the
  audio device of a Creative Plug and Play card that the BIOS left inactive
  (`isapnp_activate()` through `isa_pnp_activate()`). On a DSP 4.xx it
  reads the IRQ and DMA channels from the mixer (80h/81h) and plays 8-bit
  samples on the 8-bit DMA channel and 16-bit samples on the 16-bit one
  (5-7, which `isa_dma.c` supports too). Before 4.00 it finds the IRQ with
  command F2h and the DMA channel with a short transfer, and plays 8-bit
  samples with the time constant, block by block on a DSP 1.xx. The sound
  goes from a static 8 KB DMA buffer in two blocks. Its pure part is
  `sb16_decode.c`. AUDIODEVS and AUDIOTEST are in `src/libc/audio_libc.c`.
- `src/drivers/serial.c` is the serial port driver: it probes the ports of
  the BIOS data area (`BDA_COM_PORTS` in `serial.h`), then 3F8h, 2F8h,
  3E8h and 2E8h (not 2E8h when an 8514/A or XGA was found and the BIOS
  does not list it), with the loopback of the modem control register, and
  tells the 8250, 16450, 16550 and 16550A apart (scratch register, FIFO
  bits of the IIR). They are COM1-COM4 in that order; SERDEVS
  (`src/libc/serial_libc.c`) lists them. `console=comN[,baud]` (read in
  `kernel_main.c` after `display_init()`; the menu entry "E93 (80x25 Text,
  Serial Console COM1)" of `grub.cfg`) starts the serial console: 8N1,
  OUT2 and the receive interrupt (IRQ 4 or 3) on that port only.
  `screen.c` calls `serial_console_cell()`, `_newline()`, `_cursor()` and
  `_clear()`, which send the text as UTF-8 with SGR colors and relative
  cursor moves (no scrolling region; the terminal must have the screen's
  size), and `screen_mirror_serial()` sends the whole screen when the
  console starts and after a mode change; graphics are not sent. Sending
  waits for the UART (bounded: a UART that never empties turns the console
  off). The bytes from the terminal are decoded into key characters and
  put into the keyboard's buffer (`keyboard_put_char()`), so the shell,
  the pager and the applications read them unchanged; the timer
  (`serial_tick()`) makes a lone ESC the Escape key after 3 ticks and also
  empties the UART when its interrupt was lost. Its pure part is
  `uart_decode.c`.
- Drive letters: `A:` and `B:` are the floppy drives, the hard disk volumes
  get `C:` onward (disks by IDE slot, volumes in partition table order), and
  the CD-ROM gets the next letter, but at least `D:` (`C:` is kept for a
  hard disk), and is the current drive at startup. `Z:` is kept for the
  RAM disk.
- The decoding code that has no hardware access (`cpu_decode.c`,
  `memory_map.c`, `isa_decode.c`, `isapnp.c`, `pci_decode.c`, `sb16_decode.c`, `uart_decode.c`, `video_decode.c`,
  `acpi_decode.c`, `mouse_decode.c`,
  `ata_identify.c`, `floppy_decode.c`, `line_edit.c`, `kernel/app_elf.c`,
  `kernel/file_handle.c`, `src/fs/`, `apps/E93EDIT/edit_buffer.c`,
  `edit_view.c` and `apps/E93PAINT/canvas.c`) is kept apart from the
  drivers; keep hardware access out of it.
- The floppy driver's ISA DMA buffer is a static area of the kernel image,
  which must stay below 16 MB. E93 must still boot with 4 MB of RAM
  (GRUB 2 cannot load it with less); keep the kernel image and its static
  areas small.
- Some source files have CRLF line endings; keep the line endings of the
  file being edited.
- E93 has no automated tests: the user tries E93 and its new features
  themself with `make run`, `make run-iso` and `make run-img`. Do not add
  unit tests, boot tests, test applications or test files, neither to the
  repository nor to the images.
- `make run`, `make run-iso` and `make run-img` open QEMU with
  `-display sdl`, through XWayland (`SDL_VIDEODRIVER=x11`), as the window
  can lose the keyboard focus on Wayland.
- The build needs `grub-pc-bin` (GRUB 2 for BIOS PCs), `dosfstools` and
  `mtools`.
- `.github/workflows/ci.yml` builds both images on every push.

The kernel is built with `-march=i386 -Werror`: the code must compile without
warnings and must not need instructions newer than the 386.

Every source file starts with the project header (DESCRIPTION, AUTHOR,
COPYRIGHT, LICENSE). Keep it in new files.

## Commands

Run these from the `src/` directory:

- `make iso`: build `E93.iso`
- `make img`: build `E93.img` (does not start QEMU)
- `make run` (or `make run-iso`): build `E93.iso` and boot it in QEMU (opens a
  window)
- `make run-img`: build `E93.img` and boot it in QEMU as the hard disk
- `make clean`: remove the build outputs (`build/`)

## Checks of code changes

Do not build the images (step 1) or run `make run` (step 2) after each piece
of work: do them only when the user asks for it. The plagiarism check (step 3)
is done for every response that adds, removes or changes any code (C,
assembly, headers, Makefiles, linker script or GRUB menu). When the images
have not been built, say so at the end of the response.

### 1. Build the images (when the user asks)

```bash
make -C src iso img
```

Both images must be built without errors or warnings. If the build fails, fix
the cause and build again. Do not end the response with a failing build
without saying so clearly, together with the failing output.

### 2. Try the OS with `make run` (when the user asks)

`make run` starts QEMU and keeps running until its window is closed, so run it
with a time limit:

```bash
timeout 30 make -C src run
```

Exit code 124 means QEMU booted and ran until the time limit, which is the
expected result. Any other exit code, or an error from the build or from QEMU,
means the run failed: investigate and fix it. Report what happened in the
response.

### 3. Plagiarism check

Review every line added or changed in the response (`git diff` and any new
files) for copied code:

- The code must be original. It must not be copied, or copied with only
  renamed identifiers, from os-tutorial, The Little Book About OS Development,
  the OSDev forum, Linux, other hobby OS projects, Stack Overflow or any other
  source, except the public domain and CC0 sources described below.
- os-tutorial is a tutorial that E93 was started from, so the code already in
  the repository that follows it is accepted and is not a finding. From now
  on, no new code may be copied or adapted from os-tutorial.
- Code from the OSDev Wiki, or from any other source released into the public
  domain or under CC0, may be used and adapted. It is not a plagiarism
  finding, but the source must be listed in
  `REFERENCES.md`.
- Using a reference for facts (port numbers, register layouts, PCI IDs,
  hardware sequences, ISO 9660 structures) is fine; the code that uses those
  facts must be written for E93.
- If a non-trivial idea or algorithm was taken from a source, make sure the
  source is listed in `REFERENCES.md`.
- No code may be added under a license incompatible with E93's MIT license;
  `E93.elf` has no GPL code. GRUB 2 (GPLv3) is put on the images from the
  host as a separate program, as the README says; do not copy GRUB 2 code or
  binaries into the repository. Do not add GPL code without the user's
  approval; if it is approved, add a license note for it to `README.md`.

At the end of the response, state the result of the check: either that no
copied code was found, or which parts look copied and how they were rewritten.

## Commits

Do not commit or push after each piece of work on your own: commit, and
push, only when the user asks for it. Then make a separate commit for each
piece of work:

- When a request asks for several things (for example a bug fix, a new
  command and a documentation change), commit each of them on its own, in
  the order they are done. Do not put unrelated changes into one commit.
- Do not commit a change whose build is known to fail.
- A commit holds everything that belongs to its piece of work: the code
  and the documentation (`README.md`, `CLAUDE.md`, `REFERENCES.md`)
  that describes it.
- The subject line says briefly what the commit does; when there is more to
  say, the body lists the changes in plain sentences, as the earlier commits
  do.
- Commit on the current branch, and push only when the user asks for it.
