#include "gfxterm/gfxterm.h"
#include "gfxterm/gfxterm_psf.h"
#include <limine.h>
#include <ng/dev/vt/vt.h>
#include <ng/util/string.h>
#include <stddef.h>
#include <stdint.h>

#define GFXVT_HEAP_SIZE (4 * 1024 * 1024)

[[gnu::used, gnu::section(".limine_requests")]]
static volatile struct limine_framebuffer_request framebuffer_request = {
    .id       = LIMINE_FRAMEBUFFER_REQUEST_ID,
    .revision = 0,
};

static uint8_t    gfxvt_heap[GFXVT_HEAP_SIZE];
static size_t     gfxvt_heap_off;
static gfxterm_t  gfxvt_term;
static psf_font_t gfxvt_font;
static bool       gfxvt_ready;

static const uint8_t gfxvt_spleen_psfu[] = {
#embed "spleen-8x16.psfu"
};

/* Catppuccin Mocha scheme for the gfxvt, if anyone wants it.

static uint32_t ansi_colors[8] = {
    0x0045475A, // Black
    0x00F38BA8, // Red
    0x00A6E3A1, // Green
    0x00F9E2AF, // Yellow
    0x0089B4FA, // Blue
    0x00F5C2E7, // Magenta
    0x0094E2D5, // Cyan
    0x00A6ADC8  // White
};

static uint32_t ansi_bright_colors[8] = {
    0x00585B70, // Bright Black
    0x00F37799, // Bright Red
    0x0089D88B, // Bright Green
    0x00EBD391, // Bright Yellow
    0x0074A8FC, // Bright Blue
    0x00F2AEDE, // Bright Magenta
    0x006BD7CA, // Bright Cyan
    0x00BAC2DE  // Bright White
};

static uint32_t gfxvt_bg = 0x001E1E2E;
static uint32_t gfxvt_fg = 0x00CDD6F4;
*/

static const uint32_t ansi_colors[8] = {
    0x00000000, // Black
    0x00AA0000, // Red
    0x0000AA00, // Green
    0x00AAAA00, // Yellow
    0x000000AA, // Blue
    0x00AA00AA, // Magenta
    0x0000AAAA, // Cyan
    0x00AAAAAA  // White
};

static const uint32_t ansi_bright_colors[8] = {
    0x00555555, // Bright Black
    0x00FF5555, // Bright Red
    0x0055FF55, // Bright Green
    0x00FFFF55, // Bright Yellow
    0x005555FF, // Bright Blue
    0x00FF55FF, // Bright Magenta
    0x0055FFFF, // Bright Cyan
    0x00FFFFFF  // Bright White
};

static const uint32_t gfxvt_bg = 0x00000000;
static const uint32_t gfxvt_fg = 0x00AAAAAA;

// Nothing is ever freed.
static void *gfxvt_malloc(size_t size) {
    size = (size + 15) & ~(size_t)15;
    if (size > GFXVT_HEAP_SIZE - gfxvt_heap_off) return nullptr;

    auto ptr = &gfxvt_heap[gfxvt_heap_off];
    gfxvt_heap_off += size;
    return ptr;
}

static struct limine_framebuffer *gfxvt_find_framebuffer() {
    auto response = framebuffer_request.response;
    if (!response || !response->framebuffers) return nullptr;

    for (size_t i = 0; i < response->framebuffer_count; i++) {
        auto candidate = response->framebuffers[i];
        if (!candidate || !candidate->address) continue;

        if (candidate->bpp == 32 &&
            candidate->memory_model == LIMINE_FRAMEBUFFER_RGB) {
            return candidate;
        }
    }

    return nullptr;
}

static ngstatus_t gfxvt_init(vt_t *) {
    if (gfxvt_ready) return NGS_OK;

    auto framebuffer = gfxvt_find_framebuffer();
    if (!framebuffer) return NGS_NOT_FOUND;

    gfxvt_heap_off = 0;
    if (!psf_load(&gfxvt_font, gfxvt_spleen_psfu, sizeof(gfxvt_spleen_psfu),
                  gfxvt_malloc)) {
        return NGS_EXPECTATION_FAILED;
    }

    gfxterm_fb_t fb = {
        .address          = framebuffer->address,
        .width            = framebuffer->width,
        .height           = framebuffer->height,
        .pitch            = framebuffer->pitch,
        .red_mask_size    = framebuffer->red_mask_size,
        .red_mask_shift   = framebuffer->red_mask_shift,
        .green_mask_size  = framebuffer->green_mask_size,
        .green_mask_shift = framebuffer->green_mask_shift,
        .blue_mask_size   = framebuffer->blue_mask_size,
        .blue_mask_shift  = framebuffer->blue_mask_shift,
    };
    if (!gfxterm_init(&gfxvt_term, fb, gfxvt_malloc, &gfxvt_font, ansi_colors,
                      ansi_bright_colors, gfxvt_fg, gfxvt_bg)) {
        return NGS_EXPECTATION_FAILED;
    }

    gfxvt_ready = true;
    return NGS_OK;
}

static void gfxvt_write_utf8(uint32_t c) {
    char   buf[4];
    size_t len;

    if (c <= 0x7F) {
        buf[0] = (char)c;
        len    = 1;
    } else if (c <= 0x7FF) {
        buf[0] = (char)(0xC0 | (c >> 6));
        buf[1] = (char)(0x80 | (c & 0x3F));
        len    = 2;
    } else if (c <= 0xFFFF) {
        buf[0] = (char)(0xE0 | (c >> 12));
        buf[1] = (char)(0x80 | ((c >> 6) & 0x3F));
        buf[2] = (char)(0x80 | (c & 0x3F));
        len    = 3;
    } else {
        buf[0] = (char)(0xF0 | (c >> 18));
        buf[1] = (char)(0x80 | ((c >> 12) & 0x3F));
        buf[2] = (char)(0x80 | ((c >> 6) & 0x3F));
        buf[3] = (char)(0x80 | (c & 0x3F));
        len    = 4;
    }

    gfxterm_write(&gfxvt_term, buf, len);
}

static ngstatus_t gfxvt_putc(vt_t *, uint32_t c) {
    if (!gfxvt_ready) return NGS_NOT_INITIALIZED;

    gfxvt_write_utf8(c);
    return NGS_OK;
}

static ngstatus_t gfxvt_puts(vt_t *, const char *s) {
    if (!gfxvt_ready) return NGS_NOT_INITIALIZED;
    if (!s)           return NGS_INVALID_PARAMETER;

    gfxterm_write(&gfxvt_term, s, strlen(s));
    return NGS_OK;
}

vt_t gfxvt = {
    .driver_name = "gfxvt",
    .init        = gfxvt_init,
    .putc        = gfxvt_putc,
    .puts        = gfxvt_puts,
};
