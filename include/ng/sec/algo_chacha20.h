#pragma once

#include <ng/status.h>
#include <stddef.h>
#include <stdint.h>

// ChaCha20 with a 64-bit block counter and a 64-bit nonce, as described in
// RFC 8439 §2.8 note 1: state word 12 is the low half of the counter, word 13
// the high half, and words 14-15 hold the nonce.

#define CHACHA20_KEY_SIZE   32
#define CHACHA20_NONCE_SIZE 8
#define CHACHA20_BLOCK_SIZE 64

void chacha20_block(const uint8_t key[CHACHA20_KEY_SIZE],
                    uint64_t counter,
                    const uint8_t nonce[CHACHA20_NONCE_SIZE],
                    uint8_t out[CHACHA20_BLOCK_SIZE]);

ngstatus_t chacha20_xor(const uint8_t key[CHACHA20_KEY_SIZE],
                        uint64_t counter,
                        const uint8_t nonce[CHACHA20_NONCE_SIZE],
                        const void *in,
                        void *out,
                        size_t n);

ngstatus_t chacha20_selftest();
