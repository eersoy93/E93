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

.PHONY: all iso run test clean

all: E93.elf

E93.elf: $(OBJECTS) link.ld
	$(LD) $(LDFLAGS) $(OBJECTS) -o $@

$(FONT_DATA): ../tools/fontgen.py $(FONT_FILES)
	mkdir -p gen
	python3 ../tools/fontgen.py data/fonts $@

# The first sector of the ISO image, so that it also boots from a USB stick
# or a hard disk that it is written to as it is (boot/hybrid_mbr.asm)
HYBRID_MBR = gen/hybrid_mbr.bin

$(HYBRID_MBR): boot/hybrid_mbr.asm
	mkdir -p gen
	$(AS) -f bin $< -o $@

E93.iso: E93.elf menu.lst $(HYBRID_MBR) ../bin/stage2_eltorito data/pci.ids ../LICENSE ../LICENSE.GPLv2 ../LICENSE.BSD-3-Clause ../LICENSE.CC0-1.0
	rm -rf iso/
	mkdir -p iso/boot/grub iso/docs iso/etc
	cp E93.elf iso/boot/E93.elf
	cp menu.lst iso/boot/grub/menu.lst
	cp ../bin/stage2_eltorito iso/boot/grub/stage2_eltorito
	cp data/pci.ids iso/etc/pci.ids
	cp ../LICENSE iso/docs/license.txt
	cp ../LICENSE.GPLv2 iso/docs/gplv2.txt
	cp ../LICENSE.BSD-3-Clause iso/docs/bsd3.txt
	cp ../LICENSE.CC0-1.0 iso/docs/cc0.txt
	printf 'Hello from the E93 CD-ROM!\n' > iso/boot/test.txt
	printf 'Unicode: \303\247\304\237\304\261\303\266\305\237\303\274 \303\207\304\236\304\260\303\226\305\236\303\234 \342\202\254\n' > iso/boot/unicode.txt
	xorriso -as mkisofs -R -b boot/grub/stage2_eltorito -no-emul-boot -boot-load-size 4 -boot-info-table \
	    -G $(HYBRID_MBR) --protective-msdos-label -o $@ iso/

iso: E93.iso

run: iso
	qemu-system-i386 -cdrom E93.iso -audiodev alsa,id=default -machine pcspk-audiodev=default

test: iso
	$(MAKE) -C ../tests
	python3 ../tests/boot_test.py E93.iso

%.o: %.c
	$(CC) $(CFLAGS) $(DEPFLAGS) -c $< -o $@

%.o: %.asm
	$(AS) $(ASFLAGS) $< -o $@

# Also removes objects of deleted sources
clean:
	rm -rf */*.o */*.d E93.elf E93.iso iso/ gen/

-include $(DEPS)
