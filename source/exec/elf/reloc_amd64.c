#include "internal.h"
#include <elf.h>
#include <ng/mm/baseops.h>
#include <ng/status.h>
#include <stdint.h>

static ngstatus_t elf_reloc_amd64_write64(const elf_reloc_t *reloc,
                                          uint64_t value) {
    if (reloc->room < sizeof(value)) return NGS_EXEC_INVALID_FMT;

    // r_offset has no alignment guarantee.
    memcpy(reloc->place, &value, sizeof(value));
    return NGS_OK;
}

ngstatus_t elf_reloc_amd64(const elf_reloc_t *reloc) {
    uint64_t   s;
    ngstatus_t status;

    switch (reloc->type) {
        case R_X86_64_NONE:
            return NGS_OK;

        case R_X86_64_RELATIVE:
            return elf_reloc_amd64_write64(reloc, reloc->bias + reloc->addend);

        case R_X86_64_64:
            status = reloc->symbol(reloc->ctx, &s);
            if (status != NGS_OK) return status;

            return elf_reloc_amd64_write64(reloc, s + reloc->addend);

        case R_X86_64_GLOB_DAT:
        case R_X86_64_JUMP_SLOT:
            status = reloc->symbol(reloc->ctx, &s);
            if (status != NGS_OK) return status;

            return elf_reloc_amd64_write64(reloc, s);

        default:
            return NGS_EXEC_UNSUPPORTED_FMT;
    }
}
