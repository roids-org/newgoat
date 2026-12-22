#include "amd64.h"
#include <ng/mm/baseops.h>

static gdttss_t early_gdttss;

gdttss_t *gdttss_early() {
    return &early_gdttss;
}

void gdttss_init(gdttss_t *ctx) {
    if (!ctx) return;

    memset(ctx, 0, sizeof(*ctx));

    ctx->gdt[0] = 0;
    ctx->gdt[1] = GDT_CODE64;
    ctx->gdt[2] = GDT_DATA64;
    ctx->gdt[3] = GDT_DATA64U;
    ctx->gdt[4] = GDT_CODE64U;

    ctx->tss.rsp0 =
        (uintptr_t)(ctx->interrupt_stack + sizeof(ctx->interrupt_stack));
    ctx->tss.io_map_base = sizeof(ctx->tss);

    uint64_t base  = (uintptr_t)&ctx->tss;
    uint64_t limit = sizeof(ctx->tss) - 1;

    ctx->gdt[5] = (limit & 0xFFFF) |
                  (base & 0xFF'FFFF) << 16 |
                  0x89ull << 40 |
                  (limit & 0xF'0000) << 32 |
                  (base & 0xFF00'0000) << 32;
    ctx->gdt[6] = base >> 32;

    ctx->gdtr.address = ctx->gdt;
    ctx->gdtr.size    = sizeof(ctx->gdt) - 1;

    lgdt(&ctx->gdtr);
    ltr(GDT_TSS_OFF);
}
