#include "blake3/blake3.h"
#include <ng/mm/baseops.h>
#include <ng/mm/pmm.h>
#include <ng/sec/rng_epool.h>
#include <ng/sync/spinlock.h>
#include <ng/time.h>
#include <stddefer.h>

#define EPOOL_ADD_MAX     256
#define EPOOL_TRUSTED_MIN 32
#define EPOOL_EXTRACT_MAX 256
#define EPOOL_SEED_SIZE   32

struct epool {
    blake3_hasher h;
    spinlock_t    lock;
    uint64_t      counter;
    volatile bool ready;
};

static epool_t g_pool;

static bool epool_bad(const epool_t *p) {
    return (uintptr_t)p < (hhdm_offset + 0x1000);
}

epool_t *epool_global() { return &g_pool; }

bool epool_ready(const epool_t *p) {
    return !epool_bad(p) && p->ready;
}

ngstatus_t epool_init(epool_t *p) {
    if (epool_bad(p)) return NGS_INVALID_PARAMETER;

    blake3_hasher_init(&p->h);
    spinlock_init(&p->lock);
    p->counter = 0;
    p->ready   = false;

    return NGS_OK;
}

static ngstatus_t epool_mix(epool_t *p, uint64_t src_id, const void *buf,
                            size_t n, bool trusted) {
    if (epool_bad(p) || !buf || n == 0 || n > EPOOL_ADD_MAX) {
        return NGS_INVALID_PARAMETER;
    }
    if (trusted && n < EPOOL_TRUSTED_MIN) return NGS_INVALID_PARAMETER;

    uint64_t ticks = time_ticks();

    scoped_spinlock_irqsr(&p->lock);

    blake3_hasher_update(&p->h, &src_id, sizeof(src_id));
    blake3_hasher_update(&p->h, &ticks, sizeof(ticks));
    blake3_hasher_update(&p->h, buf, n);
    if (trusted) p->ready = true;

    return NGS_OK;
}

ngstatus_t epool_add(epool_t *p, uint64_t src_id, const void *buf, size_t n) {
    return epool_mix(p, src_id, buf, n, false);
}

ngstatus_t epool_add_trusted(epool_t *p, uint64_t src_id, const void *buf,
                             size_t n) {
    return epool_mix(p, src_id, buf, n, true);
}

// One half of the pool's output is the seed, the other half becomes the pool's
// next key: an earlier seed can't be recovered from the pool's current state.
static ngstatus_t epool_draw_seed(epool_t *p, uint8_t *out_seed) {
    uint8_t buf[EPOOL_SEED_SIZE + BLAKE3_KEY_LEN];
    defer { memzero_explicit(buf, sizeof(buf)); }

    scoped_spinlock_irqsr(&p->lock);
    if (!p->ready) return NGS_NOT_READY;

    uint64_t counter = p->counter++;
    blake3_hasher_update(&p->h, &counter, sizeof(counter));
    blake3_hasher_finalize(&p->h, buf, sizeof(buf));

    memzero_explicit(&p->h, sizeof(p->h));
    blake3_hasher_init_keyed(&p->h, buf + EPOOL_SEED_SIZE);

    memcpy(out_seed, buf, EPOOL_SEED_SIZE);
    return NGS_OK;
}

ngstatus_t epool_extract(epool_t *p, const char *ctx, void *out, size_t n) {
    if (epool_bad(p) || !ctx || !out || n == 0 || n > EPOOL_EXTRACT_MAX) {
        return NGS_INVALID_PARAMETER;
    }

    uint8_t       seed[EPOOL_SEED_SIZE];
    blake3_hasher hasher;
    defer {
        memzero_explicit(seed, sizeof(seed));
        memzero_explicit(&hasher, sizeof(hasher));
    }

    auto status = epool_draw_seed(p, seed);
    if (status != NGS_OK) {
        memzero_explicit(out, n);
        return status;
    }

    blake3_hasher_init_derive_key(&hasher, ctx);
    blake3_hasher_update(&hasher, seed, sizeof(seed));
    blake3_hasher_finalize(&hasher, out, n);
    return NGS_OK;
}
