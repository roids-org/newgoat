#include <ng/mm/pmm.h>
#include <ng/mm/baseops.h>
#include <ng/sec/rng_epool.h>
#include <ng/sync/spinlock.h>
#include <ng/time.h>
#include "blake3/blake3.h"

#define EPOOL_ADD_MAX      256
#define EPOOL_TRUSTED_MIN   32
#define EPOOL_EXTRACT_MAX  256

struct epool {
    blake3_hasher h;
    spinlock_t    lock;
    uint64_t      counter;
    volatile bool ready;
};

static struct epool g_pool;

static inline bool epool_bad(const epool_t *p) {
    return (uintptr_t) p < (hhdm_offset + 0x1000);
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
    p->ready = false;

    return NGS_OK;
}

static ngstatus_t epool_mix(epool_t *p, uint64_t src_id, const void *buf,
                            size_t n, bool trusted) {
    if (epool_bad(p) || !buf || n == 0 || n > EPOOL_ADD_MAX) {
        return NGS_INVALID_PARAMETER;
    }
    if (trusted && n < EPOOL_TRUSTED_MIN) return NGS_INVALID_PARAMETER;

    uint64_t t = time_ticks();

    irq_state_t s;
    spinlock_acquire_irqsave(&p->lock, &s);

    blake3_hasher_update(&p->h, &src_id, sizeof src_id);
    blake3_hasher_update(&p->h, &t, sizeof t);
    blake3_hasher_update(&p->h, buf, n);
    if (trusted) p->ready = true;

    spinlock_release_irqrestore(&p->lock, s);
    return NGS_OK;
}

ngstatus_t epool_add(epool_t *p, uint64_t src_id, const void *buf, size_t n) {
    return epool_mix(p, src_id, buf, n, false);
}

ngstatus_t epool_add_trusted(epool_t *p, uint64_t src_id, const void *buf,
                             size_t n) {
    return epool_mix(p, src_id, buf, n, true);
}

ngstatus_t epool_extract(epool_t *p, const char *ctx, void *out, size_t n) {
    if (epool_bad(p) || !ctx || !out || n == 0 || n > EPOOL_EXTRACT_MAX) {
        return NGS_INVALID_PARAMETER;
    }

    uint8_t buf[64];

    irq_state_t s;
    spinlock_acquire_irqsave(&p->lock, &s);

    if (!p->ready) {
        spinlock_release_irqrestore(&p->lock, s);
        memzero_explicit(out, n);
        return NGS_NOT_READY;
    }

    uint64_t c = p->counter++;
    blake3_hasher_update(&p->h, &c, sizeof c);
    blake3_hasher_finalize(&p->h, buf, sizeof buf);

    memzero_explicit(&p->h, sizeof p->h);
    blake3_hasher_init_keyed(&p->h, buf + 32);

    spinlock_release_irqrestore(&p->lock, s);

    blake3_hasher d;
    blake3_hasher_init_derive_key(&d, ctx);
    blake3_hasher_update(&d, buf, 32);
    blake3_hasher_finalize(&d, out, n);

    memzero_explicit(buf, sizeof buf);
    memzero_explicit(&d, sizeof d);
    return NGS_OK;
}
