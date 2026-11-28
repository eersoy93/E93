# Unit tests for the E93 C library, the fonts and the ISO 9660 file system,
# built and run on the host. The ISO 9660 tests read the ISO image, so build
# it first.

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

.PHONY: all test clean

all: test

test: test_libc test_font test_iso9660
	./test_libc
	./test_font $(SRC)/data/fonts
	./test_iso9660 $(SRC)/E93.iso $(SRC)/data/pci.ids

test_libc: test_libc.c string.o memory.o path.o utf8.o shell_history.o
	$(CC) $(CFLAGS) $^ -o $@

# Uses the host C library, like test_iso9660
test_font: test_font.c font.o font_data.o
	$(CC) $(BASE_CFLAGS) $^ -o $@

# Uses the host C library (strcmp, memcmp, ...) for its checks, so it is
# compiled without the renames
test_iso9660: test_iso9660.c iso9660.o pci_ids.o memory.o
	$(CC) $(BASE_CFLAGS) $^ -o $@

iso9660.o: $(SRC)/fs/iso9660.c $(SRC)/fs/iso9660.h $(SRC)/drivers/cdrom.h
	$(CC) $(CFLAGS) -c $< -o $@

pci_ids.o: $(SRC)/libc/pci_ids.c $(SRC)/libc/pci_ids.h $(SRC)/fs/iso9660.h
	$(CC) $(CFLAGS) -c $< -o $@

path.o: $(SRC)/fs/path.c $(SRC)/fs/path.h
	$(CC) $(CFLAGS) -c $< -o $@

string.o: $(SRC)/libc/string.c $(SRC)/libc/string.h
	$(CC) $(CFLAGS) -c $< -o $@

shell_history.o: $(SRC)/libc/shell_history.c $(SRC)/libc/shell_history.h $(SRC)/libc/string.h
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

memory.o: $(SRC)/libc/memory.c $(SRC)/libc/memory.h
	$(CC) $(CFLAGS) $(MEMORY_CFLAGS) -c $< -o $@

clean:
	rm -f test_libc test_font test_iso9660 *.o
