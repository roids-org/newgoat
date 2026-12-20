#include <limine.h>
#include <ng/abort.h>
#include <ng/log.h>
#include <ng/mm/baseops.h>
#include <ng/mm/pmm.h>
#include <ng/sec/algo_chacha20.h>
#include <ng/sec/rng.h>
#include <ng/sec/rng_epool.h>
#include <ng/sync/spinlock.h>

#define KLOG_COMPONENT "k/sec/rng"

// Extension: fast-key-erasure ChaCha20 (https://blog.cr.yp.to/20170723-random.html).
// Each chunk is generated with the current key, starting at block 0; the first
// 32 bytes of block 0 become the next key and are never output.
#define RNG_CHUNK_SIZE   4096
#define RNG_RESEED_BYTES (1024 * 1024)

static const char RNG_EPOOL_CONTEXT[] = "newgoat rng chacha20 key";

// Every chunk uses a fresh key, so a fixed nonce never repeats a (key, nonce) pair.
static const uint8_t RNG_NONCE[CHACHA20_NONCE_SIZE] = {};

struct rng_state {
    spinlock_t lock;
    uint8_t    key[CHACHA20_KEY_SIZE];
    uint64_t   bytes_since_reseed;
    bool       seeded;
};

static struct rng_state g_rng = { .lock = SPINLOCK_INIT };

[[gnu::used, gnu::section(".limine_requests")]]
static volatile struct limine_entropy_request bootentropy = {
    .id = LIMINE_ENTROPY_REQUEST_ID,
    .value_count = 8, // 8 * 8-byte 64-bit values = 64 bytes
};

#define RNG_HWENTROPY_SIZE 64
static void rng_feed_hwentropy() {
    auto e = (void*)0;
    if (pmm_alloc_bytes(RNG_HWENTROPY_SIZE, &e) != NGS_OK) {
        klwarn("Could not feed hardware entropy to the RNG epool: could not allocate entropy buffer");
        return;
    }

    defer { pmm_free_bytes(e, RNG_HWENTROPY_SIZE); }
    e = hhdmptr(e);

    if (arch_random(e, RNG_HWENTROPY_SIZE) != NGS_OK) {
        klwarn("Could not feed hardware entropy to the RNG epool: arch_random fail");
        return;
    }

    if (epool_add_trusted(epool_global(), 
        0x86, // TODO: 32-bit src_id could be better IMO
        e, RNG_HWENTROPY_SIZE) != NGS_OK) {

        klwarn("Could not feed hardware entropy to the RNG epool: epool_add_trusted fail");
        return;
    }
}

static void rng_feed_boomentropy() {
    if (!bootentropy.response || !bootentropy.response->values) {
        klwarn("Could not feed boot entropy to the RNG epool: Limine didn't give entropy.");
        return;
    }

    if (bootentropy.response->value_count != bootentropy.value_count) {
        klwarn("Could not feed boot entropy to the RNG epool: Limine didn't give the requested entropy value count.");
        return;
    }

    if (epool_add_trusted(epool_global(), 
        0x00,
        bootentropy.response->values, sizeof(uint64_t) * bootentropy.response->value_count) != NGS_OK) {

        klwarn("Could not feed boot entropy to the RNG epool: epool_add_trusted fail");
        return;
    }
}

// Must be called with g_rng.lock held. While unseeded the key is all zeroes,
// so the XOR simply installs the fresh key.
static ngstatus_t rng_reseed_locked() {
    uint8_t fresh[CHACHA20_KEY_SIZE];
    _Defer { memzero_explicit(fresh, sizeof(fresh)); }

    auto status = epool_extract(epool_global(), RNG_EPOOL_CONTEXT, fresh, sizeof(fresh));
    if (status != NGS_OK) return status;

    for (size_t i = 0; i < sizeof(fresh); i++) g_rng.key[i] ^= fresh[i];

    g_rng.bytes_since_reseed = 0;
    g_rng.seeded = true;
    return NGS_OK;
}

// Must be called with g_rng.lock held, with 0 < len <= RNG_CHUNK_SIZE.
static void rng_generate_locked(uint8_t *dst, size_t len) {
    uint8_t block[CHACHA20_BLOCK_SIZE];
    _Defer { memzero_explicit(block, sizeof(block)); }

    chacha20_block(g_rng.key, 0, RNG_NONCE, block);

    size_t head = CHACHA20_BLOCK_SIZE - CHACHA20_KEY_SIZE;
    if (head > len) head = len;
    memcpy(dst, block + CHACHA20_KEY_SIZE, head);

    if (len > head) {
        // Keystream from block 1 onwards, written straight into dst.
        // Can't fail: pointers are valid and the counter can't wrap.
        memset(dst + head, 0, len - head);
        (void) chacha20_xor(g_rng.key, 1, RNG_NONCE, dst + head, dst + head, len - head);
    }

    memcpy(g_rng.key, block, CHACHA20_KEY_SIZE);
}

static ngstatus_t rng_get_chunk(uint8_t *dst, size_t len) {
    scoped_spinlock_irqsr(&g_rng.lock);

    if (!g_rng.seeded) {
        auto status = rng_reseed_locked();
        if (status != NGS_OK) return status;
    }

    // If the reseed fails, keep the current key: it is still secret, and the
    // reseed is retried on the next chunk since the byte count isn't reset.
    if (g_rng.bytes_since_reseed >= RNG_RESEED_BYTES) rng_reseed_locked();

    rng_generate_locked(dst, len);
    g_rng.bytes_since_reseed += len;
    return NGS_OK;
}

ngstatus_t rng_get(void *out, size_t n) {
    if (!out) return NGS_INVALID_PARAMETER;

    uint8_t *dst = out;
    while (n > 0) {
        size_t len = n < RNG_CHUNK_SIZE ? n : RNG_CHUNK_SIZE;

        auto status = rng_get_chunk(dst, len);
        if (status != NGS_OK) return status;

        dst += len;
        n   -= len;
    }

    return NGS_OK;
}

ngstatus_t rng_getu64(uint64_t *out) {
    return rng_get(out, sizeof(*out));
}

ngstatus_t rng_getu32(uint32_t *out) {
    return rng_get(out, sizeof(*out));
}

void rng_reseed() {
    scoped_spinlock_irqsr(&g_rng.lock);
    rng_reseed_locked();
}

void rng_init() {
    auto status = chacha20_selftest();
    if (status != NGS_OK) kabort("ChaCha20 self-test failed: %s", ngstatus_string(status));

    epool_init(epool_global());

    rng_feed_boomentropy();
    rng_feed_hwentropy();
}