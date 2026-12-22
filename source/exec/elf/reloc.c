#include "internal.h"
#include <elf.h>
#include <ng/exec/elf.h>
#include <ng/log.h>
#include <ng/status.h>
#include <ng/util/string.h>
#include <stddef.h>
#include <stdint.h>

#define KLOG_COMPONENT "k/exec/elf/reloc"

typedef struct {
    const elf_image_t *img;
    void              *dest;
    uintptr_t          bias;

    uint64_t    symtab;
    const char *strtab;
    uint64_t    strsz;

    elf_resolver_t resolve;
    void          *resolve_ctx;

    uint64_t index;
} elf_reloc_symctx_t;

static ngstatus_t elf_reloc_dispatch(Elf64_Half machine,
                                     const elf_reloc_t *reloc) {
    switch (machine) {
        case EM_X86_64: return elf_reloc_amd64(reloc);
        default:        return NGS_EXEC_WRONG_ARCH;
    }
}

static ngstatus_t elf_reloc_symbol(void *ctx, uint64_t *out) {
    elf_reloc_symctx_t *sc = ctx;

    if (!sc->symtab || !sc->strtab) return NGS_EXEC_INVALID_FMT;

    const Elf64_Sym *sym = elf_image_ptr(sc->img, sc->dest,
        sc->symtab + sc->index * sizeof(Elf64_Sym), sizeof(Elf64_Sym));
    if (!sym) return NGS_EXEC_INVALID_FMT;

    if (sym->st_shndx == SHN_ABS) {
        *out = sym->st_value;
        return NGS_OK;
    }

    if (sym->st_shndx != SHN_UNDEF) {
        *out = sc->bias + sym->st_value;
        return NGS_OK;
    }

    if (sym->st_name >= sc->strsz) return NGS_EXEC_INVALID_FMT;
    auto name = sc->strtab + sym->st_name;
    if (!strisvalid(name, sc->strsz - sym->st_name)) {
        return NGS_EXEC_INVALID_FMT;
    }

    auto status = sc->resolve ? sc->resolve(name, sc->resolve_ctx, out)
                              : NGS_NOT_FOUND;

    // Unresolved weak symbols have a value of zero.
    if (status == NGS_NOT_FOUND && ELF64_ST_BIND(sym->st_info) == STB_WEAK) {
        *out = 0;
        return NGS_OK;
    }

    return status;
}

static ngstatus_t elf_reloc_table(elf_reloc_symctx_t *sc,
                                  uint64_t rela, uint64_t relasz) {
    if (!relasz) return NGS_OK;
    if (relasz % sizeof(Elf64_Rela)) return NGS_EXEC_INVALID_FMT;

    const Elf64_Rela *relocs = elf_image_ptr(sc->img, sc->dest, rela, relasz);
    if (!relocs) return NGS_EXEC_INVALID_FMT;

    for (size_t i = 0; i < relasz / sizeof(Elf64_Rela); i++) {
        auto r = &relocs[i];

        uint8_t *place = elf_image_ptr(sc->img, sc->dest, r->r_offset, 0);
        if (!place) return NGS_EXEC_INVALID_FMT;

        sc->index = ELF64_R_SYM(r->r_info);

        elf_reloc_t reloc = {
            .type   = ELF64_R_TYPE(r->r_info),
            .place  = place,
            .room   = sc->img->span - (r->r_offset - sc->img->vmin),
            .addend = r->r_addend,
            .bias   = sc->bias,
            .symbol = elf_reloc_symbol,
            .ctx    = sc,
        };

        auto status = elf_reloc_dispatch(sc->img->ehdr->e_machine, &reloc);
        if (status == NGS_EXEC_UNSUPPORTED_FMT) {
            klerrr("Unsupported relocation type %u", reloc.type);
        }
        if (status != NGS_OK) return status;
    }

    return NGS_OK;
}

ngstatus_t elf_image_relocate(const elf_image_t *img, void *dest,
                              uintptr_t base, elf_resolver_t resolve,
                              void *ctx) {
    if (!img || !dest) return NGS_INVALID_PARAMETER;

    auto phdrs = img->phdrs;
    const Elf64_Phdr *dynphdr = nullptr;
    for (size_t i = 0; i < img->ehdr->e_phnum && !dynphdr; i++) {
        if (phdrs[i].p_type == PT_DYNAMIC) dynphdr = &phdrs[i];
    }
    if (!dynphdr) return NGS_EXEC_INVALID_FMT;

    const Elf64_Dyn *dyn =
        elf_image_ptr(img, dest, dynphdr->p_vaddr, dynphdr->p_memsz);
    if (!dyn) return NGS_EXEC_INVALID_FMT;

    uint64_t rela = 0, relasz = 0, relaent = sizeof(Elf64_Rela);
    uint64_t jmprel = 0, pltrelsz = 0, pltrel = DT_RELA;
    uint64_t symtab = 0, syment = sizeof(Elf64_Sym), strtab = 0, strsz = 0;
    bool     terminated = false;

    for (size_t i = 0; i < dynphdr->p_memsz / sizeof(Elf64_Dyn); i++) {
        auto d = &dyn[i];
        if (d->d_tag == DT_NULL) {
            terminated = true;
            break;
        }

        switch (d->d_tag) {
            case DT_RELA:     rela     = d->d_un.d_ptr; break;
            case DT_RELASZ:   relasz   = d->d_un.d_val; break;
            case DT_RELAENT:  relaent  = d->d_un.d_val; break;
            case DT_JMPREL:   jmprel   = d->d_un.d_ptr; break;
            case DT_PLTRELSZ: pltrelsz = d->d_un.d_val; break;
            case DT_PLTREL:   pltrel   = d->d_un.d_val; break;
            case DT_SYMTAB:   symtab   = d->d_un.d_ptr; break;
            case DT_SYMENT:   syment   = d->d_un.d_val; break;
            case DT_STRTAB:   strtab   = d->d_un.d_ptr; break;
            case DT_STRSZ:    strsz    = d->d_un.d_val; break;

            case DT_NEEDED:
                klerrr("Dependencies on other objects aren't supported");
                return NGS_EXEC_UNSUPPORTED_FMT;

            // RELR isn't supported yet.
            case DT_REL:
            case DT_RELR:
                return NGS_EXEC_UNSUPPORTED_FMT;
        }
    }

    if (!terminated) return NGS_EXEC_INVALID_FMT;
    if (relaent != sizeof(Elf64_Rela) || syment != sizeof(Elf64_Sym)) {
        return NGS_EXEC_INVALID_FMT;
    }
    if (jmprel && pltrel != DT_RELA) return NGS_EXEC_UNSUPPORTED_FMT;

    const char *strtab_ptr = nullptr;
    if (strtab) {
        strtab_ptr = elf_image_ptr(img, dest, strtab, strsz);
        if (!strtab_ptr) return NGS_EXEC_INVALID_FMT;
    }

    elf_reloc_symctx_t sc = {
        .img         = img,
        .dest        = dest,
        .bias        = base - img->vmin,
        .symtab      = symtab,
        .strtab      = strtab_ptr,
        .strsz       = strsz,
        .resolve     = resolve,
        .resolve_ctx = ctx,
    };

    auto status = elf_reloc_table(&sc, rela, relasz);
    if (status != NGS_OK) return status;

    // All PLT entries are bound now: there's no lazy binding.
    return elf_reloc_table(&sc, jmprel, pltrelsz);
}
