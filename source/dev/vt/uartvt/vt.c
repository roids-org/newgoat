#include <ng/dev/vt/vt.h>
#include <stddef.h>

#ifdef __x86_64__
#include "../../../arch/amd64/amd64.h"

#define COM1 0x3F8
#endif

static ngstatus_t uartvt_init(vt_t *) {
#ifdef __x86_64__
    outb(COM1 + 1, 0x00);
    outb(COM1 + 3, 0x80);
    outb(COM1 + 0, 0x01);
    outb(COM1 + 1, 0x00);
    outb(COM1 + 3, 0x03);
    outb(COM1 + 2, 0xC7);
    outb(COM1 + 4, 0x0B);
#endif
    return NGS_OK;
}

static ngstatus_t uartvt_putc(vt_t *, uint32_t c) {
#if defined(__x86_64__)
    while (!(inb(COM1 + 5) & 0x20));
    outb(COM1, c);

#elif defined(__riscv) && __riscv_xlen == 64
    register unsigned long a0 __asm__("a0") = (unsigned char)c;
    register unsigned long a7 __asm__("a7") = 1;

    __asm__ volatile(
        "ecall"
        : "+r"(a0)
        : "r"(a7)
        : "memory"
    );
#endif
    return NGS_OK;
}

static ngstatus_t uartvt_puts(vt_t *self, const char *s) {
    if (!self || !self->putc || !s) return NGS_INVALID_PARAMETER;

    for (size_t i = 0; s[i]; i++) {
        auto status = self->putc(self, s[i]);
        if (status != NGS_OK) return status;
    }

    return NGS_OK;
}

vt_t uartvt = {
    .driver_name = "uartvt",
    .init        = uartvt_init,
    .putc        = uartvt_putc,
    .puts        = uartvt_puts,
};
