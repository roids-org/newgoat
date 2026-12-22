#include <ng/align.h>
#include <ng/util/bitmap.h>

#define BITMAP_WORD_BITS 64

static uint64_t bitmap_word_mask(uint64_t bit, uint64_t count) {
    if (!count || bit >= BITMAP_WORD_BITS) return 0;
    if (count >= BITMAP_WORD_BITS - bit) return UINT64_MAX << bit;
    return ((1ull << count) - 1) << bit;
}

static uint64_t bitmap_align_up(uint64_t value, uint64_t alignment) {
    if (!alignment || alignment <= 1) return value;

    uint64_t remainder = value % alignment;
    if (!remainder) return value;
    if (value > UINT64_MAX - (alignment - remainder)) return UINT64_MAX;
    return value + alignment - remainder;
}

static uint64_t bitmap_find_run_in_range(
    const bitmap_t *bitmap,
    uint64_t start,
    uint64_t end,
    uint64_t count,
    uint64_t alignment,
    bool value
) {
    uint64_t unit = bitmap_align_up(start, alignment);
    if (unit == UINT64_MAX) return BITMAP_NO_BIT;

    while (unit < end) {
        if (bitmap_get(bitmap, unit) != value) {
            uint64_t word = unit / BITMAP_WORD_BITS;
            uint64_t bit = unit % BITMAP_WORD_BITS;
            uint64_t raw = bitmap->words[word];
            uint64_t candidates = (value ? raw : ~raw) & (UINT64_MAX << bit);

            if (candidates) {
                unit = word * BITMAP_WORD_BITS +
                    (uint64_t)__builtin_ctzll(candidates);
            }
            else unit = (word + 1) * BITMAP_WORD_BITS;

            unit = bitmap_align_up(unit, alignment);
            if (unit == UINT64_MAX) return BITMAP_NO_BIT;
            continue;
        }

        uint64_t run_start = unit;
        uint64_t probe = unit;

        while (probe < end && probe - run_start < count &&
               bitmap_get(bitmap, probe) == value) {
            probe++;
        }

        if (probe - run_start == count) return run_start;

        unit = bitmap_align_up(probe, alignment);
        if (unit == UINT64_MAX) return BITMAP_NO_BIT;
    }

    return BITMAP_NO_BIT;
}

uint64_t bitmap_size(uint64_t bit_count) {
    return div_round_up(bit_count, BITMAP_WORD_BITS) * sizeof(uint64_t);
}

bool bitmap_get(const bitmap_t *bitmap, uint64_t index) {
    if (!bitmap || !bitmap->words || index >= bitmap->bit_count) return false;
    return (bitmap->words[index / BITMAP_WORD_BITS] >>
            (index % BITMAP_WORD_BITS)) & 1;
}

void bitmap_set(bitmap_t *bitmap, uint64_t index, bool value) {
    if (!bitmap || !bitmap->words || index >= bitmap->bit_count) return;

    uint64_t word = index / BITMAP_WORD_BITS;
    uint64_t bit = index % BITMAP_WORD_BITS;
    uint64_t mask = 1ull << bit;

    if (value) bitmap->words[word] |= mask;
    else bitmap->words[word] &= ~mask;
}

void bitmap_set_all(bitmap_t *bitmap, bool value) {
    if (!bitmap || !bitmap->words) return;

    uint64_t full_words = bitmap->bit_count / BITMAP_WORD_BITS;
    uint64_t tail = bitmap->bit_count % BITMAP_WORD_BITS;
    uint64_t fill = value ? UINT64_MAX : 0;

    for (uint64_t i = 0; i < full_words; i++) bitmap->words[i] = fill;

    if (tail) bitmap->words[full_words] = value ? ((1ull << tail) - 1) : 0;
}

void bitmap_set_range(
    bitmap_t *bitmap,
    uint64_t start,
    uint64_t end,
    bool value
) {
    if (!bitmap || !bitmap->words || start >= end) return;
    if (start >= bitmap->bit_count) return;
    if (end > bitmap->bit_count) end = bitmap->bit_count;

    while (start < end) {
        uint64_t word = start / BITMAP_WORD_BITS;
        uint64_t bit = start % BITMAP_WORD_BITS;
        uint64_t count = end - start;

        if (count > BITMAP_WORD_BITS - bit) count = BITMAP_WORD_BITS - bit;

        uint64_t mask = bitmap_word_mask(bit, count);
        if (value) bitmap->words[word] |= mask;
        else bitmap->words[word] &= ~mask;

        start += count;
    }
}

bool bitmap_range_is(
    const bitmap_t *bitmap,
    uint64_t start,
    uint64_t end,
    bool value
) {
    if (!bitmap || !bitmap->words || start >= end) return false;
    if (start >= bitmap->bit_count || end > bitmap->bit_count) return false;

    while (start < end) {
        uint64_t word = start / BITMAP_WORD_BITS;
        uint64_t bit = start % BITMAP_WORD_BITS;
        uint64_t count = end - start;

        if (count > BITMAP_WORD_BITS - bit) count = BITMAP_WORD_BITS - bit;

        uint64_t mask = bitmap_word_mask(bit, count);
        uint64_t bits = bitmap->words[word] & mask;

        if (value ? bits != mask : bits) return false;

        start += count;
    }

    return true;
}

uint64_t bitmap_find_run(
    const bitmap_t *bitmap,
    uint64_t start,
    uint64_t count,
    uint64_t alignment,
    bool value
) {
    if (!bitmap || !bitmap->words || !alignment) return BITMAP_NO_BIT;
    if (!count || count > bitmap->bit_count) return BITMAP_NO_BIT;

    uint64_t length = bitmap->bit_count;
    if (start >= length) start = 0;

    uint64_t first = bitmap_align_up(start, alignment);
    if (first == UINT64_MAX || first >= length) {
        first = bitmap_align_up(0, alignment);
    }

    if (first == UINT64_MAX || first >= length) return BITMAP_NO_BIT;

    uint64_t found = bitmap_find_run_in_range(
        bitmap, first, length, count, alignment, value
    );
    if (found != BITMAP_NO_BIT) return found;

    uint64_t wrap_start = bitmap_align_up(0, alignment);
    if (wrap_start == UINT64_MAX || wrap_start >= first) return BITMAP_NO_BIT;

    // Runs starting before first may extend past it.
    uint64_t wrap_end = first + count - 1;
    if (wrap_end > length) wrap_end = length;

    return bitmap_find_run_in_range(
        bitmap, wrap_start, wrap_end, count, alignment, value
    );
}
