#include "amd64.h"
#include <ng/mm/baseops.h>
#include <stddefer.h>
#include <stdint.h>

#define ARCH_RAND_RETRIES 10
#define RDSEED_RETRIES    128

static bool rand_init, has_rdrand, has_rdseed;

static void arch_rand_init() {
    if (rand_init) return;

    auto result = cpuid(0, 0);

    uint32_t maxleaf = result.eax;
    if (maxleaf >= 1) {
        result = cpuid(1, 0);
        has_rdrand = result.ecx & (1u << 30);
    }

    if (maxleaf >= 7) {
        result = cpuid(7, 0);
        has_rdseed = result.ebx & (1u << 18);
    }

    rand_init = true;
}

static bool sane(uint64_t v) { return v != 0 && v != ~0ULL; }

static bool rdrand64(uint64_t *out) {
    for (int i = 0; i < ARCH_RAND_RETRIES; i++) {
        uint64_t v;
        defer { memzero_explicit(&v, sizeof v); }
        uint8_t ok;

        __asm__ volatile("rdrand %0; setc %1" : "=r"(v), "=qm"(ok) :: "cc");
        if (ok && sane(v)) {
            *out = v;
            return true;
        }
    }
    return false;
}

static bool rdseed64(uint64_t *out) {
    for (int i = 0; i < RDSEED_RETRIES; i++) {
        uint64_t v;
        defer { memzero_explicit(&v, sizeof v); }
        uint8_t ok;

        __asm__ volatile("rdseed %0; setc %1" : "=r"(v), "=qm"(ok) :: "cc");
        if (ok && sane(v)) {
            *out = v;
            return true;
        }
        __asm__ volatile("pause");
    }
    return false;
}

ngstatus_t arch_random(void *buf, size_t n) {
    if (!buf || !n) return NGS_INVALID_PARAMETER;

    if (!rand_init) arch_rand_init();
    if (!has_rdrand && !has_rdseed) return NGS_UNSUPPORTED;

    const size_t total = n;
    uint8_t *p = buf;

    while (n) {
        uint64_t v;
        defer { memzero_explicit(&v, sizeof v); }

        bool ok = (has_rdseed && rdseed64(&v)) || (has_rdrand && rdrand64(&v));
        if (!ok) {
            memzero_explicit(buf, total);
            memzero_explicit(&v, sizeof v);
            return NGS_NOT_READY;
        }

        size_t k = n < 8 ? n : 8;
        memcpy(p, &v, k);
        p += k; n -= k;
    }

    return NGS_OK;
}
