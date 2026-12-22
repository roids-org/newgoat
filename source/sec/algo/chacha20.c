// ChaCha20 stream cipher, RFC 8439 §2.1-2.4, using the 64-bit counter / 64-bit
// nonce layout from RFC 8439 §2.8 note 1:
//
//   cccccccc  cccccccc  cccccccc  cccccccc
//   kkkkkkkk  kkkkkkkk  kkkkkkkk  kkkkkkkk
//   kkkkkkkk  kkkkkkkk  kkkkkkkk  kkkkkkkk
//   bbbbbbbb  BBBBBBBB  nnnnnnnn  nnnnnnnn
//
// c = constant, k = key, b = counter (low), B = counter (high), n = nonce.

#include <ng/mm/baseops.h>
#include <ng/sec/algo_chacha20.h>
#include <stdcountof.h>
#include <stddefer.h>

#define CHACHA20_STATE_WORDS   16
#define CHACHA20_DOUBLE_ROUNDS 10

// "expand 32-byte k", RFC 8439 §2.3
static const uint32_t CHACHA20_CONSTANTS[4] = {
    0x6170'7865, 0x3320'646e, 0x7962'2d32, 0x6b20'6574,
};

// Self-test vectors from RFC 8439. They use 96-bit nonces whose first 4 bytes
// are zero, which is the same state as a zero high counter word followed by
// the remaining 8 bytes as the 64-bit nonce.

static const uint8_t SELFTEST_ZERO_KEY[CHACHA20_KEY_SIZE] = {};

static const uint8_t SELFTEST_SEQ_KEY[CHACHA20_KEY_SIZE] = {
    0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07,
    0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f,
    0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17,
    0x18, 0x19, 0x1a, 0x1b, 0x1c, 0x1d, 0x1e, 0x1f,
};

static const uint8_t SELFTEST_JABBER_KEY[CHACHA20_KEY_SIZE] = {
    0x1c, 0x92, 0x40, 0xa5, 0xeb, 0x55, 0xd3, 0x8a,
    0xf3, 0x33, 0x88, 0x86, 0x04, 0xf6, 0xb5, 0xf0,
    0x47, 0x39, 0x17, 0xc1, 0x40, 0x2b, 0x80, 0x09,
    0x9d, 0xca, 0x5c, 0xbc, 0x20, 0x70, 0x75, 0xc0,
};

static const uint8_t SELFTEST_NONCE_2[CHACHA20_NONCE_SIZE] = {
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02,
};

static const uint8_t SELFTEST_NONCE_4A[CHACHA20_NONCE_SIZE] = {
    0x00, 0x00, 0x00, 0x4a, 0x00, 0x00, 0x00, 0x00,
};

// RFC 8439 A.1, test vector #5
static const uint8_t SELFTEST_BLOCK_KEYSTREAM[CHACHA20_BLOCK_SIZE] = {
    0xc2, 0xc6, 0x4d, 0x37, 0x8c, 0xd5, 0x36, 0x37,
    0x4a, 0xe2, 0x04, 0xb9, 0xef, 0x93, 0x3f, 0xcd,
    0x1a, 0x8b, 0x22, 0x88, 0xb3, 0xdf, 0xa4, 0x96,
    0x72, 0xab, 0x76, 0x5b, 0x54, 0xee, 0x27, 0xc7,
    0x8a, 0x97, 0x0e, 0x0e, 0x95, 0x5c, 0x14, 0xf3,
    0xa8, 0x8e, 0x74, 0x1b, 0x97, 0xc2, 0x86, 0xf7,
    0x5f, 0x8f, 0xc2, 0x99, 0xe8, 0x14, 0x83, 0x62,
    0xfa, 0x19, 0x8a, 0x39, 0x53, 0x1b, 0xed, 0x6d,
};

// RFC 8439 §2.4.2
static const uint8_t SELFTEST_SUNSCREEN_PT[] =
    "Ladies and Gentlemen of the class of '99: If I could offer you only one "
    "tip for the future, sunscreen would be it.";

static const uint8_t SELFTEST_SUNSCREEN_CT[] = {
    0x6e, 0x2e, 0x35, 0x9a, 0x25, 0x68, 0xf9, 0x80,
    0x41, 0xba, 0x07, 0x28, 0xdd, 0x0d, 0x69, 0x81,
    0xe9, 0x7e, 0x7a, 0xec, 0x1d, 0x43, 0x60, 0xc2,
    0x0a, 0x27, 0xaf, 0xcc, 0xfd, 0x9f, 0xae, 0x0b,
    0xf9, 0x1b, 0x65, 0xc5, 0x52, 0x47, 0x33, 0xab,
    0x8f, 0x59, 0x3d, 0xab, 0xcd, 0x62, 0xb3, 0x57,
    0x16, 0x39, 0xd6, 0x24, 0xe6, 0x51, 0x52, 0xab,
    0x8f, 0x53, 0x0c, 0x35, 0x9f, 0x08, 0x61, 0xd8,
    0x07, 0xca, 0x0d, 0xbf, 0x50, 0x0d, 0x6a, 0x61,
    0x56, 0xa3, 0x8e, 0x08, 0x8a, 0x22, 0xb6, 0x5e,
    0x52, 0xbc, 0x51, 0x4d, 0x16, 0xcc, 0xf8, 0x06,
    0x81, 0x8c, 0xe9, 0x1a, 0xb7, 0x79, 0x37, 0x36,
    0x5a, 0xf9, 0x0b, 0xbf, 0x74, 0xa3, 0x5b, 0xe6,
    0xb4, 0x0b, 0x8e, 0xed, 0xf2, 0x78, 0x5e, 0x42,
    0x87, 0x4d,
};

// RFC 8439 A.2, test vector #3
static const uint8_t SELFTEST_JABBER_PT[] =
    "'Twas brillig, and the slithy toves\n"
    "Did gyre and gimble in the wabe:\n"
    "All mimsy were the borogoves,\n"
    "And the mome raths outgrabe.";

static const uint8_t SELFTEST_JABBER_CT[] = {
    0x62, 0xe6, 0x34, 0x7f, 0x95, 0xed, 0x87, 0xa4,
    0x5f, 0xfa, 0xe7, 0x42, 0x6f, 0x27, 0xa1, 0xdf,
    0x5f, 0xb6, 0x91, 0x10, 0x04, 0x4c, 0x0d, 0x73,
    0x11, 0x8e, 0xff, 0xa9, 0x5b, 0x01, 0xe5, 0xcf,
    0x16, 0x6d, 0x3d, 0xf2, 0xd7, 0x21, 0xca, 0xf9,
    0xb2, 0x1e, 0x5f, 0xb1, 0x4c, 0x61, 0x68, 0x71,
    0xfd, 0x84, 0xc5, 0x4f, 0x9d, 0x65, 0xb2, 0x83,
    0x19, 0x6c, 0x7f, 0xe4, 0xf6, 0x05, 0x53, 0xeb,
    0xf3, 0x9c, 0x64, 0x02, 0xc4, 0x22, 0x34, 0xe3,
    0x2a, 0x35, 0x6b, 0x3e, 0x76, 0x43, 0x12, 0xa6,
    0x1a, 0x55, 0x32, 0x05, 0x57, 0x16, 0xea, 0xd6,
    0x96, 0x25, 0x68, 0xf8, 0x7d, 0x3f, 0x3f, 0x77,
    0x04, 0xc6, 0xa8, 0xd1, 0xbc, 0xd1, 0xbf, 0x4d,
    0x50, 0xd6, 0x15, 0x4b, 0x6d, 0xa7, 0x31, 0xb1,
    0x87, 0xb5, 0x8d, 0xfd, 0x72, 0x8a, 0xfa, 0x36,
    0x75, 0x7a, 0x79, 0x7a, 0xc1, 0x88, 0xd1,
};

typedef struct {
    const uint8_t *key;
    uint64_t       counter;
    const uint8_t *nonce;
    const uint8_t *plaintext;
    const uint8_t *ciphertext;
    size_t         size;
} chacha20_xor_vector_t;

static const chacha20_xor_vector_t SELFTEST_XOR_VECTORS[] = {
    {
        .key        = SELFTEST_SEQ_KEY,
        .counter    = 1,
        .nonce      = SELFTEST_NONCE_4A,
        .plaintext  = SELFTEST_SUNSCREEN_PT,
        .ciphertext = SELFTEST_SUNSCREEN_CT,
        .size       = sizeof(SELFTEST_SUNSCREEN_CT),
    },
    {
        .key        = SELFTEST_JABBER_KEY,
        .counter    = 42,
        .nonce      = SELFTEST_NONCE_2,
        .plaintext  = SELFTEST_JABBER_PT,
        .ciphertext = SELFTEST_JABBER_CT,
        .size       = sizeof(SELFTEST_JABBER_CT),
    },
};

static uint32_t chacha20_rotl(uint32_t v, unsigned n) {
    return (v << n) | (v >> (32 - n));
}

static uint32_t chacha20_load32_le(const uint8_t *p) {
    return (uint32_t)p[0]
         | (uint32_t)p[1] << 8
         | (uint32_t)p[2] << 16
         | (uint32_t)p[3] << 24;
}

static void chacha20_store32_le(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

// RFC 8439 §2.1
static void chacha20_quarter_round(uint32_t *x, size_t a, size_t b, size_t c,
                                   size_t d) {
    x[a] += x[b]; x[d] ^= x[a]; x[d] = chacha20_rotl(x[d], 16);
    x[c] += x[d]; x[b] ^= x[c]; x[b] = chacha20_rotl(x[b], 12);
    x[a] += x[b]; x[d] ^= x[a]; x[d] = chacha20_rotl(x[d], 8);
    x[c] += x[d]; x[b] ^= x[c]; x[b] = chacha20_rotl(x[b], 7);
}

static void chacha20_init_state(uint32_t state[CHACHA20_STATE_WORDS],
                                const uint8_t key[CHACHA20_KEY_SIZE],
                                uint64_t counter,
                                const uint8_t nonce[CHACHA20_NONCE_SIZE]) {
    for (size_t i = 0; i < 4; i++) state[i] = CHACHA20_CONSTANTS[i];
    for (size_t i = 0; i < 8; i++) {
        state[4 + i] = chacha20_load32_le(key + 4 * i);
    }

    state[12] = (uint32_t)counter;
    state[13] = (uint32_t)(counter >> 32);
    state[14] = chacha20_load32_le(nonce);
    state[15] = chacha20_load32_le(nonce + 4);
}

// RFC 8439 §2.3
void chacha20_block(const uint8_t key[CHACHA20_KEY_SIZE],
                    uint64_t counter,
                    const uint8_t nonce[CHACHA20_NONCE_SIZE],
                    uint8_t out[CHACHA20_BLOCK_SIZE]) {
    uint32_t state[CHACHA20_STATE_WORDS];
    uint32_t x[CHACHA20_STATE_WORDS];
    defer {
        memzero_explicit(state, sizeof(state));
        memzero_explicit(x, sizeof(x));
    }

    chacha20_init_state(state, key, counter, nonce);
    memcpy(x, state, sizeof(x));

    for (size_t i = 0; i < CHACHA20_DOUBLE_ROUNDS; i++) {
        // Column rounds
        chacha20_quarter_round(x, 0, 4,  8, 12);
        chacha20_quarter_round(x, 1, 5,  9, 13);
        chacha20_quarter_round(x, 2, 6, 10, 14);
        chacha20_quarter_round(x, 3, 7, 11, 15);

        // Diagonal rounds
        chacha20_quarter_round(x, 0, 5, 10, 15);
        chacha20_quarter_round(x, 1, 6, 11, 12);
        chacha20_quarter_round(x, 2, 7,  8, 13);
        chacha20_quarter_round(x, 3, 4,  9, 14);
    }

    for (size_t i = 0; i < CHACHA20_STATE_WORDS; i++) {
        chacha20_store32_le(out + 4 * i, x[i] + state[i]);
    }
}

// RFC 8439 §2.4. `in` and `out` may be the same buffer, but must not
// otherwise overlap.
ngstatus_t chacha20_xor(const uint8_t key[CHACHA20_KEY_SIZE],
                        uint64_t counter,
                        const uint8_t nonce[CHACHA20_NONCE_SIZE],
                        const void *in,
                        void *out,
                        size_t n) {
    if (!key || !nonce) return NGS_INVALID_PARAMETER;
    if (n == 0) return NGS_OK;
    if (!in || !out) return NGS_INVALID_PARAMETER;

    // Refuse to let the counter wrap around, as that would reuse keystream.
    uint64_t extra_blocks = (n - 1) / CHACHA20_BLOCK_SIZE;
    if (counter > UINT64_MAX - extra_blocks) return NGS_INVALID_PARAMETER;

    const uint8_t *src = in;
    uint8_t *dst = out;

    uint8_t keystream[CHACHA20_BLOCK_SIZE];
    defer { memzero_explicit(keystream, sizeof(keystream)); }

    while (n > 0) {
        chacha20_block(key, counter++, nonce, keystream);

        size_t len = n < CHACHA20_BLOCK_SIZE ? n : CHACHA20_BLOCK_SIZE;
        for (size_t i = 0; i < len; i++) dst[i] = src[i] ^ keystream[i];

        src += len;
        dst += len;
        n   -= len;
    }

    return NGS_OK;
}

static ngstatus_t chacha20_test_vector(const chacha20_xor_vector_t *v) {
    uint8_t buf[CHACHA20_BLOCK_SIZE * 2];
    if (v->size > sizeof(buf)) return NGS_EXPECTATION_FAILED;

    // Encrypt out-of-place
    auto status = chacha20_xor(v->key, v->counter, v->nonce, v->plaintext, buf,
                               v->size);
    if (status != NGS_OK) return status;
    if (memcmp(buf, v->ciphertext, v->size)) return NGS_EXPECTATION_FAILED;

    // Decrypt in-place
    status = chacha20_xor(v->key, v->counter, v->nonce, buf, buf, v->size);
    if (status != NGS_OK) return status;
    if (memcmp(buf, v->plaintext, v->size)) return NGS_EXPECTATION_FAILED;

    return NGS_OK;
}

ngstatus_t chacha20_selftest() {
    uint8_t block[CHACHA20_BLOCK_SIZE];
    chacha20_block(SELFTEST_ZERO_KEY, 0, SELFTEST_NONCE_2, block);
    if (memcmp(block, SELFTEST_BLOCK_KEYSTREAM, sizeof(block))) {
        return NGS_EXPECTATION_FAILED;
    }

    for (size_t i = 0; i < countof(SELFTEST_XOR_VECTORS); i++) {
        auto status = chacha20_test_vector(&SELFTEST_XOR_VECTORS[i]);
        if (status != NGS_OK) return status;
    }

    return NGS_OK;
}
