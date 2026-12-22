#include <ng/util/cred.h>

static const cred_t cred_root_ = { 0, 0 };
static const cred_t cred_kern_ = { UINT32_MAX - 2, UINT32_MAX - 2 };

const cred_t *cred_root = &cred_root_; // UID 0; GID 0
const cred_t *cred_kern = &cred_kern_; // UID (UINT32_MAX-2); GID (UINT32_MAX-2)
