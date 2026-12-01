ENTRY(kernel_entry)

/* One program header for each kind of access, so that no segment is
   writable and executable at the same time */
PHDRS
{
    text PT_LOAD FLAGS(5);      /* Read and execute */
    rodata PT_LOAD FLAGS(4);    /* Read only */
    data PT_LOAD FLAGS(6);      /* Read and write */
}

SECTIONS
{
    /* Load the kernel at 1 MB */
    . = 0x00100000;
    kernel_start = .;

    /* Place the Multiboot header at the very beginning */
    .multiboot ALIGN(4) : {
        KEEP(*(.multiboot))
    } :text

    /* Include the .text section */
    .text ALIGN(4) : {
        *(.text .text.*)
    } :text

    /* Read-only data, in a segment of its own pages */
    . = ALIGN(4096);
    kernel_rodata_start = .;
    .rodata : {
        *(.rodata .rodata.*)
    } :rodata

    /* Data, in a segment of its own pages */
    . = ALIGN(4096);
    kernel_data_start = .;
    .data : {
        *(.data .data.*)
    } :data

    /* BSS */
    .bss ALIGN(4) : {
        *(.bss .bss.*)
        *(COMMON)
    } :data

    /* End of the kernel image; the kernel heap starts here */
    . = ALIGN(4096);
    kernel_end = .;
}
