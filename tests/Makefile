# Unit tests for the E93 C library, the fonts and the file systems,
# built and run on the host. The ISO 9660 tests read the ISO image, so build
# it first. test_fs.py runs the block device layer, the partition code and
# the FAT, exFAT and FATX drivers (with fs_tool) on disk images that it
# makes with mkfs.fat, mtools, sfdisk, mkfs.exfat and the Python tools here
# (FATX and XTAF with fatx_image.py).
# test_cd.py does the same for the CD-ROM file systems, with genisoimage,
# xorriso and udf_image.py.
# "make sanitize" builds the C tests with AddressSanitizer and
# UndefinedBehaviorSanitizer and runs them all once more.

CC ?= gcc

# The kernel's string functions use the same names as the host C library
# (strlen, strcmp, ...), so they are renamed with an e93_ prefix here.
RENAMES = -Dstrlen=e93_strlen -Dstrcat=e93_strcat -Dstrcmp=e93_strcmp \
          -Dstrstr=e93_strstr -Datoi=e93_atoi -Dreverse=e93_reverse \
          -Dappend=e93_append -Dbackspace=e93_backspace

BASE_CFLAGS = -std=gnu11 -O2 -fno-builtin -Wall -Wextra -Werror
CFLAGS = $(BASE_CFLAGS) $(RENAMES)

# kmalloc() casts the kernel_end address to a 32-bit integer
MEMORY_CFLAGS = -Wno-pointer-to-int-cast

SRC = ../src

# The CD-ROM file systems
CD_SOURCES = $(SRC)/fs/cd_cache.c $(SRC)/fs/rock_ridge.c $(SRC)/fs/iso9660.c $(SRC)/fs/iso9660_vfs.c \
             $(SRC)/fs/udf.c $(SRC)/fs/cd_volume.c
CD_HEADERS = $(SRC)/drivers/cdrom.h $(SRC)/fs/cd_cache.h $(SRC)/fs/rock_ridge.h $(SRC)/fs/iso9660.h \
             $(SRC)/fs/iso9660_vfs.h $(SRC)/fs/udf.h $(SRC)/fs/cd_volume.h

# The file system code, which the kernel and these tests share
FS_SOURCES = $(SRC)/drivers/block.c $(SRC)/fs/partition.c $(SRC)/fs/vfs.c $(SRC)/fs/fat.c $(SRC)/fs/exfat.c \
             $(SRC)/fs/fatx.c $(SRC)/fs/fs_name.c $(SRC)/fs/path.c $(SRC)/libc/utf8.c $(CD_SOURCES)
FS_HEADERS = $(SRC)/drivers/block.h $(SRC)/fs/partition.h $(SRC)/fs/vfs.h $(SRC)/fs/fs_state.h \
             $(SRC)/fs/fs_bytes.h $(SRC)/fs/fs_name.h $(SRC)/fs/path.h $(SRC)/libc/utf8.h $(CD_HEADERS)
ISO_SOURCES = $(SRC)/libc/pci_ids.c $(SRC)/libc/memory.c

SANITIZE_FLAGS = -std=gnu11 -O1 -g -fno-builtin -fno-omit-frame-pointer -fsanitize=address,undefined \
                 -fno-sanitize-recover=all -Wall -Wextra -Werror $(MEMORY_CFLAGS)

.PHONY: all test sanitize clean

all: test

test: test_libc test_font test_iso9660 fs_tool
	./test_libc
	./test_font $(SRC)/data/fonts
	./test_iso9660 $(SRC)/E93.iso $(SRC)/data/pci.ids
	python3 test_fs.py ./fs_tool
	python3 test_cd.py ./fs_tool

# Reads the disk images that test_fs.py makes
fs_tool: fs_tool.c $(FS_SOURCES) $(FS_HEADERS)
	$(CC) $(BASE_CFLAGS) fs_tool.c $(FS_SOURCES) -o $@

sanitize: test_libc_sanitized test_iso9660_sanitized fs_tool_sanitized
	./test_libc_sanitized
	./test_iso9660_sanitized $(SRC)/E93.iso $(SRC)/data/pci.ids
	python3 test_fs.py ./fs_tool_sanitized
	python3 test_cd.py ./fs_tool_sanitized

fs_tool_sanitized: fs_tool.c $(FS_SOURCES) $(FS_HEADERS)
	$(CC) $(SANITIZE_FLAGS) fs_tool.c $(FS_SOURCES) -o $@

test_iso9660_sanitized: test_iso9660.c $(ISO_SOURCES) $(FS_SOURCES) $(FS_HEADERS)
	$(CC) $(SANITIZE_FLAGS) test_iso9660.c $(ISO_SOURCES) $(FS_SOURCES) -o $@

test_libc_sanitized: test_libc.c
	$(CC) $(SANITIZE_FLAGS) $(RENAMES) test_libc.c $(SRC)/libc/string.c $(SRC)/libc/memory.c \
	    $(SRC)/libc/memory_map.c $(SRC)/fs/path.c $(SRC)/libc/utf8.c $(SRC)/libc/shell_history.c $(SRC)/libc/line_edit.c \
	    $(SRC)/libc/switches.c $(SRC)/cpu/cpu_decode.c $(SRC)/drivers/isa_decode.c $(SRC)/drivers/isapnp.c \
	    $(SRC)/drivers/pci_decode.c $(SRC)/drivers/ata_identify.c $(SRC)/drivers/floppy_decode.c \
	    $(SRC)/drivers/sb16_decode.c $(SRC)/drivers/video_decode.c -o $@

test_libc: test_libc.c string.o memory.o memory_map.o path.o utf8.o shell_history.o line_edit.o switches.o cpu_decode.o \
           isa_decode.o isapnp.o pci_decode.o ata_identify.o floppy_decode.o sb16_decode.o video_decode.o
	$(CC) $(CFLAGS) $^ -o $@

# Uses the host C library, like test_iso9660
test_font: test_font.c font.o font_data.o
	$(CC) $(BASE_CFLAGS) $^ -o $@

# Uses the host C library (strcmp, memcmp, ...) for its checks, so it is
# compiled without the renames
test_iso9660: test_iso9660.c pci_ids.o memory.o $(FS_SOURCES) $(FS_HEADERS)
	$(CC) $(BASE_CFLAGS) test_iso9660.c pci_ids.o memory.o $(FS_SOURCES) -o $@

pci_ids.o: $(SRC)/libc/pci_ids.c $(SRC)/libc/pci_ids.h $(SRC)/fs/iso9660.h
	$(CC) $(CFLAGS) -c $< -o $@

path.o: $(SRC)/fs/path.c $(SRC)/fs/path.h
	$(CC) $(CFLAGS) -c $< -o $@

string.o: $(SRC)/libc/string.c $(SRC)/libc/string.h
	$(CC) $(CFLAGS) -c $< -o $@

shell_history.o: $(SRC)/libc/shell_history.c $(SRC)/libc/shell_history.h $(SRC)/libc/string.h
	$(CC) $(CFLAGS) -c $< -o $@

line_edit.o: $(SRC)/libc/line_edit.c $(SRC)/libc/line_edit.h $(SRC)/libc/io.h
	$(CC) $(CFLAGS) -c $< -o $@

switches.o: $(SRC)/libc/switches.c $(SRC)/libc/switches.h
	$(CC) $(CFLAGS) -c $< -o $@

cpu_decode.o: $(SRC)/cpu/cpu_decode.c $(SRC)/cpu/cpu_decode.h
	$(CC) $(CFLAGS) -c $< -o $@

isa_decode.o: $(SRC)/drivers/isa_decode.c $(SRC)/drivers/isa_decode.h
	$(CC) $(CFLAGS) -c $< -o $@

sb16_decode.o: $(SRC)/drivers/sb16_decode.c $(SRC)/drivers/sb16_decode.h
	$(CC) $(CFLAGS) -c $< -o $@

floppy_decode.o: $(SRC)/drivers/floppy_decode.c $(SRC)/drivers/floppy_decode.h $(SRC)/drivers/block.h
	$(CC) $(CFLAGS) -c $< -o $@

ata_identify.o: $(SRC)/drivers/ata_identify.c $(SRC)/drivers/ata_identify.h $(SRC)/libc/memory_map.h
	$(CC) $(CFLAGS) -c $< -o $@

video_decode.o: $(SRC)/drivers/video_decode.c $(SRC)/drivers/video_decode.h
	$(CC) $(CFLAGS) -c $< -o $@

pci_decode.o: $(SRC)/drivers/pci_decode.c $(SRC)/drivers/pci_decode.h
	$(CC) $(CFLAGS) -c $< -o $@

isapnp.o: $(SRC)/drivers/isapnp.c $(SRC)/drivers/isapnp.h $(SRC)/drivers/isa_decode.h
	$(CC) $(CFLAGS) -c $< -o $@

utf8.o: $(SRC)/libc/utf8.c $(SRC)/libc/utf8.h
	$(CC) $(CFLAGS) -c $< -o $@

font.o: $(SRC)/drivers/font.c $(SRC)/drivers/font.h
	$(CC) $(CFLAGS) -c $< -o $@

font_data.o: $(SRC)/gen/font_data.c $(SRC)/drivers/font.h
	$(CC) $(CFLAGS) -c $< -o $@

# Made by the kernel build from the .hex fonts
$(SRC)/gen/font_data.c: ../tools/fontgen.py $(wildcard $(SRC)/data/fonts/*.hex)
	$(MAKE) -C $(SRC) gen/font_data.c

memory_map.o: $(SRC)/libc/memory_map.c $(SRC)/libc/memory_map.h $(SRC)/libc/string.h
	$(CC) $(CFLAGS) -c $< -o $@

memory.o: $(SRC)/libc/memory.c $(SRC)/libc/memory.h
	$(CC) $(CFLAGS) $(MEMORY_CFLAGS) -c $< -o $@

clean:
	rm -f test_libc test_font test_iso9660 fs_tool *_sanitized *.o
	rm -rf __pycache__
