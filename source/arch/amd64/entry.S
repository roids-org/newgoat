// Per-HART setup that must happen before any C code runs, because the compiler
// may emit SSE instructions anywhere.

#define CPUID_1_EDX_FXSR (1 << 24)
#define CPUID_1_EDX_SSE  (1 << 25)
#define CPUID_1_EDX_SSE2 (1 << 26)
#define CPUID_1_EDX_REQUIRED \
    (CPUID_1_EDX_FXSR | CPUID_1_EDX_SSE | CPUID_1_EDX_SSE2)

#define CR0_MP (1 << 1)
#define CR0_EM (1 << 2)
#define CR0_TS (1 << 3)

#define CR4_OSFXSR     (1 << 9)
#define CR4_OSXMMEXCPT (1 << 10)

.section .rodata
.balign 4
entry_mxcsr_default:
    .long 0x1F80

.section .text

// Preserves %rdi, which carries the C entry point's argument.
entry_setup_hart:
    pushq %rbx
    pushq %rdi

    mov $1, %eax
    xor %ecx, %ecx
    cpuid
    and $CPUID_1_EDX_REQUIRED, %edx
    cmp $CPUID_1_EDX_REQUIRED, %edx
    jne entry_unsupported

    // SDM Vol. 3A, 16.1.3. TS is cleared too, as Table 16-1 raises #NM for SSE
    // instructions while it is set.
    mov %cr0, %rax
    and $~(CR0_EM | CR0_TS), %rax
    or $CR0_MP, %rax
    mov %rax, %cr0

    mov %cr4, %rax
    or $(CR4_OSFXSR | CR4_OSXMMEXCPT), %rax
    mov %rax, %cr4

    ldmxcsr entry_mxcsr_default(%rip)

    popq %rdi
    popq %rbx
    ret

// Nothing can be printed without SSE, so the HART just stops.
entry_unsupported:
    cli
    hlt
    jmp entry_unsupported

.global kentry_amd64
kentry_amd64:
    call entry_setup_hart
    jmp kmain_amd64

.global mp_ap_entry_amd64
mp_ap_entry_amd64:
    call entry_setup_hart
    jmp mp_ap_entry
