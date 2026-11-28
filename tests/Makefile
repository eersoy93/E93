# Unit tests for the E93 C library, built and run on the host.

CC ?= gcc

# The kernel's string functions use the same names as the host C library
# (strlen, strcmp, ...), so they are renamed with an e93_ prefix here.
RENAMES = -Dstrlen=e93_strlen -Dstrcat=e93_strcat -Dstrcmp=e93_strcmp \
          -Dstrstr=e93_strstr -Datoi=e93_atoi -Dreverse=e93_reverse \
          -Dappend=e93_append -Dbackspace=e93_backspace

CFLAGS = -std=gnu11 -O2 -fno-builtin -Wall -Wextra -Werror $(RENAMES)

# kmalloc() casts the kernel_end address to a 32-bit integer
MEMORY_CFLAGS = -Wno-pointer-to-int-cast

SRC = ../src

.PHONY: all test clean

all: test

test: test_libc
	./test_libc

test_libc: test_libc.c string.o memory.o
	$(CC) $(CFLAGS) $^ -o $@

string.o: $(SRC)/libc/string.c $(SRC)/libc/string.h
	$(CC) $(CFLAGS) -c $< -o $@

memory.o: $(SRC)/libc/memory.c $(SRC)/libc/memory.h
	$(CC) $(CFLAGS) $(MEMORY_CFLAGS) -c $< -o $@

clean:
	rm -f test_libc *.o
