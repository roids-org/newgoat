#include "elf/internal.h"
#include <elf.h>
#include <elf_ng.h>
#include <ng/align.h>
#include <ng/exec.h>
#include <ng/exec/elf.h>
#include <ng/log.h>
#include <ng/mm/baseops.h>
#include <ng/status.h>
#include <ng/util/string.h>
#include <stddef.h>

#define KLOG_COMPONENT "k/exec/elf"

constexpr unsigned char elf_current_machine =
#ifdef __x86_64__
    EM_X86_64;
#elif defined(__aarch64__)
    EM_AARCH64;
#elif defined(__riscv)
    EM_RISCV;
#else
    #error "Don't be silly, build Newgoat for a supported architecture."
#endif

static ngstatus_t elf_lookup_first_phdr(
    void *base, Elf64_Ehdr *ehdr,
    Elf64_Word phdr_type,
    Elf64_Phdr **out) {

    for (auto i = 0u; i < ehdr->e_phnum; i++) {
        auto phdr =
            (Elf64_Phdr *)(base + ehdr->e_phoff + (i * ehdr->e_phentsize));

        if (phdr->p_type == phdr_type) {
            if (out) *out = phdr;
            return NGS_OK;
        }
    }

    return NGS_NOT_FOUND;
}

ngstatus_t elf_dyntab_lookup(Elf64_Dyn *dyn, size_t count, Elf64_Sxword tag,
    Elf64_Xword *outval,
    Elf64_Addr *outaddr) {

    for (size_t i = 0; i < count && dyn[i].d_tag != DT_NULL; i++) {
        if (dyn[i].d_tag == tag) {
            if (outval)  *outval  = dyn[i].d_un.d_val;
            if (outaddr) *outaddr = dyn[i].d_un.d_ptr;
            return NGS_OK;
        }
    }

    return NGS_NOT_FOUND;
}

ngstatus_t elf_match(void *base, size_t size) {
    if (!base || !size)            return NGS_INVALID_PARAMETER;
    if (size < sizeof(Elf64_Ehdr)) return NGS_CORRUPT;

    auto ehdr = (Elf64_Ehdr *)base;
    if (ehdr->e_ident[EI_MAG0] != ELFMAG0 ||
        ehdr->e_ident[EI_MAG1] != ELFMAG1 ||
        ehdr->e_ident[EI_MAG2] != ELFMAG2 ||
        ehdr->e_ident[EI_MAG3] != ELFMAG3) {
        return NGS_EXEC_NOT_MATCHING;
    }

    return NGS_OK;
}

static ngstatus_t elf_validate_segments(const uint8_t *file, size_t size,
                                        const Elf64_Ehdr *ehdr) {
    auto phdrs = (const Elf64_Phdr *)(file + ehdr->e_phoff);
    auto first = true;
    uint64_t prev_end = 0;

    for (size_t i = 0; i < ehdr->e_phnum; i++) {
        auto phdr = &phdrs[i];
        if (phdr->p_type != PT_LOAD) continue;

        if (phdr->p_filesz > phdr->p_memsz) return NGS_EXEC_INVALID_FMT;
        if (!elf_in_bounds(phdr->p_offset, phdr->p_filesz, size)) {
            return NGS_CORRUPT;
        }

        if ((phdr->p_flags & PF_W) && (phdr->p_flags & PF_X)) {
            klerrr("Refusing a writable & executable segment");
            return NGS_EXEC_UNSUPPORTED_FMT;
        }

        if (phdr->p_memsz > UINT64_MAX - PAGE_SIZE_4K ||
            phdr->p_vaddr > UINT64_MAX - PAGE_SIZE_4K - phdr->p_memsz) {
            return NGS_EXEC_INVALID_FMT;
        }

        auto start = phdr->p_vaddr & ~(PAGE_SIZE_4K - 1);
        auto end   = align_up(phdr->p_vaddr + phdr->p_memsz, PAGE_SIZE_4K);

        // Segments are sorted by p_vaddr. Two segments sharing a page couldn't
        // each get their own permissions.
        if (!first && start < prev_end) return NGS_EXEC_UNSUPPORTED_FMT;

        first    = false;
        prev_end = end;
    }

    return NGS_OK;
}

ngstatus_t elf_validate(void *base, size_t size) {
    if (!base || !size)            return NGS_INVALID_PARAMETER;
    if (size < sizeof(Elf64_Ehdr)) return NGS_CORRUPT;

    auto ehdr = (Elf64_Ehdr *)base;
    if (ehdr->e_ident[EI_MAG0] != ELFMAG0 ||
        ehdr->e_ident[EI_MAG1] != ELFMAG1 ||
        ehdr->e_ident[EI_MAG2] != ELFMAG2 ||
        ehdr->e_ident[EI_MAG3] != ELFMAG3) {
        return NGS_EXEC_NOT_MATCHING;
    }

    if (ehdr->e_ident[EI_CLASS] != ELFCLASS64)  return NGS_EXEC_UNSUPPORTED_FMT;
    // Every modern ISA (RV64, amd64, armv8/v9) is little-endian.
    if (ehdr->e_ident[EI_DATA] != ELFDATA2LSB) return NGS_EXEC_UNSUPPORTED_FMT;

    if (ehdr->e_machine != elf_current_machine) return NGS_EXEC_WRONG_ARCH;

    if (ehdr->e_type == ET_NONE) return NGS_EXEC_INVALID_FMT;

    // Newgoat doesn't need to support relocatable objects,
    // and won't need to support relocatable objects.
    if (ehdr->e_type == ET_REL) return NGS_EXEC_UNSUPPORTED_FMT;

    if (ehdr->e_phnum && ehdr->e_phentsize != sizeof(Elf64_Phdr)) {
        return NGS_EXEC_INVALID_FMT;
    }

    auto phdrs_size = (uint64_t)ehdr->e_phnum * sizeof(Elf64_Phdr);
    if (!elf_in_bounds(ehdr->e_phoff, phdrs_size, size)) return NGS_CORRUPT;

    auto status = elf_validate_segments(base, size, ehdr);
    if (status != NGS_OK) return status;

    if (ehdr->e_type == ET_DYN &&
            elf_lookup_first_phdr(base, ehdr, PT_DYNAMIC, nullptr) != NGS_OK) {
        return NGS_EXEC_INVALID_FMT;
    }

    return NGS_OK;
}

ngstatus_t elf_gettype(void *base, size_t size, exec_ftype *out) {
    if (!base || !size || !out)    return NGS_INVALID_PARAMETER;

    *out = EXEC_UNKNOWN;
    auto status = elf_validate(base, size);
    if (status != NGS_OK) return status;

    auto ehdr = (Elf64_Ehdr *)base;

    // Static executables are a pain in the ass, they can't be
    // relocated, they want to be placed at a specific address,
    // they say "fuck you" to shared libs & ASLR.
    //
    // The only real use case for them is for containing the kernel
    // itself, hence this check.
    //
    // So we won't bother supporting these executable crap for userland
    // stuff.
    if (ehdr->e_type == ET_EXEC &&
        ehdr->e_ident[EI_OSABI] == ELFOSABI_NEWGOATK) {

        *out = EXEC_KERNEL;
        return NGS_OK;
    }

    if (ehdr->e_type == ET_DYN &&
        ehdr->e_ident[EI_OSABI] == ELFOSABI_NEWGOATKM) {

        *out = EXEC_KERNEL_MODULE;
        return NGS_OK;
    }

    if (ehdr->e_type == ET_DYN) {
        Elf64_Phdr *phdr;
        if (elf_lookup_first_phdr(base, ehdr, PT_DYNAMIC, &phdr) != NGS_OK) {
            return NGS_EXEC_INVALID_FMT;
        }
        if (!elf_in_bounds(phdr->p_offset, phdr->p_filesz, size)) {
            return NGS_CORRUPT;
        }

        auto dyn   = (Elf64_Dyn *)(base + phdr->p_offset);
        auto count = phdr->p_filesz / sizeof(Elf64_Dyn);

        auto dtflags_1 = (Elf64_Xword)0;
        if (elf_dyntab_lookup(dyn, count, DT_FLAGS_1, &dtflags_1, nullptr) !=
            NGS_OK) {
            // Best effort, may not be accurate.
            if (ehdr->e_entry == 0) *out = EXEC_DYNAMIC_LIB;
            else                    *out = EXEC_EXECUTABLE;
            return NGS_OK;
        }

        if (ehdr->e_entry && dtflags_1 & DF_1_PIE) *out = EXEC_EXECUTABLE;
        else if (ehdr->e_entry) *out = EXEC_EXECUTABLE_DYNAMIC_LIB;
        else *out = EXEC_DYNAMIC_LIB;

        return NGS_OK;
    }

    return NGS_OK;
}

static ngstatus_t elf_image_compute_span(elf_image_t *img) {
    uint64_t vmin = UINT64_MAX;
    uint64_t vmax = 0;

    for (size_t i = 0; i < img->ehdr->e_phnum; i++) {
        auto phdr = &img->phdrs[i];
        if (phdr->p_type != PT_LOAD) continue;

        // The span is only 4 KiB-aligned, so larger alignments can't be
        // honored.
        if (phdr->p_align > PAGE_SIZE_4K) return NGS_EXEC_UNSUPPORTED_FMT;

        auto start = phdr->p_vaddr & ~(PAGE_SIZE_4K - 1);
        auto end   = align_up(phdr->p_vaddr + phdr->p_memsz, PAGE_SIZE_4K);

        if (start < vmin) vmin = start;
        if (end > vmax)   vmax = end;
    }

    if (vmin >= vmax) return NGS_EXEC_INVALID_FMT;

    img->vmin = vmin;
    img->span = vmax - vmin;
    return NGS_OK;
}

ngstatus_t elf_image_open(const void *file, size_t size, elf_image_t *out) {
    if (!file || !out) return NGS_INVALID_PARAMETER;
    if (size < sizeof(Elf64_Ehdr)) return NGS_CORRUPT;

    elf_image_t img = {
        .file      = file,
        .file_size = size,
        .ehdr      = file,
    };

    auto status = elf_validate((void *)file, size);
    if (status != NGS_OK) return status;

    img.phdrs = (const Elf64_Phdr *)(img.file + img.ehdr->e_phoff);

    status = elf_image_compute_span(&img);
    if (status != NGS_OK) return status;

    *out = img;
    return NGS_OK;
}

ngstatus_t elf_image_load(const elf_image_t *img, void *dest) {
    if (!img || !dest) return NGS_INVALID_PARAMETER;

    memset(dest, 0, img->span);

    for (size_t i = 0; i < img->ehdr->e_phnum; i++) {
        auto phdr = &img->phdrs[i];
        if (phdr->p_type != PT_LOAD) continue;

        auto seg = elf_image_ptr(img, dest, phdr->p_vaddr, phdr->p_memsz);
        if (!seg) return NGS_EXEC_INVALID_FMT;

        memcpy(seg, img->file + phdr->p_offset, phdr->p_filesz);
    }

    return NGS_OK;
}

static ngstatus_t elf_section_headers(const elf_image_t *img,
                                      const Elf64_Shdr **out) {
    auto ehdr = img->ehdr;

    if (!ehdr->e_shoff
     || ehdr->e_shentsize != sizeof(Elf64_Shdr)) {
        return NGS_EXEC_INVALID_FMT;
    }

    // Extended section numbering isn't supported.
    if (!ehdr->e_shnum
     || ehdr->e_shstrndx >= ehdr->e_shnum) {
        return NGS_EXEC_UNSUPPORTED_FMT;
    }

    auto table_size = (uint64_t)ehdr->e_shnum * sizeof(Elf64_Shdr);
    if (!elf_in_bounds(ehdr->e_shoff,
        table_size,
        img->file_size)) {
        return NGS_CORRUPT;
    }

    auto shdrs  = (const Elf64_Shdr *)(img->file + ehdr->e_shoff);
    auto strtab = &shdrs[ehdr->e_shstrndx];
    if (!elf_in_bounds(strtab->sh_offset,
        strtab->sh_size,
        img->file_size)) {
        return NGS_CORRUPT;
    }

    *out = shdrs;
    return NGS_OK;
}

static const char *elf_section_name(const elf_image_t *img,
    const Elf64_Shdr *shdrs,
    const Elf64_Shdr *shdr) {

    auto strtab = &shdrs[img->ehdr->e_shstrndx];
    if (shdr->sh_name >= strtab->sh_size) return nullptr;

    auto name = (const char *)(img->file + strtab->sh_offset + shdr->sh_name);
    return strisvalid(name, strtab->sh_size - shdr->sh_name) ? name : nullptr;
}

ngstatus_t elf_image_find_section(const elf_image_t *img, const char *name,
                                  uintptr_t *addr, size_t *size) {
    if (!img || !name || !addr || !size) return NGS_INVALID_PARAMETER;

    const Elf64_Shdr *shdrs;
    auto status = elf_section_headers(img, &shdrs);
    if (status != NGS_OK) return status;

    for (size_t i = 0; i < img->ehdr->e_shnum; i++) {
        auto shdr = &shdrs[i];
        auto shdr_name = elf_section_name(img, shdrs, shdr);

        if (!shdr_name || strcmp(shdr_name, name) != 0) continue;

        if (!(shdr->sh_flags & SHF_ALLOC)) return NGS_EXEC_INVALID_FMT;
        if (!elf_image_ptr(img, (void *)img->file,
            shdr->sh_addr,
            shdr->sh_size)) {
            return NGS_EXEC_INVALID_FMT;
        }

        *addr = shdr->sh_addr;
        *size = shdr->sh_size;
        return NGS_OK;
    }

    return NGS_NOT_FOUND;
}

ngstatus_t elf_image_find_symbol(const elf_image_t *img, uintptr_t addr,
                                 const char **out_name, uintptr_t *out_offset) {
    if (!img || !out_name || !out_offset) return NGS_INVALID_PARAMETER;

    const Elf64_Shdr *shdrs;
    auto status = elf_section_headers(img, &shdrs);
    if (status != NGS_OK) return status;

    const Elf64_Shdr *symtab = nullptr;
    for (size_t i = 0; i < img->ehdr->e_shnum && !symtab; i++) {
        if (shdrs[i].sh_type == SHT_SYMTAB) symtab = &shdrs[i];
    }
    if (!symtab) return NGS_NOT_FOUND;

    if (symtab->sh_entsize != sizeof(Elf64_Sym) ||
        symtab->sh_link >= img->ehdr->e_shnum) {
        return NGS_EXEC_INVALID_FMT;
    }

    auto strtab = &shdrs[symtab->sh_link];
    if (strtab->sh_type != SHT_STRTAB) return NGS_EXEC_INVALID_FMT;
    if (!elf_in_bounds(symtab->sh_offset, symtab->sh_size, img->file_size) ||
        !elf_in_bounds(strtab->sh_offset, strtab->sh_size, img->file_size)) {
        return NGS_CORRUPT;
    }

    auto syms    = (const Elf64_Sym *)(img->file + symtab->sh_offset);
    auto count   = symtab->sh_size / sizeof(Elf64_Sym);
    auto strings = (const char *)(img->file + strtab->sh_offset);

    const Elf64_Sym *best = nullptr;
    for (size_t i = 0; i < count; i++) {
        auto sym  = &syms[i];
        auto type = ELF64_ST_TYPE(sym->st_info);

        if (type != STT_FUNC && type != STT_NOTYPE) continue;
        if (sym->st_shndx == SHN_UNDEF || !sym->st_value ||
            addr < sym->st_value) {
            continue;
        }

        // A sized symbol only covers its own bytes. An unsized one reaches up
        // to the next symbol.
        if (sym->st_size && addr - sym->st_value >= sym->st_size) continue;
        if (sym->st_name >= strtab->sh_size || !strings[sym->st_name]) continue;

        // Among symbols at the same address, the smallest one is the most
        // precise.
        if (best && (sym->st_value < best->st_value ||
                     (sym->st_value == best->st_value &&
                      sym->st_size >= best->st_size))) {
            continue;
        }

        best = sym;
    }

    if (!best) return NGS_NOT_FOUND;

    auto name = strings + best->st_name;
    if (!strisvalid(name, strtab->sh_size - best->st_name)) {
        return NGS_EXEC_INVALID_FMT;
    }

    *out_name   = name;
    *out_offset = addr - best->st_value;
    return NGS_OK;
}

ngstatus_t elf_image_foreach_segment(const elf_image_t *img,
                                     elf_segment_cb_t cb, void *ctx) {
    if (!img || !cb) return NGS_INVALID_PARAMETER;

    for (size_t i = 0; i < img->ehdr->e_phnum; i++) {
        auto phdr = &img->phdrs[i];
        if (phdr->p_type != PT_LOAD) continue;

        uint64_t start = phdr->p_vaddr & ~(PAGE_SIZE_4K - 1);
        uint64_t end   = align_up(phdr->p_vaddr + phdr->p_memsz, PAGE_SIZE_4K);

        mmap_prot_t prot = prot_read;
        if (phdr->p_flags & PF_W) prot |= prot_write;
        if (phdr->p_flags & PF_X) prot |= prot_exec;

        auto status = cb(start - img->vmin, end - start, prot, ctx);
        if (status != NGS_OK) return status;
    }

    return NGS_OK;
}
