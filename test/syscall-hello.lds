OUTPUT_FORMAT(elf64-x86-64)
OUTPUT_ARCH(i386:x86-64)
ENTRY(_start)

PHDRS {
    image PT_LOAD FLAGS(5);
}

SECTIONS {
    . = 0x40000;

    .text : {
        KEEP(*(.text._start))
        *(.text .text.*)
    } :image

    .rodata : {
        *(.rodata .rodata.*)
    } :image

    /DISCARD/ : {
        *(.comment)
        *(.note .note.*)
        *(.eh_frame .eh_frame.*)
    }
}
