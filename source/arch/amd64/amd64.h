#pragma once

#include <ng/status.h>
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

// ===================== Port I/O ======================

static inline uint8_t inb(uint16_t addr){
    uint8_t val = 0;
    __asm__ volatile("inb %1,%0" : "=a"(val) : "dN"(addr));
    return val;
}
static inline void outb(uint16_t addr,
                 uint8_t val){
    __asm__ volatile("outb %0,%1" :: "a"(val),"dN"(addr));
}

static inline uint16_t inw(uint16_t addr){
    uint16_t val = 0;
    __asm__ volatile("inw %1,%0" : "=a"(val) : "dN"(addr));
    return val;
}
static inline void outw(uint16_t addr,
                 uint16_t val){
    __asm__ volatile("outw %0,%1" :: "a"(val),"dN"(addr));
}

static inline uint32_t inl(uint16_t addr){
    uint32_t val = 0;
    __asm__ volatile("inl %1,%0" : "=a"(val) : "dN"(addr));
    return val;
}

static inline void outl(uint16_t addr,
                 uint32_t val){
    __asm__ volatile("outl %0,%1" :: "a"(val),"dN"(addr));
}

static inline void io_wait() { outb(0x80, 0); }

typedef struct {
    uint32_t eax;
    uint32_t ebx;
    uint32_t ecx;
    uint32_t edx;
} cpuid_result_t;

static inline cpuid_result_t cpuid(uint32_t leaf, uint32_t subleaf) {
    cpuid_result_t result = { .eax = leaf, .ecx = subleaf };
    __asm__ volatile("cpuid"
        : "+a"(result.eax), "=b"(result.ebx),
          "+c"(result.ecx), "=d"(result.edx));
    return result;
}

// =============== Model Specific Registers ===============
#define MSR_IA32_APIC_BASE      0x1Bu
#define MSR_IA32_EFER           0xC000'0080
#define MSR_IA32_STAR           0xC000'0081
#define MSR_IA32_LSTAR          0xC000'0082
#define MSR_IA32_CSTAR          0xC000'0083
#define MSR_IA32_SFMASK         0xC000'0084
#define MSR_IA32_FS_BASE        0xC000'0100
#define MSR_IA32_GS_BASE        0xC000'0101
#define MSR_IA32_KERNEL_GS_BASE 0xC000'0102

#define MSR_IA32_APIC_BASE_BSP        (1ull << 8)
#define MSR_IA32_APIC_BASE_X2APIC     (1ull << 10)
#define MSR_IA32_APIC_BASE_ENABLE     (1ull << 11)
#define MSR_IA32_APIC_BASE_ADDR_MASK  0x000F'FFFF'FFFF'F000ull

#define MSR_IA32_EFER_SCE (1ull << 0)

static inline uint64_t rdmsr(uint32_t msr) {
    uint32_t low, high;
    __asm__ volatile("rdmsr": "=a"(low), "=d"(high): "c"(msr));
    return ((uint64_t)high << 32) | low;
}

static inline void wrmsr(uint32_t msr,
                         uint64_t value) {
    uint32_t low = (uint32_t)value;
    uint32_t high = (uint32_t)(value >> 32);
    __asm__ volatile("wrmsr":: "c"(msr), "a"(low), "d"(high));
}

// ==================== Descriptor Tables: Common ====================
typedef struct [[gnu::packed]] {
    // for GDT: (entry_count * sizeof(uint64_t)) - 1
    // for IDT: (entry_count * sizeof(idt_entry_t)) - 1
    uint16_t size;
    void *address;
} dtr_t;

// ================= Descriptor Tables: Segmentation =================
typedef uint64_t gdt_desc_t;

#define GDT_CODE64  0x00af'9b00'0000'ffff
#define GDT_DATA64  0x00af'9300'0000'ffff
#define GDT_CODE64U 0x00af'fb00'0000'ffff
#define GDT_DATA64U 0x00af'f300'0000'ffff

#define GDT_CODE64_OFF  0x8
#define GDT_DATA64_OFF  0x10
#define GDT_DATA64U_OFF 0x18
#define GDT_CODE64U_OFF 0x20
#define GDT_TSS_OFF     0x28

#define GDT_PREBAKED {0, GDT_CODE64, GDT_DATA64, GDT_DATA64U, GDT_CODE64U}

typedef struct [[gnu::packed]] {
    uint32_t reserved0;
    uint64_t rsp0;
    uint64_t rsp1;
    uint64_t rsp2;
    uint64_t reserved1;
    uint64_t ist1;
    uint64_t ist2;
    uint64_t ist3;
    uint64_t ist4;
    uint64_t ist5;
    uint64_t ist6;
    uint64_t ist7;
    uint64_t reserved2;
    uint16_t reserved3;
    uint16_t io_map_base;
} amd64_tss_t;

#define GDT_ENTRY_COUNT 7

/// Descriptor tables and kernel interrupt stack.
typedef struct [[gnu::aligned(16)]] {
    gdt_desc_t gdt[GDT_ENTRY_COUNT];
    amd64_tss_t tss;
    uint8_t interrupt_stack[16 * 1024];
    dtr_t gdtr;
} gdttss_t;

static inline void lgdt(dtr_t *gdtr) {
    __asm__ volatile(
        "lgdt (%0)\n"
        "pushq $0x08\n"
        "lea 1f(%%rip), %%rax\n"
        "pushq %%rax\n"
        "lretq\n"
        "1:\n"
        "movw $0x10, %%ax\n"
        "movw %%ax, %%ds\n"
        "movw %%ax, %%es\n"
        "movw %%ax, %%fs\n"
        "movw %%ax, %%gs\n"
        "movw %%ax, %%ss\n"
        :
        : "r"(gdtr)
        : "rax"
    );
}

static inline void ltr(uint16_t tss_selector) {
    __asm__ volatile("ltr %0":: "r"(tss_selector));
}

// ==================== Descriptor Tables: Interrupts ====================

struct [[gnu::packed]] arch_context {
    uint64_t r15;
    uint64_t r14;
    uint64_t r13;
    uint64_t r12;
    uint64_t r11;
    uint64_t r10;
    uint64_t r9;
    uint64_t r8;
    uint64_t rdi;
    uint64_t rsi;
    uint64_t rbp;
    uint64_t rbx;
    uint64_t rdx;
    uint64_t rcx;
    uint64_t rax;

    uint64_t intno;
    uint64_t error_code;
    uint64_t rip;
    uint64_t cs;
    uint64_t rflags;
    uint64_t rsp;
    uint64_t ss;
};

typedef struct [[gnu::packed]] {
    uint16_t isr_low;
    uint16_t kcode_selector;
    uint8_t  ist;
    uint8_t  attributes;
    uint16_t isr_mid;
    uint32_t isr_high;
    uint32_t reserved;
} idt_entry_t;

// Pre-built kernel mode "interrupt" gate entry
// For userland calls, use syscall/sysret (way faster)
#define IDT_KINT_ENTRY(ist_) {                           \
        .isr_low = (uint64_t)ist_ & 0xFFFF,              \
        .kcode_selector = GDT_CODE64_OFF,                \
        .ist = 0,                                        \
        .attributes = 0x8E,                              \
        .isr_mid = ((uint64_t)ist_ >> 16) & 0xFFFF,      \
        .isr_high = ((uint64_t)ist_ >> 32) & 0xFFFF'FFFF, \
        .reserved = 0,                                   \
    }

static inline void lidt(void *idtr) {
    __asm__ volatile("lidt (%0)":: "r"(idtr));
}

// ================ Memory Management Unit ================

#define PTE_PRESENT   (1 << 0)
#define PTE_WRITE     (1 << 1)
#define PTE_USER      (1 << 2)
#define PTE_PWT       (1 << 3)
#define PTE_PCD       (1 << 4)
#define PTE_PS        (1 << 7)
#define PTE_PAT       (1 << 7)
#define PTE_PAT_LARGE (1 << 12)
#define PTE_XD        (1ull << 63)

#define PTE_ADDRMASK 0x000f'ffff'ffff'f000ull
#define PTE_GETADDR(VALUE)  ((VALUE) & PTE_ADDRMASK)
#define PTE_GETFLAGS(VALUE) ((VALUE) & ~PTE_ADDRMASK)

#define PML4_ENTRY(vaddr) (((vaddr) >> 39) & 0x1FF)
#define PML3_ENTRY(vaddr) (((vaddr) >> 30) & 0x1FF)
#define PML2_ENTRY(vaddr) (((vaddr) >> 21) & 0x1FF)
#define PML1_ENTRY(vaddr) (((vaddr) >> 12) & 0x1FF)

static inline void load_cr3(uint64_t cr3) {
    __asm__ volatile("mov %0, %%cr3":: "r"(cr3));
}

static inline uint64_t read_cr3() {
    uint64_t cr3;
    __asm__ volatile("mov %%cr3, %0": "=r"(cr3));
    return cr3;
}

static inline void invlpg(uint64_t addr) {
    __asm__ volatile("invlpg (%0)":: "r"(addr) : "memory");
}

// =================== CPU control ====================

static inline void sti() { __asm__ volatile("sti"); }
static inline void cli() { __asm__ volatile("cli"); }
static inline void hlt() { __asm__ volatile("hlt"); }

// @brief Set IP to a specific address without pushing the return address on the
// stack.
static inline void jmp(void *addr) { __asm__ volatile("jmp *%0":: "r"(addr)); }

// ================== Implementations ==================

#define LAPIC_ALL_HARTS        0xFFEF'FEFF
#define LAPIC_ALL_HARTS_BUT_ME 0xFDEF'DEFD

typedef struct {
    gdttss_t     gdttss;
    amd64_tss_t *tss;

    bool     tlb_ready;
    uint64_t tlb_generation;
} mp_hart_amd64_t;

ngstatus_t tlb_init();
void       tlb_init_current_hart();

gdttss_t *gdttss_early();
void gdttss_init(gdttss_t *ctx);

void pic_disable();

ngstatus_t rtc_init();

struct limine_mp_info;
void mp_ap_entry_amd64(struct limine_mp_info *info);
[[noreturn]] void mp_ap_entry(struct limine_mp_info *info);
ngstatus_t tsc_init();

ngstatus_t lapic_init_current_cpu();
uint32_t   lapic_id();
void       lapic_eoi();
ngstatus_t lapic_ipi(uint32_t dest_apic_id, uint8_t vector);
