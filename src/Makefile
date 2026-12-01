SOURCES_ASM = $(wildcard cpu/*.asm shell/*.asm)
SOURCES_C = $(wildcard cpu/*.c drivers/*.c fs/*.c shell/*.c libc/*.c)
# The font data is made from src/data/fonts by tools/fontgen.py
FONT_DATA = gen/font_data.c
FONT_FILES = $(wildcard data/fonts/*.hex)
OBJECTS = $(SOURCES_ASM:.asm=.o) $(SOURCES_C:.c=.o) $(FONT_DATA:.c=.o)
DEPS = $(SOURCES_C:.c=.d) $(FONT_DATA:.c=.d)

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
GIT_HASH_HEADER = gen/git_hash.h
GIT_HASH_LINE = \#define E93_GIT_HASH "$(GIT_HASH)"
ifneq ($(MAKECMDGOALS),clean)
$(shell mkdir -p gen; echo '$(GIT_HASH_LINE)' | cmp -s - $(GIT_HASH_HEADER) || echo '$(GIT_HASH_LINE)' > $(GIT_HASH_HEADER))
endif

CC = i686-linux-gnu-gcc
# The cross compiler targets i686 by default and emits CMOV instructions,
# which pre-i686 CPUs (386, 486, Pentium, AMD K5/K6, ...) do not have.
CFLAGS = -m32 -march=i386 -O2 -ffreestanding -fno-pie -fno-builtin -fno-stack-protector \
         -fno-asynchronous-unwind-tables -nostdlib -nostartfiles -nodefaultlibs \
         -Wall -Wextra -Werror
DEPFLAGS = -MMD -MP

LD = i686-linux-gnu-ld
LDFLAGS = -T link.ld -melf_i386 -z noexecstack

AS = nasm
ASFLAGS = -f elf32

.PHONY: all iso img run run-iso run-img test clean

all: E93.elf

E93.elf: $(OBJECTS) link.ld
	$(LD) $(LDFLAGS) $(OBJECTS) -o $@

$(FONT_DATA): ../tools/fontgen.py $(FONT_FILES)
	mkdir -p gen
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
GRUB2_ELTORITO = gen/grub2_eltorito.img
GRUB2_ELTORITO_MODULES = $(GRUB2_COMMON_MODULES) iso9660

$(GRUB2_ELTORITO): Makefile
	mkdir -p gen
	$(GRUB2_MKIMAGE) -O i386-pc-eltorito -d $(GRUB2_DIRECTORY) -o $@ -p /boot/grub $(GRUB2_ELTORITO_MODULES)

E93.iso: E93.elf grub.cfg $(GRUB2_ELTORITO) data/pci.ids ../LICENSE ../LICENSE.GPLv3 ../LICENSE.BSD-3-Clause ../LICENSE.CC0-1.0
	rm -rf iso/
	mkdir -p iso/boot/grub/i386-pc iso/docs iso/etc
	cp E93.elf iso/boot/E93.elf
	cp grub.cfg iso/boot/grub/grub.cfg
	cp $(GRUB2_ELTORITO) iso/boot/grub/i386-pc/eltorito.img
	cp $(GRUB2_DIRECTORY)/*.mod $(GRUB2_DIRECTORY)/*.lst iso/boot/grub/i386-pc/
	cp data/pci.ids iso/etc/pci.ids
	cp ../LICENSE iso/docs/license.txt
	cp ../LICENSE.GPLv3 iso/docs/gplv3.txt
	cp ../LICENSE.BSD-3-Clause iso/docs/bsd3.txt
	cp ../LICENSE.CC0-1.0 iso/docs/cc0.txt
	printf 'Hello from the E93 CD-ROM!\n' > iso/boot/test.txt
	printf 'Unicode: \303\247\304\237\304\261\303\266\305\237\303\274 \303\207\304\236\304\260\303\226\305\236\303\234 \342\202\254\n' > iso/boot/unicode.txt
	xorriso -as mkisofs -R -b boot/grub/i386-pc/eltorito.img -no-emul-boot -boot-load-size 4 -boot-info-table \
	    --grub2-boot-info --grub2-mbr $(GRUB2_DIRECTORY)/boot_hybrid.img --protective-msdos-label -o $@ iso/

iso: E93.iso

# The hard disk image, E93.img: GRUB 2 and one FAT16 partition with E93,
# the GRUB 2 menu (grub.cfg), pci.ids and the license files. It boots from
# a hard disk or a USB stick that it is written to as it is (tools/mkimg.py).
# GRUB 2 and all its modules are in core.img, so the partition needs no
# GRUB 2 files other than the menu. "(,msdos1)" is the first partition of
# the disk that GRUB 2 was started from.
GRUB2_MODULES = $(GRUB2_COMMON_MODULES) part_msdos fat
GRUB2_CORE = gen/grub2_core.img
MKFS_FAT ?= $(firstword $(shell PATH="$$PATH:/sbin:/usr/sbin" command -v mkfs.fat) mkfs.fat)
# The partition starts at 1 MB and ends at 32 MB
IMG_START = 2048
IMG_PARTITION_KB = 31744
IMG_PARTITION = gen/img_partition.img

$(GRUB2_CORE): Makefile
	mkdir -p gen
	$(GRUB2_MKIMAGE) -O i386-pc -d $(GRUB2_DIRECTORY) -o $@ -p '(,msdos1)/boot/grub' $(GRUB2_MODULES)

$(IMG_PARTITION): E93.elf grub.cfg data/pci.ids ../LICENSE ../LICENSE.GPLv3 ../LICENSE.BSD-3-Clause ../LICENSE.CC0-1.0
	mkdir -p gen
	rm -f $@
	$(MKFS_FAT) -C -F 16 -n E93 -i E9300001 -h $(IMG_START) $@ $(IMG_PARTITION_KB) > /dev/null
	MTOOLS_SKIP_CHECK=1 mmd -i $@ ::/boot ::/boot/grub ::/docs ::/etc
	MTOOLS_SKIP_CHECK=1 mcopy -i $@ E93.elf ::/boot/E93.elf
	MTOOLS_SKIP_CHECK=1 mcopy -i $@ grub.cfg ::/boot/grub/grub.cfg
	MTOOLS_SKIP_CHECK=1 mcopy -i $@ data/pci.ids ::/etc/pci.ids
	MTOOLS_SKIP_CHECK=1 mcopy -i $@ ../LICENSE ::/docs/license.txt
	MTOOLS_SKIP_CHECK=1 mcopy -i $@ ../LICENSE.GPLv3 ::/docs/gplv3.txt
	MTOOLS_SKIP_CHECK=1 mcopy -i $@ ../LICENSE.BSD-3-Clause ::/docs/bsd3.txt
	MTOOLS_SKIP_CHECK=1 mcopy -i $@ ../LICENSE.CC0-1.0 ::/docs/cc0.txt

E93.img: $(IMG_PARTITION) $(GRUB2_CORE) ../tools/mkimg.py
	python3 ../tools/mkimg.py $(GRUB2_DIRECTORY)/boot.img $(GRUB2_CORE) $(IMG_PARTITION) $(IMG_START) $@

img: E93.img

# QEMU with the PC speaker and a Sound Blaster 16 on the host's sound card
QEMU = qemu-system-i386 -audiodev alsa,id=default -machine pcspk-audiodev=default -device sb16,audiodev=default

# Both images: the CD-ROM (D:), which is booted, and the hard disk (C:).
# What E93 writes to C: stays in E93.img until it is made again.
run: iso img
	$(QEMU) -cdrom E93.iso -drive file=E93.img,format=raw,if=ide,index=0 -boot order=dc

run-iso: iso
	$(QEMU) -cdrom E93.iso -boot d

run-img: img
	$(QEMU) -drive file=E93.img,format=raw,if=ide,index=0 -boot c

test: iso img
	$(MAKE) -C ../tests
	python3 ../tests/boot_test.py E93.iso E93.img

%.o: %.c
	$(CC) $(CFLAGS) $(DEPFLAGS) -c $< -o $@

%.o: %.asm
	$(AS) $(ASFLAGS) $< -o $@

# Also removes objects of deleted sources
clean:
	rm -rf */*.o */*.d E93.elf E93.iso E93.img iso/ gen/

-include $(DEPS)
