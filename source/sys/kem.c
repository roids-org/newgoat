#include <elf.h>
#include <limine.h>
#include <ng/abort.h>
#include <ng/kem.h>
#include <ng/log.h>
#include <ng/mm/baseops.h>
#include <stdint.h>

#define KLOG_COMPONENT "k/kem"

[[gnu::used, gnu::section(".limine_requests")]]
static volatile struct limine_executable_file_request executable_file_request = {
    .id = LIMINE_EXECUTABLE_FILE_REQUEST_ID,
    .revision = 0,
};

[[gnu::used, gnu::section(".limine_requests")]]
static volatile struct limine_executable_address_request executable_address_request = {
    .id = LIMINE_EXECUTABLE_ADDRESS_REQUEST_ID,
    .revision = 0,
};

static const Elf64_Ehdr *kem_execfile_ehdr;
static const Elf64_Phdr *kem_execfile_phdrs;
static const uint8_t    *kem_execfile_data;
static       size_t      kem_execfile_size;

static const Elf64_Sym *kem_symtab;
static const char      *kem_strtab;
static size_t           kem_symcount;
static size_t           kem_strtab_size;

// the kernel shouldn't have more than 32 loadable segments.
// if it has more, something has gone REALLY wrong.
static kem_load_segment_t kem_loadsegs[32];
static size_t             kem_nloadseg;

static uintptr_t kem_kernel_pbase;
static uintptr_t kem_kernel_vbase;
static bool      kem_ready;

// Symbols are optional: without them, backtraces only show addresses.
static void kem_load_symbols() {
    kem_symtab = nullptr;
    kem_strtab = nullptr;
    kem_symcount = 0;
    kem_strtab_size = 0;

    if (!kem_execfile_ehdr->e_shoff || !kem_execfile_ehdr->e_shnum) return;

    auto shdrs_size = (uint64_t)kem_execfile_ehdr->e_shnum * sizeof(Elf64_Shdr);
    if (kem_execfile_ehdr->e_shentsize != sizeof(Elf64_Shdr) ||
        kem_execfile_ehdr->e_shoff > kem_execfile_size ||
        shdrs_size > kem_execfile_size - kem_execfile_ehdr->e_shoff) {
        return;
    }

    const Elf64_Shdr *shdrs = (const Elf64_Shdr *)(kem_execfile_data +
        kem_execfile_ehdr->e_shoff);

    const Elf64_Shdr *symhdr = nullptr;
    const Elf64_Shdr *strhdr = nullptr;

    for (size_t i = 0; i < kem_execfile_ehdr->e_shnum; i++) {
        const Elf64_Shdr *sh = &shdrs[i];
        if (sh->sh_type == SHT_SYMTAB) {
            symhdr = sh;
            break;
        }
    }

    if (!symhdr) return;
    if (!symhdr->sh_entsize || symhdr->sh_link >= kem_execfile_ehdr->e_shnum) return;

    strhdr = &shdrs[symhdr->sh_link];
    if (strhdr->sh_type != SHT_STRTAB) return;

    if (symhdr->sh_offset > kem_execfile_size ||
        strhdr->sh_offset > kem_execfile_size ||
        symhdr->sh_size > kem_execfile_size - symhdr->sh_offset ||
        strhdr->sh_size > kem_execfile_size - strhdr->sh_offset) {
        return;
    }

    kem_symtab = (const Elf64_Sym *)(kem_execfile_data + symhdr->sh_offset);
    kem_strtab = (const char *)(kem_execfile_data + strhdr->sh_offset);
    kem_symcount = symhdr->sh_size / symhdr->sh_entsize;
    kem_strtab_size = strhdr->sh_size;
}

ngstatus_t kem_init() {
    if (kem_ready) return NGS_OK;

    if (!executable_file_request.response 
     || !executable_file_request.response->executable_file 
     || !executable_address_request.response) {

        klerrr("What the hell is wrong with Limine to not even give me my executable file or my base addresses???");
        return NGS_EXPECTATION_FAILED;
    }

    kem_kernel_pbase = executable_address_request.response->physical_base;
    kem_kernel_vbase = executable_address_request.response->virtual_base;

    kem_execfile_data = executable_file_request.response->executable_file->address;
    kem_execfile_size = executable_file_request.response->executable_file->size;
    kem_execfile_ehdr = (const Elf64_Ehdr *)kem_execfile_data;

    if (kem_execfile_size < sizeof(Elf64_Ehdr) ||
        kem_execfile_ehdr->e_ident[EI_MAG0] != ELFMAG0 ||
        kem_execfile_ehdr->e_ident[EI_MAG1] != ELFMAG1 ||
        kem_execfile_ehdr->e_ident[EI_MAG2] != ELFMAG2 ||
        kem_execfile_ehdr->e_ident[EI_MAG3] != ELFMAG3) {
        
        klerrr("The kernel executable has an invalid ELF64 header.");
        return NGS_EXPECTATION_FAILED;
    }

    auto phdrs_size = (uint64_t)kem_execfile_ehdr->e_phnum * sizeof(Elf64_Phdr);
    if (kem_execfile_ehdr->e_phentsize != sizeof(Elf64_Phdr) ||
        kem_execfile_ehdr->e_phoff > kem_execfile_size ||
        phdrs_size > kem_execfile_size - kem_execfile_ehdr->e_phoff) {

        klerrr("The kernel executable's program headers are out of bounds.");
        return NGS_EXPECTATION_FAILED;
    }

    kem_execfile_phdrs = (const Elf64_Phdr *)(kem_execfile_data +
        kem_execfile_ehdr->e_phoff);

    for (size_t i = 0; i < kem_execfile_ehdr->e_phnum; i++) {
        auto phdr = &kem_execfile_phdrs[i];
        if (phdr->p_type != PT_LOAD) continue;

        if (kem_nloadseg == _Countof(kem_loadsegs)) kabort("The kernel has more than 32 loadable segments. Is the kernel corrupt?");

        kem_loadsegs[kem_nloadseg].virtual_base  = phdr->p_vaddr;
        kem_loadsegs[kem_nloadseg].physical_base 
            = phdr->p_vaddr - kem_kernel_vbase + kem_kernel_pbase;
        kem_loadsegs[kem_nloadseg].memory_size   = phdr->p_memsz;

        if ((phdr->p_flags & PF_X) && (phdr->p_flags & PF_W)) {
            kabort("kem: "
                "One of the kernel's segments is both executable & writable. "
                "Continuing execution is dangerous. Please STOP using this "
                "kernel and build a new one.");
        }
        
        if (phdr->p_flags & PF_R) kem_loadsegs[kem_nloadseg].prot |= prot_read;
        if (phdr->p_flags & PF_W) kem_loadsegs[kem_nloadseg].prot |= prot_write;
        if (phdr->p_flags & PF_X) kem_loadsegs[kem_nloadseg].prot |= prot_exec;

        kem_nloadseg++;
    }

    kem_load_symbols();

    kem_ready = true;
    return NGS_OK;
}

size_t kem_load_segment_count() {
    if (!kem_ready) return 0;
    return kem_nloadseg;
}

ngstatus_t kem_get_load_segment(size_t index, kem_load_segment_t *segment) {
    if (!kem_ready || !segment || index >= kem_nloadseg) return NGS_INVALID_PARAMETER;

    memcpy(segment, &kem_loadsegs[index], sizeof(kem_load_segment_t));
    return NGS_OK;
}

static const char *kem_symbol_name(const Elf64_Sym *sym) {
    if (!sym || sym->st_name >= kem_strtab_size) return "<unknown>";

    const char *candidate = kem_strtab + sym->st_name;
    size_t max_len = kem_strtab_size - sym->st_name;

    for (size_t i = 0; i < max_len; i++) {
        if (candidate[i] == '\0') return candidate[0] ? candidate : "<unknown>";
    }

    return "<unknown>";
}

ngstatus_t kem_get_symbol(uintptr_t ip, kem_symbol_t *symbol) {
    if (!kem_ready) return NGS_NOT_INITIALIZED;
    if (!symbol) return NGS_INVALID_PARAMETER;
    if (!kem_symtab || !kem_strtab) return NGS_NOT_FOUND;

    memset(symbol, 0, sizeof(*symbol));

    const Elf64_Sym *best = nullptr;
    size_t best_distance = (size_t)-1;

    for (size_t i = 0; i < kem_symcount; i++) {
        const Elf64_Sym *sym = &kem_symtab[i];
        unsigned type = ELF64_ST_TYPE(sym->st_info);

        if (type != STT_FUNC && type != STT_NOTYPE) continue;
        if (sym->st_shndx == SHN_UNDEF) continue;
        if (!sym->st_value) continue;

        uintptr_t sym_start = sym->st_value;
        uintptr_t sym_end = sym_start + sym->st_size;

        if (sym->st_size) {
            if (ip < sym_start || ip >= sym_end) continue;
        } else {
            if (ip < sym_start) continue;
        }

        size_t distance = (size_t)(ip - sym_start);
        if (distance > best_distance) continue;

        if (distance == best_distance && best && sym->st_size >= best->st_size) continue;

        best = sym;
        best_distance = distance;
    }

    if (!best) return NGS_NOT_FOUND;

    symbol->name = kem_symbol_name(best);
    symbol->address = best->st_value;
    symbol->size = best->st_size;
    symbol->offset = best_distance;

    return NGS_OK;
}
