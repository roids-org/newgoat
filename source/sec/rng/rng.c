#include <limine.h>
#include <ng/abort.h>
#include <ng/arch.h>
#include <ng/log.h>
#include <ng/mm/baseops.h>
#include <ng/sec/algo_chacha20.h>
#include <ng/sec/rng.h>
#include <ng/sec/rng_epool.h>
#include <ng/sync/spinlock.h>
#include <ng/time.h>
#include <stdcountof.h>
#include <stddefer.h>

#define KLOG_COMPONENT "k/sec/rng"

// Extension: fast-key-erasure ChaCha20
// (https://blog.cr.yp.to/20170723-random.html). Each chunk is generated with
// the current key, starting at block 0; the first 32 bytes of block 0 become
// the next key and are never output.
#define RNG_CHUNK_SIZE   4096
#define RNG_RESEED_BYTES (1024 * 1024)

#define RNG_SOURCE_BOOT     EPOOL_SOURCE_ID("LDRETRPY")
#define RNG_SOURCE_HARDWARE EPOOL_SOURCE_ID("HWETRPY")
#define RNG_SOURCE_JITTER   EPOOL_SOURCE_ID("JITTER0")

#define RNG_HWENTROPY_SIZE 64

#define RNG_JITTER_BATCHES     8
#define RNG_JITTER_BATCH_SIZE  32
#define RNG_JITTER_BUFFER_SIZE 4096
#define RNG_JITTER_TOUCHES     64

static const char RNG_EPOOL_CONTEXT[] = "newgoat rng chacha20 key";

// Every chunk uses a fresh key, so a fixed nonce never repeats a (key, nonce)
// pair.
static const uint8_t RNG_NONCE[CHACHA20_NONCE_SIZE] = {};

typedef struct {
    spinlock_t lock;
    uint8_t    key[CHACHA20_KEY_SIZE];
    uint64_t   bytes_since_reseed;
    bool       seeded;
} rng_state_t;

static rng_state_t      g_rng = { .lock = SPINLOCK_INIT };
static volatile uint8_t rng_jitter_buffer[RNG_JITTER_BUFFER_SIZE];

[[gnu::used, gnu::section(".limine_requests")]]
static volatile struct limine_entropy_request bootentropy = {
    .id          = LIMINE_ENTROPY_REQUEST_ID,
    .value_count = 8,
};

static bool rng_feed_hwentropy() {
    uint8_t entropy[RNG_HWENTROPY_SIZE];
    defer { memzero_explicit(entropy, sizeof(entropy)); }

    auto status = arch_random(entropy, sizeof(entropy));
    if (status != NGS_OK) {
        klwarn("Could not get hardware entropy: %s", ngstatus_string(status));
        return false;
    }

    status = epool_add_trusted(epool_global(), RNG_SOURCE_HARDWARE, entropy,
                               sizeof(entropy));
    if (status != NGS_OK) {
        klwarn("Could not feed hardware entropy to the RNG epool: %s",
               ngstatus_string(status));
        return false;
    }

    return true;
}

static bool rng_feed_boomentropy() {
    auto response = bootentropy.response;
    if (!response || !response->values) {
        klwarn("Could not feed boot entropy to the RNG epool: Limine didn't "
               "give entropy.");
        return false;
    }

    if (response->value_count != bootentropy.value_count) {
        klwarn("Could not feed boot entropy to the RNG epool: Limine didn't "
               "give the requested entropy value count.");
        return false;
    }

    auto size   = sizeof(uint64_t) * response->value_count;
    auto status = epool_add_trusted(epool_global(), RNG_SOURCE_BOOT,
                                    response->values, size);
    if (status != NGS_OK) {
        klwarn("Could not feed boot entropy to the RNG epool: %s",
               ngstatus_string(status));
        return false;
    }

    memzero_explicit(response->values, size);
    response->value_count   = 0;
    bootentropy.value_count = 0;
    return true;
}

static uint64_t rng_sample_jitter(size_t *index) {
    auto start = time_ticks();

    // Port I/O timing varies with the chipset and, in a VM, with the host.
    arch_io_wait();
    for (size_t touch = 0; touch < RNG_JITTER_TOUCHES; touch++) {
        *index = (*index + 67 + (start & 63)) % RNG_JITTER_BUFFER_SIZE;
        rng_jitter_buffer[*index] += (uint8_t)start;
    }

    return time_ticks() - start;
}

// Untrusted: without health tests, a stuck or coarse clock source would go
// unnoticed.
static void rng_feed_jitter() {
    uint64_t deltas[RNG_JITTER_BATCH_SIZE];
    defer { memzero_explicit(deltas, sizeof(deltas)); }

    if (!time_ticks()) {
        klwarn("Could not feed timing jitter to the RNG epool: no clock "
               "source");
        return;
    }

    size_t index = 0;
    for (size_t batch = 0; batch < RNG_JITTER_BATCHES; batch++) {
        for (size_t i = 0; i < countof(deltas); i++) {
            deltas[i] = rng_sample_jitter(&index);
        }

        auto status = epool_add(epool_global(), RNG_SOURCE_JITTER, deltas,
                                sizeof(deltas));
        if (status != NGS_OK) {
            klwarn("Could not feed timing jitter to the RNG epool: %s",
                   ngstatus_string(status));
            return;
        }
    }
}

static ngstatus_t rng_reseed_locked() {
    uint8_t fresh[CHACHA20_KEY_SIZE];
    defer { memzero_explicit(fresh, sizeof(fresh)); }

    auto status =
        epool_extract(epool_global(), RNG_EPOOL_CONTEXT, fresh, sizeof(fresh));
    if (status != NGS_OK) return status;

    for (size_t i = 0; i < sizeof(fresh); i++) g_rng.key[i] ^= fresh[i];

    g_rng.bytes_since_reseed = 0;
    g_rng.seeded             = true;
    return NGS_OK;
}

static void rng_generate_locked(uint8_t *dst, size_t len) {
    uint8_t block[CHACHA20_BLOCK_SIZE];
    defer { memzero_explicit(block, sizeof(block)); }

    chacha20_block(g_rng.key, 0, RNG_NONCE, block);

    size_t head = CHACHA20_BLOCK_SIZE - CHACHA20_KEY_SIZE;
    if (head > len) head = len;
    memcpy(dst, block + CHACHA20_KEY_SIZE, head);

    if (len > head) {
        // Keystream from block 1 onwards, written straight into dst.
        // Can't fail: pointers are valid and the counter can't wrap.
        memset(dst + head, 0, len - head);
        (void)chacha20_xor(g_rng.key, 1, RNG_NONCE, dst + head, dst + head,
                           len - head);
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
    if (g_rng.bytes_since_reseed >= RNG_RESEED_BYTES) (void)rng_reseed_locked();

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

ngstatus_t rng_reseed() {
    scoped_spinlock_irqsr(&g_rng.lock);
    return rng_reseed_locked();
}

void rng_init() {
    auto status = chacha20_selftest();
    if (status != NGS_OK) {
        kabort("ChaCha20 self-test failed: %s", ngstatus_string(status));
    }

    status = epool_init(epool_global());
    if (status != NGS_OK) {
        kabort("Couldn't initialize the RNG epool: %s",
               ngstatus_string(status));
    }

    auto boot_seeded = rng_feed_boomentropy();
    auto hw_seeded   = rng_feed_hwentropy();
    rng_feed_jitter();

    if (!boot_seeded && !hw_seeded) {
        klcrit("The RNG has no trusted seed: random numbers are unavailable.");
    } else if (!hw_seeded) {
        klcrit("Limine's boot entropy is the only trusted RNG seed: random "
               "numbers are only as unpredictable as the bootloader made "
               "them.");
    }
}
