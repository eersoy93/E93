# Everything that the build makes goes to the build directory at the top
# of the repository: the objects (in the directories of their sources), the
# generated files (gen/), E93.elf, the images and the files of the CD (iso/)
BUILD = ../build
GEN = $(BUILD)/gen

# The kernel. The shell is not in it: it is a program in user mode, whose
# ELF file (E93SHELL.elf) is in /apps on the images, next to the
# applications, and which GRUB 2 loads with the kernel as a module
# (grub.cfg).
SOURCES_ASM = $(wildcard cpu/*.asm kernel/*.asm)
# libc/batch.c is the shell's only (its batch files), so it is left out
SOURCES_C = $(filter-out libc/batch.c,$(wildcard cpu/*.c drivers/*.c fs/*.c kernel/*.c libc/*.c))
# The font data is made from src/data/fonts by tools/fontgen.py
FONT_DATA = $(GEN)/font_data.c
FONT_FILES = $(wildcard data/fonts/*.hex)
OBJECTS = $(addprefix $(BUILD)/,$(SOURCES_ASM:.asm=.o) $(SOURCES_C:.c=.o)) $(FONT_DATA:.c=.o)

# The programs in user mode: the shell (src/shell) and the applications
# (a directory of src/apps each), linked at address 0 with the user-mode
# library (src/user). They share some of the C library with the kernel.
# The shell runs the applications from /apps on the CD and on E93.img.
# The C files of the library are an archive, of which a program gets only
# the parts that it uses (the shell does not get the graphics library).
USER_ARCHIVE_OBJECTS = $(addprefix $(BUILD)/,$(patsubst %.c,%.o,$(wildcard user/*.c)))
USER_ARCHIVE = $(BUILD)/user/libe93.a
USER_START = $(addprefix $(BUILD)/,$(patsubst %.asm,%.o,$(wildcard user/*.asm)))
USER_LIBRARY = $(USER_START) $(USER_ARCHIVE) $(BUILD)/libc/builtins.o
USER_LDFLAGS = -T user/user.ld -melf_i386 -z noexecstack -z max-page-size=16
SHELL_ELF = $(BUILD)/shell/E93SHELL.elf
SHELL_OBJECTS = $(addprefix $(BUILD)/,$(patsubst %.c,%.o,$(wildcard shell/*.c)) libc/string.o libc/pager.o \
                libc/line_edit.o libc/shell_history.o libc/batch.o)
APP_NAMES = $(patsubst apps/%/,%,$(wildcard apps/*/))
APP_FILES = $(APP_NAMES:%=$(BUILD)/apps/%.elf)
APP_OBJECTS = $(addprefix $(BUILD)/,$(patsubst %.c,%.o,$(wildcard apps/*/*.c)))

# The standard C library of the applications (src/clib): an archive,
# E93CLIB.a, with libc/builtins.o (memcpy, memmove, memset and memcmp),
# which is also /lib/E93CLIB.a on both images. The applications are linked
# with it and with libe93.a in a group, as each calls the other, and are
# compiled with its headers (clib/include) and GCC's own (stddef.h,
# stdarg.h, stdint.h, stdbool.h, float.h, ...) instead of the host's.
CLIB_SOURCES = $(wildcard clib/*.c)
CLIB_OBJECTS = $(addprefix $(BUILD)/,$(CLIB_SOURCES:.c=.o) $(patsubst %.asm,%.o,$(wildcard clib/*.asm)))
CLIB = $(BUILD)/clib/E93CLIB.a
APP_LIBRARY = $(USER_START) $(CLIB) $(USER_ARCHIVE)

DEPS = $(OBJECTS:.o=.d) $(SHELL_OBJECTS:.o=.d) $(USER_ARCHIVE_OBJECTS:.o=.d) $(APP_OBJECTS:.o=.d) \
       $(addprefix $(BUILD)/,$(CLIB_SOURCES:.c=.d))

KERNEL = $(BUILD)/E93.elf
RAMDISK = $(BUILD)/ramdisk.img
ISO = $(BUILD)/E93.iso
IMG = $(BUILD)/E93.img
ISO_DIRECTORY = $(BUILD)/iso

# The git hash of the build, for the VER command: the short hash of HEAD,
# with "-dirty" when the working tree has changes (untracked files too), or
# "unknown" without git, without commits, or when the sources are not the
# top of their own git repository. make works it out each time it reads
# this file, so no rule has to run for it.
GIT_TOP := $(shell git -C .. rev-parse --show-toplevel 2>/dev/null)
GIT_COMMIT := $(if $(filter $(realpath ..),$(realpath $(GIT_TOP))),$(shell git -C .. rev-parse --short=7 HEAD 2>/dev/null))
GIT_CHANGES := $(if $(GIT_COMMIT),$(shell GIT_OPTIONAL_LOCKS=0 git -C .. status --porcelain 2>/dev/null))
GIT_HASH := $(if $(GIT_COMMIT),$(GIT_COMMIT)$(if $(GIT_CHANGES),-dirty),unknown)

# The hash goes to shell/version.c in a header, which is written again only
# when the hash changes, so that nothing is built again for the same hash
GIT_HASH_HEADER = $(GEN)/git_hash.h
GIT_HASH_LINE = \#define E93_GIT_HASH "$(GIT_HASH)"
ifneq ($(MAKECMDGOALS),clean)
$(shell mkdir -p $(GEN); echo '$(GIT_HASH_LINE)' | cmp -s - $(GIT_HASH_HEADER) || echo '$(GIT_HASH_LINE)' > $(GIT_HASH_HEADER))
endif

CC = i686-linux-gnu-gcc
# The cross compiler targets i686 by default and emits CMOV instructions,
# which pre-i686 CPUs (386, 486, Pentium, AMD K5/K6, ...) do not have.
# The generated headers are found in $(GEN).
CFLAGS = -m32 -march=i386 -O2 -ffreestanding -fno-pie -fno-builtin -fno-stack-protector \
         -fno-asynchronous-unwind-tables -nostdlib -nostartfiles -nodefaultlibs \
         -Wall -Wextra -Werror -I$(GEN)
DEPFLAGS = -MMD -MP

# The headers of the standard C library, for it and for the applications.
# GCC could make its loops into calls of its own functions (strlen() of
# strlen()).
CLIB_CFLAGS := -nostdinc -isystem $(shell $(CC) -print-file-name=include) -Iclib/include
$(CLIB_OBJECTS) $(APP_OBJECTS): CFLAGS += $(CLIB_CFLAGS)
$(CLIB_OBJECTS): CFLAGS += -fno-tree-loop-distribute-patterns

LD = i686-linux-gnu-ld
AR = i686-linux-gnu-ar
LDFLAGS = -T link.ld -melf_i386 -z noexecstack

AS = nasm
ASFLAGS = -f elf32

.PHONY: all apps iso img run run-iso run-img clean

all: $(KERNEL)

$(KERNEL): $(OBJECTS) link.ld
	$(LD) $(LDFLAGS) $(OBJECTS) -o $@

$(USER_ARCHIVE): $(USER_ARCHIVE_OBJECTS)
	rm -f $@
	$(AR) rcs $@ $^

$(CLIB): $(CLIB_OBJECTS) $(BUILD)/libc/builtins.o
	rm -f $@
	$(AR) rcs $@ $^

$(SHELL_ELF): $(SHELL_OBJECTS) $(USER_LIBRARY) user/user.ld
	@mkdir -p $(@D)
	$(LD) $(USER_LDFLAGS) $(SHELL_OBJECTS) $(USER_LIBRARY) -o $@

# An application of the objects of its directory in src/apps
app_objects = $(addprefix $(BUILD)/,$(patsubst %.c,%.o,$(wildcard apps/$(1)/*.c)))
.SECONDEXPANSION:
$(BUILD)/apps/%.elf: $$(call app_objects,$$*) $(APP_LIBRARY) user/user.ld
	@mkdir -p $(@D)
	$(LD) $(USER_LDFLAGS) $(filter %.o,$^) --start-group $(filter %.a,$^) --end-group -o $@

apps: $(SHELL_ELF) $(APP_FILES) $(CLIB)

$(FONT_DATA): ../tools/fontgen.py $(FONT_FILES)
	mkdir -p $(GEN)
	python3 ../tools/fontgen.py data/fonts $@

# GRUB 2 for BIOS PCs, from the host (the grub-pc-bin package of Debian).
# E93.iso and E93.img have the same menu, grub.cfg.
GRUB2_DIRECTORY ?= /usr/lib/grub/i386-pc
GRUB2_MKIMAGE ?= grub-mkimage
GRUB2_COMMON_MODULES = biosdisk normal configfile multiboot boot echo

# The CD: GRUB 2's El Torito boot image (cdboot.img and core.img) with the
# modules to read the CD. Its first sector is GRUB 2's boot_hybrid.img
# with a partition table, which loads the same core.img from the image
# when it is written to a USB stick or a hard disk as it is (Rufus's DD
# mode); xorriso writes where the core is into both (--grub2-boot-info).
# The GRUB 2 modules are also copied to /boot/grub/i386-pc, as on CDs
# made with grub-mkrescue, for tools that install GRUB 2 again from them
# (Rufus's ISO mode). The prefix has no device: it is the CD, or the disk
# that the image is written to.
GRUB2_ELTORITO = $(GEN)/grub2_eltorito.img
GRUB2_ELTORITO_MODULES = $(GRUB2_COMMON_MODULES) iso9660

$(GRUB2_ELTORITO): Makefile
	mkdir -p $(GEN)
	$(GRUB2_MKIMAGE) -O i386-pc-eltorito -d $(GRUB2_DIRECTORY) -o $@ -p /boot/grub $(GRUB2_ELTORITO_MODULES)

$(ISO): $(KERNEL) $(SHELL_ELF) $(APP_FILES) $(CLIB) $(RAMDISK) grub.cfg $(GRUB2_ELTORITO) data/pci.ids ../LICENSE ../LICENSE.GPLv3 ../LICENSE.BSD-3-Clause ../LICENSE.CC0-1.0
	rm -rf $(ISO_DIRECTORY)
	mkdir -p $(ISO_DIRECTORY)/boot/grub/i386-pc $(ISO_DIRECTORY)/docs $(ISO_DIRECTORY)/etc $(ISO_DIRECTORY)/apps \
	    $(ISO_DIRECTORY)/lib
	cp $(KERNEL) $(ISO_DIRECTORY)/boot/E93.elf
	cp $(RAMDISK) $(ISO_DIRECTORY)/boot/ramdisk.img
	cp grub.cfg $(ISO_DIRECTORY)/boot/grub/grub.cfg
	cp $(GRUB2_ELTORITO) $(ISO_DIRECTORY)/boot/grub/i386-pc/eltorito.img
	cp $(GRUB2_DIRECTORY)/*.mod $(GRUB2_DIRECTORY)/*.lst $(ISO_DIRECTORY)/boot/grub/i386-pc/
	cp data/pci.ids $(ISO_DIRECTORY)/etc/pci.ids
	cp $(SHELL_ELF) $(APP_FILES) $(ISO_DIRECTORY)/apps/
	cp $(CLIB) $(ISO_DIRECTORY)/lib/E93CLIB.a
	cp ../LICENSE $(ISO_DIRECTORY)/docs/license.txt
	cp ../LICENSE.GPLv3 $(ISO_DIRECTORY)/docs/gplv3.txt
	cp ../LICENSE.BSD-3-Clause $(ISO_DIRECTORY)/docs/bsd3.txt
	cp ../LICENSE.CC0-1.0 $(ISO_DIRECTORY)/docs/cc0.txt
	xorriso -as mkisofs -R -b boot/grub/i386-pc/eltorito.img -no-emul-boot -boot-load-size 4 -boot-info-table \
	    --grub2-boot-info --grub2-mbr $(GRUB2_DIRECTORY)/boot_hybrid.img --protective-msdos-label -o $@ $(ISO_DIRECTORY)/

iso: $(ISO)

# The writable RAM disk, /boot/ramdisk.img on both images: an empty 64 MB
# FAT16 volume without a partition table, which the RAM disk entries of
# grub.cfg load as a module (RAMDISK.IMG). E93 gives it Z: and writes it in memory; the file on the
# image is not changed. The computer needs more than 64 MB of RAM for it.
RAMDISK_KB = 65536

$(RAMDISK): Makefile
	rm -f $@
	$(MKFS_FAT) -C -F 16 -n RAMDISK -i E9300002 $@ $(RAMDISK_KB) > /dev/null

# The hard disk image, E93.img: a 1 GB disk with GRUB 2 and one FAT32
# partition with E93, the RAM disk, the shell and the applications, the
# standard C library (/lib/E93CLIB.a), the
# GRUB 2 menu (grub.cfg), pci.ids and the license files. It boots from a
# hard disk or a USB stick that it is written to as it is. tools/mkimg.py
# writes the MBR and GRUB 2's core.img and makes the file as large as the
# disk without writing its empty sectors (a sparse file); mkfs.fat and
# mtools then make the partition in the image itself.
# GRUB 2 and all its modules are in core.img, so the partition needs no
# GRUB 2 files other than the menu. "(,msdos1)" is the first partition of
# the disk that GRUB 2 was started from.
GRUB2_MODULES = $(GRUB2_COMMON_MODULES) part_msdos fat
GRUB2_CORE = $(GEN)/grub2_core.img
MKFS_FAT ?= $(firstword $(shell PATH="$$PATH:/sbin:/usr/sbin" command -v mkfs.fat) mkfs.fat)
# The partition starts at 1 MB and ends at the end of the 1 GB disk
IMG_START = 2048
IMG_SECTORS = 2097152
IMG_PARTITION_KB = $(shell echo $$((($(IMG_SECTORS) - $(IMG_START)) / 2)))
# mtools reaches the partition at its byte offset in the image
IMG_VOLUME = $(IMG)@@$(shell echo $$(($(IMG_START) * 512)))
MTOOLS = MTOOLS_SKIP_CHECK=1

$(GRUB2_CORE): Makefile
	mkdir -p $(GEN)
	$(GRUB2_MKIMAGE) -O i386-pc -d $(GRUB2_DIRECTORY) -o $@ -p '(,msdos1)/boot/grub' $(GRUB2_MODULES)

$(IMG): $(KERNEL) $(SHELL_ELF) $(APP_FILES) $(CLIB) $(RAMDISK) $(GRUB2_CORE) ../tools/mkimg.py grub.cfg data/pci.ids ../LICENSE ../LICENSE.GPLv3 ../LICENSE.BSD-3-Clause ../LICENSE.CC0-1.0
	rm -f $@
	python3 ../tools/mkimg.py $(GRUB2_DIRECTORY)/boot.img $(GRUB2_CORE) $(IMG_START) $(IMG_SECTORS) $@
	$(MKFS_FAT) -F 32 -n E93 -i E9300001 -h $(IMG_START) --offset=$(IMG_START) $@ $(IMG_PARTITION_KB) > /dev/null
	$(MTOOLS) mmd -i $(IMG_VOLUME) ::/boot ::/boot/grub ::/docs ::/etc ::/apps ::/lib
	$(MTOOLS) mcopy -i $(IMG_VOLUME) $(KERNEL) ::/boot/E93.elf
	$(MTOOLS) mcopy -i $(IMG_VOLUME) $(RAMDISK) ::/boot/ramdisk.img
	$(MTOOLS) mcopy -i $(IMG_VOLUME) grub.cfg ::/boot/grub/grub.cfg
	$(MTOOLS) mcopy -i $(IMG_VOLUME) data/pci.ids ::/etc/pci.ids
	$(MTOOLS) mcopy -i $(IMG_VOLUME) $(SHELL_ELF) $(APP_FILES) ::/apps/
	$(MTOOLS) mcopy -i $(IMG_VOLUME) $(CLIB) ::/lib/E93CLIB.a
	$(MTOOLS) mcopy -i $(IMG_VOLUME) ../LICENSE ::/docs/license.txt
	$(MTOOLS) mcopy -i $(IMG_VOLUME) ../LICENSE.GPLv3 ::/docs/gplv3.txt
	$(MTOOLS) mcopy -i $(IMG_VOLUME) ../LICENSE.BSD-3-Clause ::/docs/bsd3.txt
	$(MTOOLS) mcopy -i $(IMG_VOLUME) ../LICENSE.CC0-1.0 ::/docs/cc0.txt

img: $(IMG)

# QEMU with the PC speaker and a Sound Blaster 16 on the host's sound card,
# in an SDL window. Under Wayland the window is opened through XWayland
# (X11): on Wayland it can lose the keyboard focus when E93 changes the
# video mode and the window is resized.
QEMU = qemu-system-i386 -display gtk -audiodev alsa,id=default -machine pcspk-audiodev=default \
       -device sb16,audiodev=default

# make run boots the CD image; run-iso is the same
run: iso
	$(QEMU) -cdrom $(ISO) -boot d

run-iso: run

run-img: img
	$(QEMU) -drive file=$(IMG),format=raw,if=ide,index=0 -boot c

$(BUILD)/%.o: %.c
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(DEPFLAGS) -c $< -o $@

$(BUILD)/%.o: %.asm
	@mkdir -p $(@D)
	$(AS) $(ASFLAGS) $< -o $@

# The font data includes drivers/font.h of the sources
$(FONT_DATA:.c=.o): $(FONT_DATA)
	$(CC) $(CFLAGS) -I. $(DEPFLAGS) -c $< -o $@

# The whole build directory, with the objects of deleted sources
clean:
	rm -rf $(BUILD)

-include $(DEPS)
