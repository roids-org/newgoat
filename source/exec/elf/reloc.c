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

typedef struct {
    uint64_t rela;
    uint64_t relasz;
    uint64_t relaent;
    uint64_t jmprel;
    uint64_t pltrelsz;
    uint64_t pltrel;
    uint64_t symtab;
    uint64_t syment;
    uint64_t strtab;
    uint64_t strsz;
} elf_dynamic_t;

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

static ngstatus_t elf_reloc_table(elf_reloc_symctx_t *sc, uint64_t rela,
                                  uint64_t relasz) {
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

static ngstatus_t elf_dynamic_read(const Elf64_Dyn *dyn, size_t count,
                                   elf_dynamic_t *out) {
    elf_dynamic_t info = {
        .relaent = sizeof(Elf64_Rela),
        .pltrel  = DT_RELA,
        .syment  = sizeof(Elf64_Sym),
    };

    for (size_t i = 0; i < count; i++) {
        auto value = dyn[i].d_un.d_val;

        switch (dyn[i].d_tag) {
            case DT_NULL:
                *out = info;
                return NGS_OK;

            case DT_RELA:     info.rela     = value; break;
            case DT_RELASZ:   info.relasz   = value; break;
            case DT_RELAENT:  info.relaent  = value; break;
            case DT_JMPREL:   info.jmprel   = value; break;
            case DT_PLTRELSZ: info.pltrelsz = value; break;
            case DT_PLTREL:   info.pltrel   = value; break;
            case DT_SYMTAB:   info.symtab   = value; break;
            case DT_SYMENT:   info.syment   = value; break;
            case DT_STRTAB:   info.strtab   = value; break;
            case DT_STRSZ:    info.strsz    = value; break;

            case DT_NEEDED:
                klerrr("Dependencies on other objects aren't supported");
                return NGS_EXEC_UNSUPPORTED_FMT;

            // RELR isn't supported yet.
            case DT_REL:
            case DT_RELR:
                return NGS_EXEC_UNSUPPORTED_FMT;
        }
    }

    // The table must end with DT_NULL.
    return NGS_EXEC_INVALID_FMT;
}

static ngstatus_t elf_dynamic_open(const elf_image_t *img, void *dest,
                                   elf_dynamic_t *out) {
    auto phdr = elf_find_phdr(img->ehdr, PT_DYNAMIC);
    if (!phdr) return NGS_EXEC_INVALID_FMT;

    const Elf64_Dyn *dyn =
        elf_image_ptr(img, dest, phdr->p_vaddr, phdr->p_memsz);
    if (!dyn) return NGS_EXEC_INVALID_FMT;

    elf_dynamic_t info;
    auto status = elf_dynamic_read(dyn, phdr->p_memsz / sizeof(*dyn), &info);
    if (status != NGS_OK) return status;

    if (info.relaent != sizeof(Elf64_Rela) ||
        info.syment != sizeof(Elf64_Sym)) {
        return NGS_EXEC_INVALID_FMT;
    }
    if (info.jmprel && info.pltrel != DT_RELA) return NGS_EXEC_UNSUPPORTED_FMT;

    *out = info;
    return NGS_OK;
}

ngstatus_t elf_image_relocate(const elf_image_t *img, void *dest,
                              uintptr_t base, elf_resolver_t resolve,
                              void *ctx) {
    if (!img || !dest) return NGS_INVALID_PARAMETER;

    elf_dynamic_t info;
    auto status = elf_dynamic_open(img, dest, &info);
    if (status != NGS_OK) return status;

    const char *strtab = nullptr;
    if (info.strtab) {
        strtab = elf_image_ptr(img, dest, info.strtab, info.strsz);
        if (!strtab) return NGS_EXEC_INVALID_FMT;
    }

    elf_reloc_symctx_t sc = {
        .img         = img,
        .dest        = dest,
        .bias        = base - img->vmin,
        .symtab      = info.symtab,
        .strtab      = strtab,
        .strsz       = info.strsz,
        .resolve     = resolve,
        .resolve_ctx = ctx,
    };

    status = elf_reloc_table(&sc, info.rela, info.relasz);
    if (status != NGS_OK) return status;

    // All PLT entries are bound now: there's no lazy binding.
    return elf_reloc_table(&sc, info.jmprel, info.pltrelsz);
}
