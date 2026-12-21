OUTPUT_FORMAT(elf64-x86-64)
ENTRY(kentry_amd64)

PHDRS {
    text PT_LOAD;
    rodata PT_LOAD;
    data PT_LOAD;
    limine_requests PT_LOAD;
}

SECTIONS {
    . = 0xffffffff80000000;

    .text : {
        *(.text .text.*)
    } :text

    . = ALIGN(CONSTANT(MAXPAGESIZE));

    .rodata : {
        *(.rodata .rodata.*)
    } :rodata

    .note.gnu.build-id : {
        *(.note.gnu.build-id)
    } :rodata

    .ng_exports ALIGN(8) : {
        __ng_exports_start = .;
        KEEP(*(.ng_exports))
        __ng_exports_end = .;
    } :rodata

    .ng_builtin_modules ALIGN(8) : {
        __ng_builtin_modules_start = .;
        KEEP(*(.ng_builtin_modules))
        __ng_builtin_modules_end = .;
    } :rodata

    . = ALIGN(CONSTANT(MAXPAGESIZE));

    .data : {
        *(.data .data.*)
    } :data

    .bss : {
        *(.bss .bss.*)
        *(COMMON)
    } :data

    . = ALIGN(CONSTANT(MAXPAGESIZE));

    .limine_requests : {
        KEEP(*(.limine_requests_start))
        KEEP(*(.limine_requests))
        KEEP(*(.limine_requests_end))
    } :limine_requests

    /DISCARD/ : {
        *(.eh_frame*)
        *(.note .note.*)
    }
}
