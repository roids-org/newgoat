#include <ng/align.h>
#include <ng/util/bitmap.h>

#define BITMAP_WORD_BITS 64

static uint64_t bitmap_word_mask(uint64_t bit, uint64_t count) {
    if (!count || bit >= BITMAP_WORD_BITS) return 0;
    if (count >= BITMAP_WORD_BITS - bit) return UINT64_MAX << bit;

    return ((1ull << count) - 1) << bit;
}

// Saturates to UINT64_MAX, which is past the end of any bitmap.
static uint64_t bitmap_align_up(uint64_t value, uint64_t alignment) {
    auto remainder = value % alignment;
    if (!remainder) return value;
    if (value > UINT64_MAX - (alignment - remainder)) return UINT64_MAX;

    return value + alignment - remainder;
}

// Gives the first matching bit of start's word, or the start of the next word.
static uint64_t bitmap_skip(const bitmap_t *bitmap, uint64_t start,
                            bool value) {
    auto word       = start / BITMAP_WORD_BITS;
    auto bits       = value ? bitmap->words[word] : ~bitmap->words[word];
    auto candidates = bits & (UINT64_MAX << (start % BITMAP_WORD_BITS));

    if (!candidates) return (word + 1) * BITMAP_WORD_BITS;

    return word * BITMAP_WORD_BITS + (uint64_t)__builtin_ctzll(candidates);
}

static uint64_t bitmap_find_run_in_range(const bitmap_t *bitmap, uint64_t start,
                                         uint64_t end, uint64_t count,
                                         uint64_t alignment, bool value) {
    auto unit = bitmap_align_up(start, alignment);

    while (unit < end) {
        if (bitmap_get(bitmap, unit) != value) {
            unit = bitmap_align_up(bitmap_skip(bitmap, unit, value), alignment);
            continue;
        }

        auto probe = unit;
        while (probe < end && probe - unit < count &&
               bitmap_get(bitmap, probe) == value) {
            probe++;
        }
        if (probe - unit == count) return unit;

        unit = bitmap_align_up(probe, alignment);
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

    auto word = &bitmap->words[index / BITMAP_WORD_BITS];
    auto mask = 1ull << (index % BITMAP_WORD_BITS);

    if (value) *word |= mask;
    else       *word &= ~mask;
}

void bitmap_set_all(bitmap_t *bitmap, bool value) {
    if (!bitmap || !bitmap->words) return;

    auto     full_words = bitmap->bit_count / BITMAP_WORD_BITS;
    auto     tail       = bitmap->bit_count % BITMAP_WORD_BITS;
    uint64_t fill       = value ? UINT64_MAX : 0;

    for (uint64_t i = 0; i < full_words; i++) bitmap->words[i] = fill;

    if (tail) bitmap->words[full_words] = value ? (1ull << tail) - 1 : 0;
}

void bitmap_set_range(bitmap_t *bitmap, uint64_t start, uint64_t end,
                      bool value) {
    if (!bitmap || !bitmap->words || start >= end) return;
    if (start >= bitmap->bit_count) return;
    if (end > bitmap->bit_count) end = bitmap->bit_count;

    while (start < end) {
        auto word  = &bitmap->words[start / BITMAP_WORD_BITS];
        auto bit   = start % BITMAP_WORD_BITS;
        auto count = end - start;
        if (count > BITMAP_WORD_BITS - bit) count = BITMAP_WORD_BITS - bit;

        auto mask = bitmap_word_mask(bit, count);
        if (value) *word |= mask;
        else       *word &= ~mask;

        start += count;
    }
}

bool bitmap_range_is(const bitmap_t *bitmap, uint64_t start, uint64_t end,
                     bool value) {
    if (!bitmap || !bitmap->words || start >= end) return false;
    if (start >= bitmap->bit_count || end > bitmap->bit_count) return false;

    while (start < end) {
        auto word  = &bitmap->words[start / BITMAP_WORD_BITS];
        auto bit   = start % BITMAP_WORD_BITS;
        auto count = end - start;
        if (count > BITMAP_WORD_BITS - bit) count = BITMAP_WORD_BITS - bit;

        auto mask = bitmap_word_mask(bit, count);
        if ((*word & mask) != (value ? mask : 0)) return false;

        start += count;
    }

    return true;
}

uint64_t bitmap_find_run(const bitmap_t *bitmap, uint64_t start, uint64_t count,
                         uint64_t alignment, bool value) {
    if (!bitmap || !bitmap->words || !alignment) return BITMAP_NO_BIT;
    if (!count || count > bitmap->bit_count) return BITMAP_NO_BIT;

    auto length = bitmap->bit_count;
    auto first  = bitmap_align_up(start, alignment);
    if (first >= length) first = 0;

    auto found = bitmap_find_run_in_range(bitmap, first, length, count,
                                          alignment, value);
    if (found != BITMAP_NO_BIT || !first) return found;

    // Runs starting before first may extend past it.
    auto wrap_end = first + count - 1;
    if (wrap_end > length) wrap_end = length;

    return bitmap_find_run_in_range(bitmap, 0, wrap_end, count, alignment,
                                    value);
}
