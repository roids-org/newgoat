#include "gfxterm_psf.h"

#include <ng/mm/baseops.h>
#include <stdcountof.h>

#define PSF1_MAGIC0 0x36
#define PSF1_MAGIC1 0x04
#define PSF1_MODE512 0x01
#define PSF1_MODEHASTAB 0x02
#define PSF1_MODEHASSEQ 0x04
#define PSF1_STARTSEQ 0xFFFE
#define PSF1_SEPARATOR 0xFFFF

#define PSF2_MAGIC0 0x72
#define PSF2_MAGIC1 0xB5
#define PSF2_MAGIC2 0x4A
#define PSF2_MAGIC3 0x86
#define PSF2_HAS_UNICODE_TABLE 0x01
#define PSF2_SEPARATOR 0xFF
#define PSF2_STARTSEQ 0xFE

typedef struct {
    uint16_t magic;
    uint8_t mode;
    uint8_t charsize;
} psf1_header_t;

typedef struct {
    uint8_t magic[4];
    uint32_t version;
    uint32_t headersize;
    uint32_t flags;
    uint32_t length;
    uint32_t charsize;
    uint32_t height;
    uint32_t width;
} psf2_header_t;

static uint16_t read_le16(const uint8_t *p) {
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static uint32_t read_le32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static bool utf8_decode_one(const uint8_t *data, size_t size, size_t *off,
                            uint32_t *cp) {
    if (*off >= size) return false;

    uint8_t b0 = data[*off];
    if (b0 < 0x80) {
        *cp = b0;
        (*off)++;
        return true;
    }

    size_t len = 0;
    uint32_t min = 0;
    if ((b0 & 0xE0) == 0xC0) {
        len = 2;
        min = 0x80;
        *cp = b0 & 0x1F;
    } else if ((b0 & 0xF0) == 0xE0) {
        len = 3;
        min = 0x800;
        *cp = b0 & 0x0F;
    } else if ((b0 & 0xF8) == 0xF0) {
        len = 4;
        min = 0x1'0000;
        *cp = b0 & 0x07;
    } else {
        (*off)++;
        *cp = 0xFFFD;
        return true;
    }

    if (*off + len > size) {
        *off = size;
        *cp = 0xFFFD;
        return true;
    }

    for (size_t i = 1; i < len; i++) {
        uint8_t bx = data[*off + i];
        if ((bx & 0xC0) != 0x80) {
            (*off)++;
            *cp = 0xFFFD;
            return true;
        }
        *cp = (*cp << 6) | (bx & 0x3F);
    }

    if (*cp < min || *cp > 0x10'FFFF || (*cp >= 0xD800 && *cp <= 0xDFFF)) {
        (*off)++;
        *cp = 0xFFFD;
        return true;
    }

    *off += len;
    return true;
}

static void map_codepoint(psf_font_t *font, uint32_t cp, uint32_t glyph) {
    if (cp >= font->unicode_map_size) return;
    if (glyph > 0xFFFE) return;
    if (font->unicode_map[cp] == 0xFFFF) {
        font->unicode_map[cp] = (uint16_t)glyph;
    }
}

static bool build_unicode_map_psf1(psf_font_t *font, size_t table_off,
                                   psf_alloc_t alloc) {
    font->unicode_map_size = 0x11'0000;
    font->unicode_map = alloc.malloc(font->unicode_map_size * sizeof(uint16_t));
    if (!font->unicode_map) return false;
    for (uint32_t i = 0; i < font->unicode_map_size; i++) {
        font->unicode_map[i] = 0xFFFF;
    }

    size_t off = table_off;
    uint32_t glyph = 0;
    bool in_seq = false;

    while (off + 1 < font->size && glyph < font->glyph_count) {
        uint16_t v = read_le16(font->data + off);
        off += 2;

        if (v == PSF1_SEPARATOR) {
            glyph++;
            in_seq = false;
            continue;
        }
        if (v == PSF1_STARTSEQ) {
            in_seq = true;
            continue;
        }
        if (in_seq) continue;
        if (v == 0xFFFE || v == 0xFFFF) continue;
        map_codepoint(font, v, glyph);
    }

    return true;
}

static bool build_unicode_map_psf2(psf_font_t *font, size_t table_off,
                                   psf_alloc_t alloc) {
    font->unicode_map_size = 0x11'0000;
    font->unicode_map = alloc.malloc(font->unicode_map_size * sizeof(uint16_t));
    if (!font->unicode_map) return false;
    for (uint32_t i = 0; i < font->unicode_map_size; i++) {
        font->unicode_map[i] = 0xFFFF;
    }

    size_t off = table_off;
    uint32_t glyph = 0;
    bool in_seq = false;

    while (off < font->size && glyph < font->glyph_count) {
        uint8_t b = font->data[off];
        if (b == PSF2_SEPARATOR) {
            glyph++;
            in_seq = false;
            off++;
            continue;
        }
        if (b == PSF2_STARTSEQ) {
            in_seq = true;
            off++;
            continue;
        }

        uint32_t cp = 0;
        if (!utf8_decode_one(font->data, font->size, &off, &cp)) break;
        if (in_seq) continue;
        map_codepoint(font, cp, glyph);
    }

    return true;
}

bool psf_load(psf_font_t *font, const uint8_t *data, size_t size,
              psf_alloc_t alloc) {
    if (!font || !data || size < 4 || !alloc.malloc) return false;
    memset(font, 0, sizeof(*font));
    font->data = data;
    font->size = size;
    font->unicode_map = nullptr;
    font->unicode_map_size = 0;

    if (data[0] == PSF1_MAGIC0 && data[1] == PSF1_MAGIC1) {
        if (size < sizeof(psf1_header_t)) return false;
        psf1_header_t h;
        h.magic = read_le16(data);
        h.mode = data[2];
        h.charsize = data[3];

        font->glyph_count = (h.mode & PSF1_MODE512) ? 512 : 256;
        font->glyph_size = h.charsize;
        font->width = 8;
        font->height = h.charsize;
        font->bytes_per_line = 1;
        font->has_unicode_table =
            (h.mode & (PSF1_MODEHASTAB | PSF1_MODEHASSEQ)) != 0;

        size_t glyphs_off = sizeof(psf1_header_t);
        size_t glyphs_size = (size_t)font->glyph_count * font->glyph_size;
        if (glyphs_off + glyphs_size > size) return false;

        if (font->has_unicode_table) {
            return build_unicode_map_psf1(font, glyphs_off + glyphs_size,
                                          alloc);
        }
        return true;
    }

    if (data[0] == PSF2_MAGIC0 && data[1] == PSF2_MAGIC1 &&
        data[2] == PSF2_MAGIC2 && data[3] == PSF2_MAGIC3) {
        if (size < sizeof(psf2_header_t)) return false;
        psf2_header_t h;
        for (int i = 0; i < 4; i++) h.magic[i] = data[i];
        h.version = read_le32(data + 4);
        h.headersize = read_le32(data + 8);
        h.flags = read_le32(data + 12);
        h.length = read_le32(data + 16);
        h.charsize = read_le32(data + 20);
        h.height = read_le32(data + 24);
        h.width = read_le32(data + 28);

        if (h.version > 0) return false;
        if (h.headersize < sizeof(psf2_header_t) || h.headersize > size) {
            return false;
        }
        if (h.length == 0 || h.charsize == 0 || h.height == 0 || h.width == 0) {
            return false;
        }

        font->glyph_count = h.length;
        font->glyph_size = h.charsize;
        font->width = h.width;
        font->height = h.height;
        font->bytes_per_line = (h.width + 7) / 8;
        font->has_unicode_table = (h.flags & PSF2_HAS_UNICODE_TABLE) != 0;

        if (font->bytes_per_line == 0 ||
            font->height > UINT32_MAX / font->bytes_per_line) {
            return false;
        }
        if (font->glyph_size < font->bytes_per_line * font->height) {
            return false;
        }

        size_t glyphs_size = (size_t)font->glyph_count * font->glyph_size;
        if (glyphs_size / font->glyph_size != font->glyph_count) return false;
        if ((size_t)h.headersize + glyphs_size > size) return false;

        if (font->has_unicode_table) {
            return build_unicode_map_psf2(
                font, (size_t)h.headersize + glyphs_size, alloc);
        }
        return true;
    }

    return false;
}

uint32_t psf_glyph_for_codepoint(const psf_font_t *font, uint32_t codepoint) {
    if (!font) return 0;

    if (font->unicode_map && codepoint < font->unicode_map_size) {
        uint32_t glyph = font->unicode_map[codepoint];
        if (glyph != 0xFFFF && glyph < font->glyph_count) return glyph;
    } else if (!font->has_unicode_table && codepoint < font->glyph_count) {
        return codepoint;
    }

    uint32_t fallbacks[] = {0xFFFD, '?', 0};
    for (size_t i = 0; i < countof(fallbacks); i++) {
        uint32_t cp = fallbacks[i];
        if (font->unicode_map && cp < font->unicode_map_size) {
            uint32_t glyph = font->unicode_map[cp];
            if (glyph != 0xFFFF && glyph < font->glyph_count) return glyph;
        } else if (cp < font->glyph_count) {
            return cp;
        }
    }

    return 0;
}

const uint8_t *psf_glyph_bitmap(const psf_font_t *font, uint32_t glyph) {
    if (!font || !font->data || glyph >= font->glyph_count) return nullptr;
    size_t off = (font->data[0] == PSF1_MAGIC0 && font->data[1] == PSF1_MAGIC1)
        ? sizeof(psf1_header_t)
        : (size_t)read_le32(font->data + 8);
    off += (size_t)glyph * font->glyph_size;
    if (off + font->glyph_size > font->size) return nullptr;
    return font->data + off;
}
