#pragma once

#include <stdint.h>

typedef struct cred {
    uint32_t uid;
    uint32_t gid;
} cred_t;

extern const cred_t *cred_root; // UID 0; GID 0
extern const cred_t *cred_kern; // UID (UINT32_MAX-2); GID (UINT32_MAX-2)
