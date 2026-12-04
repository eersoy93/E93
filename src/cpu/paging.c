/* DESCRIPTION: E93 Paging Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "paging.h"

#include <stddef.h>

#include "../libc/memory.h"

// The entries of a page directory or a page table
#define ENTRY_COUNT 1024

// The bits of an entry; bits 12-31 are the address of the page table or
// the frame
#define ENTRY_PRESENT  0x001
#define ENTRY_WRITABLE 0x002
#define ENTRY_USER     0x004
#define ENTRY_ADDRESS  0xFFFFF000

// What one entry of a page directory covers
#define TABLE_SPAN (ENTRY_COUNT * PAGE_SIZE)

// The entry of the programs' page table in a page directory
#define USER_DIRECTORY_INDEX (USER_BASE / TABLE_SPAN)

_Static_assert(USER_BASE % TABLE_SPAN == 0 && USER_SPACE_SIZE == TABLE_SPAN,
               "The programs' memory is one page table");

// CR0: paging on
#define CR0_PG 0x80000000

// The kernel's page directory, whose entries the address spaces of the
// programs copy; NULL until paging_init()
static uint32_t * kernel_directory = NULL;

// The frames that were given back, in a list through their first word
static uint32_t free_frames = 0;

static uint32_t * entries_at(uint32_t address)
{
    return (uint32_t *) (uintptr_t) (address & ENTRY_ADDRESS);
}

// A zeroed frame: one that was given back, or a new one from the heap; 0
// if there is none
static uint32_t frame_get(void)
{
    uint32_t frame = free_frames;

    if (frame != 0)
    {
        free_frames = *entries_at(frame);
    }
    else
    {
        frame = kmalloc(PAGE_SIZE, 1, NULL);

        if (frame == 0)
        {
            return 0;
        }
    }

    uint32_t * words = entries_at(frame);

    for (uint32_t i = 0; i < ENTRY_COUNT; i++)
    {
        words[i] = 0;
    }

    return frame;
}

static void frame_put(uint32_t frame)
{
    *entries_at(frame) = free_frames;
    free_frames = frame;
}

// A page table that maps the 4 MB of the directory entry at the same
// addresses, for the kernel; returns the directory entry, or 0
static uint32_t identity_table(uint32_t index)
{
    uint32_t table = frame_get();

    if (table == 0)
    {
        return 0;
    }

    uint32_t * entries = entries_at(table);
    uint32_t start = index * TABLE_SPAN;

    for (uint32_t i = 0; i < ENTRY_COUNT; i++)
    {
        entries[i] = (start + i * PAGE_SIZE) | ENTRY_PRESENT | ENTRY_WRITABLE;
    }

    return table | ENTRY_PRESENT | ENTRY_WRITABLE;
}

boolean paging_init(void)
{
    // The kernel's mapping must not reach the programs' memory
    if (memory_heap_end > USER_BASE)
    {
        memory_heap_end = USER_BASE;
    }

    uint32_t directory = frame_get();

    if (directory == 0)
    {
        return FALSE;
    }

    uint32_t * entries = entries_at(directory);

    // The RAM up to the end of the heap, where the page tables and the
    // frames come from: the page fault handler could not map it
    uint32_t end_index = (memory_heap_end + TABLE_SPAN - 1) / TABLE_SPAN;

    for (uint32_t i = 0; i < end_index; i++)
    {
        entries[i] = identity_table(i);

        if (entries[i] == 0)
        {
            return FALSE;
        }
    }

    kernel_directory = entries;

    // The code runs at the same addresses with paging, and the jump empties
    // the prefetch queue of the older CPUs
    asm volatile("movl %0, %%cr3\n\t"
                 "movl %%cr0, %%eax\n\t"
                 "orl %1, %%eax\n\t"
                 "movl %%eax, %%cr0\n\t"
                 "jmp 1f\n"
                 "1:"
                 : : "r" (directory), "i" (CR0_PG) : "eax", "memory");

    return TRUE;
}

boolean paging_enabled(void)
{
    return kernel_directory != NULL;
}

uint32_t paging_kernel_directory(void)
{
    return (uint32_t) (uintptr_t) kernel_directory;
}

uint32_t paging_create_space(uint32_t size)
{
    uint32_t pages = (size + PAGE_SIZE - 1) / PAGE_SIZE;

    if (size > USER_SPACE_SIZE)
    {
        return 0;
    }

    uint32_t directory = frame_get();
    uint32_t table = (directory != 0) ? frame_get() : 0;

    if (table == 0)
    {
        if (directory != 0)
        {
            frame_put(directory);
        }

        return 0;
    }

    uint32_t * directory_entries = entries_at(directory);
    uint32_t * table_entries = entries_at(table);

    for (uint32_t i = 0; i < ENTRY_COUNT; i++)
    {
        directory_entries[i] = kernel_directory[i];
    }

    directory_entries[USER_DIRECTORY_INDEX] = table | ENTRY_PRESENT | ENTRY_WRITABLE | ENTRY_USER;

    for (uint32_t i = 0; i < pages; i++)
    {
        uint32_t frame = frame_get();

        if (frame == 0)
        {
            paging_free_space(directory);
            return 0;
        }

        table_entries[i] = frame | ENTRY_PRESENT | ENTRY_WRITABLE | ENTRY_USER;
    }

    return directory;
}

void paging_free_space(uint32_t directory)
{
    uint32_t * directory_entries = entries_at(directory);
    uint32_t table = directory_entries[USER_DIRECTORY_INDEX];
    uint32_t * table_entries = entries_at(table);

    for (uint32_t i = 0; i < ENTRY_COUNT; i++)
    {
        if (table_entries[i] & ENTRY_PRESENT)
        {
            frame_put(table_entries[i]);
        }
    }

    frame_put(table);
    frame_put(directory);
}

uint32_t paging_current_directory(void)
{
    uint32_t directory;

    asm volatile("movl %%cr3, %0" : "=r" (directory));
    return directory & ENTRY_ADDRESS;
}

void paging_switch(uint32_t directory)
{
    if (directory != paging_current_directory())
    {
        asm volatile("movl %0, %%cr3" : : "r" (directory) : "memory");
    }
}

boolean paging_kernel_fault(uint32_t address)
{
    if (kernel_directory == NULL || (address >= USER_BASE && address - USER_BASE < USER_SPACE_SIZE))
    {
        return FALSE;
    }

    uint32_t index = address / TABLE_SPAN;
    uint32_t * directory = entries_at(paging_current_directory());

    // A page of a mapped table: the fault has another cause
    if (directory[index] & ENTRY_PRESENT)
    {
        return FALSE;
    }

    // The table is made once, in the kernel's directory, and the other
    // directories take it from there when they need it
    if (!(kernel_directory[index] & ENTRY_PRESENT))
    {
        uint32_t entry = identity_table(index);

        if (entry == 0)
        {
            return FALSE;
        }

        kernel_directory[index] = entry;
    }

    directory[index] = kernel_directory[index];
    return TRUE;
}

uint32_t paging_fault_address(void)
{
    uint32_t address;

    asm volatile("movl %%cr2, %0" : "=r" (address));
    return address;
}
