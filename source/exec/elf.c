#include <elf.h>
#include <ng/exec.h>
#include <ng/status.h>
#include <stddef.h>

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
    void **out) {
    
    for (auto i = 0u; i < ehdr->e_phnum; i++) {
        auto phdr = (Elf64_Phdr*)(base + ehdr->e_phoff + (i * ehdr->e_phentsize));

        if (phdr->p_type == phdr_type) {
            if (out)
                *out = base + phdr->p_offset;
            return NGS_OK;
        }
    }

    return NGS_NOT_FOUND;
}

ngstatus_t elf_dyntab_lookup(Elf64_Dyn *dyn, Elf64_Sxword tag, 
    Elf64_Xword *outval, 
    Elf64_Addr *outaddr) {

    for (auto i = 0u; dyn[i].d_tag != DT_NULL; i++) {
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
        ehdr->e_ident[EI_MAG3] != ELFMAG3)
        return NGS_EXEC_NOT_MATCHING;

    return NGS_OK;
}

ngstatus_t elf_validate(void *base, size_t size) {
    if (!base || !size)            return NGS_INVALID_PARAMETER;
    if (size < sizeof(Elf64_Ehdr)) return NGS_CORRUPT;

    auto ehdr = (Elf64_Ehdr *)base;
    if (ehdr->e_ident[EI_MAG0] != ELFMAG0 ||
        ehdr->e_ident[EI_MAG1] != ELFMAG1 ||
        ehdr->e_ident[EI_MAG2] != ELFMAG2 ||
        ehdr->e_ident[EI_MAG3] != ELFMAG3)
        return NGS_EXEC_NOT_MATCHING;

    
    if (ehdr->e_ident[EI_CLASS] != ELFCLASS64)  return NGS_EXEC_UNSUPPORTED_FMT;
    if (ehdr->e_ident[EI_DATA] != ELFDATA2LSB)  
        // Every modern ISA (RV64, amd64, armv8/v9) is little-endian.
        return NGS_EXEC_UNSUPPORTED_FMT;

    if (ehdr->e_machine != elf_current_machine) return NGS_EXEC_WRONG_ARCH;


    if (ehdr->e_type == ET_NONE)
        return NGS_EXEC_INVALID_FMT;

    if (ehdr->e_type == ET_EXEC)                 
        // Static executables are a pain in the ass, they can't be
        // relocated, they want to be placed at a specific address,
        // they say "fuck you" to shared libs & ASLR.
        //
        // The only real use case for them is for containing the kernel
        // itself, not for userland executables or kernel modules.
        //
        // So we won't bother supporting these executable crap.
        return NGS_EXEC_UNSUPPORTED_FMT;

    if (ehdr->e_type == ET_REL)
        // Newgoat doesn't need to support relocatable objects, 
        // and won't need to support relocatable objects.
        return NGS_EXEC_UNSUPPORTED_FMT;
    
    if (ehdr->e_type == ET_DYN && 
            elf_lookup_first_phdr(base, ehdr, PT_DYNAMIC, nullptr) != NGS_OK)
        return NGS_EXEC_INVALID_FMT;

    return NGS_OK;
}

ngstatus_t elf_gettype(void *base, size_t size, exec_ftype *out) {
    if (!base || !size || !out)    return NGS_INVALID_PARAMETER;

    *out = EXEC_UNKNOWN;
    if (size < sizeof(Elf64_Ehdr)) return NGS_CORRUPT;

    auto ehdr = (Elf64_Ehdr *)base;
    if (ehdr->e_ident[EI_MAG0] != ELFMAG0 ||
        ehdr->e_ident[EI_MAG1] != ELFMAG1 ||
        ehdr->e_ident[EI_MAG2] != ELFMAG2 ||
        ehdr->e_ident[EI_MAG3] != ELFMAG3)
        return NGS_EXEC_NOT_MATCHING;

    if (ehdr->e_type == ET_DYN) {
        Elf64_Dyn *d;
        if (elf_lookup_first_phdr(base, ehdr, PT_DYNAMIC, (void**)&d) != NGS_OK)
            return NGS_EXEC_INVALID_FMT;

        auto dtflags_1 = (Elf64_Xword)0;
        if (elf_dyntab_lookup(d, DT_FLAGS_1, &dtflags_1, nullptr) != NGS_OK) {
            // Best effort, may not be accurate.
            if (ehdr->e_entry == 0) *out = EXEC_DYNAMIC_LIB;
            else                    *out = EXEC_EXECUTABLE;
            return NGS_OK;
        }

        if (ehdr->e_entry && dtflags_1 & DF_1_PIE) *out = EXEC_EXECUTABLE;
        else if (ehdr->e_entry)                    *out = EXEC_EXECUTABLE_DYNAMIC_LIB;
        else                                       *out = EXEC_DYNAMIC_LIB;

        return NGS_OK;
    }
        
    return NGS_OK;
}