#include "gfxterm_psf.h"
#include <ng/mm/baseops.h>
#include <stdcountof.h>

#define PSF1_MAGIC        0x0436
#define PSF1_MODE512      0x01
#define PSF1_MODEHASTAB   0x02
#define PSF1_MODEHASSEQ   0x04
#define PSF1_STARTSEQ     0xFFFE
#define PSF1_SEPARATOR    0xFFFF

#define PSF2_MAGIC             0x864A'B572
#define PSF2_HAS_UNICODE_TABLE 0x01
#define PSF2_SEPARATOR         0xFF
#define PSF2_STARTSEQ          0xFE

#define PSF_CODEPOINT_COUNT 0x11'0000
#define PSF_NO_GLYPH        0xFFFF

#define UTF8_REPLACEMENT_CHAR 0xFFFD

typedef struct {
    uint16_t magic;
    uint8_t  mode;
    uint8_t  charsize;
} psf1_header_t;

static_assert(sizeof(psf1_header_t) == 4);

typedef struct {
    uint32_t magic;
    uint32_t version;
    uint32_t headersize;
    uint32_t flags;
    uint32_t length;
    uint32_t charsize;
    uint32_t height;
    uint32_t width;
} psf2_header_t;

static_assert(sizeof(psf2_header_t) == 32);

// Returns how many bytes were read. Invalid sequences give
// UTF8_REPLACEMENT_CHAR.
static size_t utf8_decode(const uint8_t *data, size_t size, uint32_t *out_cp) {
    *out_cp = UTF8_REPLACEMENT_CHAR;

    size_t   len;
    uint32_t min;
    uint32_t cp;

    if (data[0] < 0x80) {
        *out_cp = data[0];
        return 1;
    } else if ((data[0] & 0xE0) == 0xC0) {
        len = 2;
        min = 0x80;
        cp  = data[0] & 0x1F;
    } else if ((data[0] & 0xF0) == 0xE0) {
        len = 3;
        min = 0x800;
        cp  = data[0] & 0x0F;
    } else if ((data[0] & 0xF8) == 0xF0) {
        len = 4;
        min = 0x1'0000;
        cp  = data[0] & 0x07;
    } else {
        return 1;
    }

    if (len > size) return size;

    for (size_t i = 1; i < len; i++) {
        if ((data[i] & 0xC0) != 0x80) return 1;

        cp = cp << 6 | (data[i] & 0x3F);
    }

    if (cp < min || cp > 0x10'FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) return 1;

    *out_cp = cp;
    return len;
}

static bool psf_alloc_unicode_map(psf_font_t *font, gfxterm_malloc_t malloc) {
    font->unicode_map = malloc(PSF_CODEPOINT_COUNT * sizeof(uint16_t));
    if (!font->unicode_map) return false;

    for (size_t i = 0; i < PSF_CODEPOINT_COUNT; i++) {
        font->unicode_map[i] = PSF_NO_GLYPH;
    }

    return true;
}

static void psf_map_codepoint(psf_font_t *font, uint32_t cp, uint32_t glyph) {
    if (glyph >= PSF_NO_GLYPH) return;

    // The first glyph wins.
    if (font->unicode_map[cp] == PSF_NO_GLYPH) font->unicode_map[cp] = glyph;
}

// Both formats list each glyph's code points, then its sequences of combining
// code points, which aren't supported.
static void psf1_read_unicode_table(psf_font_t *font, size_t offset) {
    uint32_t glyph       = 0;
    auto     in_sequence = false;

    while (offset + 1 < font->size && glyph < font->glyph_count) {
        uint16_t value;
        memcpy(&value, font->data + offset, sizeof(value));
        offset += sizeof(value);

        if (value == PSF1_SEPARATOR) {
            glyph++;
            in_sequence = false;
        } else if (value == PSF1_STARTSEQ) {
            in_sequence = true;
        } else if (!in_sequence) {
            psf_map_codepoint(font, value, glyph);
        }
    }
}

static void psf2_read_unicode_table(psf_font_t *font, size_t offset) {
    uint32_t glyph       = 0;
    auto     in_sequence = false;

    while (offset < font->size && glyph < font->glyph_count) {
        if (font->data[offset] == PSF2_SEPARATOR) {
            glyph++;
            offset++;
            in_sequence = false;
        } else if (font->data[offset] == PSF2_STARTSEQ) {
            offset++;
            in_sequence = true;
        } else {
            uint32_t cp;
            offset += utf8_decode(font->data + offset, font->size - offset,
                                  &cp);
            if (!in_sequence) psf_map_codepoint(font, cp, glyph);
        }
    }
}

static bool psf1_load(psf_font_t *font, gfxterm_malloc_t malloc) {
    psf1_header_t header;
    memcpy(&header, font->data, sizeof(header));
    if (!header.charsize) return false;

    font->glyphs_offset  = sizeof(header);
    font->glyph_count    = header.mode & PSF1_MODE512 ? 512 : 256;
    font->glyph_size     = header.charsize;
    font->width          = 8;
    font->height         = header.charsize;
    font->bytes_per_line = 1;

    auto glyphs_end = font->glyphs_offset +
                      (size_t)font->glyph_count * font->glyph_size;
    if (glyphs_end > font->size) return false;

    if (!(header.mode & (PSF1_MODEHASTAB | PSF1_MODEHASSEQ))) return true;
    if (!psf_alloc_unicode_map(font, malloc)) return false;

    psf1_read_unicode_table(font, glyphs_end);
    return true;
}

static bool psf2_load(psf_font_t *font, gfxterm_malloc_t malloc) {
    psf2_header_t header;
    if (font->size < sizeof(header)) return false;

    memcpy(&header, font->data, sizeof(header));
    if (header.version > 0) return false;
    if (header.headersize < sizeof(header) || header.headersize > font->size) {
        return false;
    }
    if (!header.length || !header.charsize || !header.height || !header.width) {
        return false;
    }

    font->glyphs_offset  = header.headersize;
    font->glyph_count    = header.length;
    font->glyph_size     = header.charsize;
    font->width          = header.width;
    font->height         = header.height;
    font->bytes_per_line = ((uint64_t)header.width + 7) / 8;

    if (font->glyph_size < (uint64_t)font->bytes_per_line * font->height) {
        return false;
    }

    auto glyphs_size = (uint64_t)font->glyph_count * font->glyph_size;
    if (glyphs_size > font->size - font->glyphs_offset) return false;

    if (!(header.flags & PSF2_HAS_UNICODE_TABLE)) return true;
    if (!psf_alloc_unicode_map(font, malloc)) return false;

    psf2_read_unicode_table(font, font->glyphs_offset + glyphs_size);
    return true;
}

bool psf_load(psf_font_t *font, const uint8_t *data, size_t size,
              gfxterm_malloc_t malloc) {
    uint16_t magic1;
    uint32_t magic2;
    if (!font || !data || size < sizeof(magic2) || !malloc) return false;

    *font = (psf_font_t) { .data = data, .size = size };
    memcpy(&magic1, data, sizeof(magic1));
    memcpy(&magic2, data, sizeof(magic2));

    if (magic1 == PSF1_MAGIC) return psf1_load(font, malloc);
    if (magic2 == PSF2_MAGIC) return psf2_load(font, malloc);

    return false;
}

// Fonts without a Unicode table are indexed by code point.
static bool psf_find_glyph(const psf_font_t *font, uint32_t cp,
                           uint32_t *out_glyph) {
    if (font->unicode_map && cp >= PSF_CODEPOINT_COUNT) return false;

    auto glyph = font->unicode_map ? font->unicode_map[cp] : cp;
    if (font->unicode_map && glyph == PSF_NO_GLYPH) return false;
    if (glyph >= font->glyph_count) return false;

    *out_glyph = glyph;
    return true;
}

uint32_t psf_glyph_for_codepoint(const psf_font_t *font, uint32_t codepoint) {
    const uint32_t candidates[] = { codepoint, UTF8_REPLACEMENT_CHAR, '?', 0 };

    for (size_t i = 0; i < countof(candidates); i++) {
        uint32_t glyph;
        if (psf_find_glyph(font, candidates[i], &glyph)) return glyph;
    }

    return 0;
}

const uint8_t *psf_glyph_bitmap(const psf_font_t *font, uint32_t glyph) {
    if (glyph >= font->glyph_count) return nullptr;

    return font->data + font->glyphs_offset + (size_t)glyph * font->glyph_size;
}
