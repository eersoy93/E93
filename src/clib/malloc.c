/* DESCRIPTION: E93 Standard C Library Memory Allocation Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include <errno.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

// The heap is a static area of CLIB_HEAP_SIZE bytes, as a program cannot
// get more memory from the kernel. It is a row of blocks, each with its
// size and whether it is used before the memory that it gives; the free
// blocks next to each other are joined when one is freed and when malloc()
// looks for one, which takes the first that is large enough and splits it.

struct block
{
    size_t size;        // With this header; a multiple of ALIGNMENT
    size_t used;
};

#define ALIGNMENT 8
#define HEADER_SIZE sizeof(struct block)
#define SMALLEST_BLOCK (HEADER_SIZE + ALIGNMENT)

_Static_assert(HEADER_SIZE % ALIGNMENT == 0, "HEADER_SIZE");

static unsigned char heap[CLIB_HEAP_SIZE] __attribute__((aligned(ALIGNMENT)));
static int heap_ready = 0;

#define HEAP_END ((struct block *) (heap + sizeof(heap)))

static struct block * next_block(struct block * block)
{
    return (struct block *) ((unsigned char *) block + block->size);
}

// Joins the free blocks after the block to it
static void join_free(struct block * block)
{
    struct block * next = next_block(block);

    while (next < HEAP_END && !next->used)
    {
        block->size += next->size;
        next = next_block(block);
    }
}

// Makes a free block of what the block has after size bytes, if that is
// enough for one
static void split(struct block * block, size_t size)
{
    if (block->size - size >= SMALLEST_BLOCK)
    {
        struct block * rest = (struct block *) ((unsigned char *) block + size);
        rest->size = block->size - size;
        rest->used = 0;
        block->size = size;
        join_free(rest);
    }
}

// The size of the block for size bytes, or 0 if the heap cannot have it
static size_t block_size(size_t size)
{
    if (size > sizeof(heap) - HEADER_SIZE)
    {
        return 0;
    }

    if (size == 0)
    {
        size = 1;
    }

    return HEADER_SIZE + ((size + ALIGNMENT - 1) & ~(size_t) (ALIGNMENT - 1));
}

void * malloc(size_t size)
{
    size_t needed = block_size(size);

    if (!heap_ready)
    {
        struct block * first = (struct block *) heap;
        first->size = sizeof(heap);
        first->used = 0;
        heap_ready = 1;
    }

    if (needed != 0)
    {
        for (struct block * block = (struct block *) heap; block < HEAP_END; block = next_block(block))
        {
            if (block->used)
            {
                continue;
            }

            join_free(block);

            if (block->size >= needed)
            {
                block->used = 1;
                split(block, needed);
                return block + 1;
            }
        }
    }

    errno = ENOMEM;
    return NULL;
}

void * calloc(size_t count, size_t size)
{
    if (size != 0 && count > (size_t) -1 / size)
    {
        errno = ENOMEM;
        return NULL;
    }

    void * memory = malloc(count * size);

    if (memory != NULL)
    {
        memset(memory, 0, count * size);
    }

    return memory;
}

void free(void * memory)
{
    if (memory == NULL)
    {
        return;
    }

    struct block * block = (struct block *) memory - 1;
    block->used = 0;
    join_free(block);
}

void * realloc(void * memory, size_t size)
{
    if (memory == NULL)
    {
        return malloc(size);
    }

    size_t needed = block_size(size);

    if (needed == 0)
    {
        errno = ENOMEM;
        return NULL;
    }

    struct block * block = (struct block *) memory - 1;
    size_t old_size = block->size - HEADER_SIZE;

    // Larger in its place with the free blocks after it, or smaller
    join_free(block);

    if (block->size >= needed)
    {
        split(block, needed);
        return memory;
    }

    void * moved = malloc(size);

    if (moved != NULL)
    {
        memcpy(moved, memory, old_size);
        free(memory);
    }

    return moved;
}
