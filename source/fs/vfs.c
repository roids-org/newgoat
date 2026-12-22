#include <ng/log.h>
#include <ng/mm/baseops.h>
#include <ng/mm/pmm.h>
#include <ng/status.h>
#include <ng/util/string.h>
#include <ng/vfs.h>
#include <stddefer.h>

#define KLOG_COMPONENT "k/fs/vfs"

vnode_t *vn_root;

static vfs_fstype_t *vfs_fstypes_head;
static vfs_fstype_t *vfs_fstypes_tail;

static ngstatus_t vfs_root_lookup(vnode_t *, const char *, vnode_t **,
                                  const cred_t *) {
    return NGS_NOT_FOUND;
}

static struct vnops vfs_root_ops = { .vn_lookup = vfs_root_lookup };

static vnode_t vfs_root_vnode = {
    .v_type     = VNODE_DIRECTORY,
    .v_refcount = 1,
    .v_op       = &vfs_root_ops,
};

void vfs_init() {
    vn_root = &vfs_root_vnode;
}

void vfs_register_fs(vfs_fstype_t *type) {
    if (!type) return;

    type->prev = vfs_fstypes_tail;
    type->next = nullptr;

    if (vfs_fstypes_tail) vfs_fstypes_tail->next = type;
    else vfs_fstypes_head = type;
    vfs_fstypes_tail = type;

    klverb("Registered filesystem driver '%s'", type->name);
}

void vfs_unregister_fs(vfs_fstype_t *type) {
    if (!type) return;

    if (type->prev) type->prev->next = type->next;
    else vfs_fstypes_head = type->next;

    if (type->next) type->next->prev = type->prev;
    else vfs_fstypes_tail = type->prev;

    type->prev = nullptr;
    type->next = nullptr;
}

static vfs_fstype_t *vfs_find_fs(const char *name) {
    for (auto type = vfs_fstypes_head; type; type = type->next) {
        if (!strcmp(type->name, name)) return type;
    }

    return nullptr;
}

ngstatus_t vfs_mount(const char *type, vnode_t *tgt,
                     const vfs_source_t *source, const cred_t *cred) {
    if (!type || !tgt || !source || !cred) return NGS_INVALID_PARAMETER;
    if (!strisvalid(type, VFS_FSTYPE_NAME_SIZE)) return NGS_INVALID_PARAMETER;
    if (tgt->v_type != VNODE_DIRECTORY || tgt->v_vfsmountedhere) {
        return NGS_INVALID_PARAMETER;
    }

    auto fstype = vfs_find_fs(type);
    if (!fstype) return NGS_NOT_FOUND;

    auto keep = false;

    void *physical;
    auto status = pmm_alloc_bytes(sizeof(vfs_t), &physical);
    if (status != NGS_OK) return status;
    defer { if (!keep) pmm_free_bytes(physical, sizeof(vfs_t)); }

    vfs_t *vfs = hhdmptr(physical);
    *vfs = (vfs_t) { .vfs_op = fstype->ops };

    status = vfs->vfs_op->vfs_mount(vfs, source);
    if (status != NGS_OK) return status;

    // The mount keeps this reference for as long as it covers the vnode.
    vnode_get(tgt);
    vfs->vfs_vnodecovered = tgt;
    tgt->v_vfsmountedhere = vfs;

    keep = true;
    return NGS_OK;
}

void vnode_get(vnode_t *v) {
    __atomic_add_fetch(&v->v_refcount, 1, __ATOMIC_RELAXED);
}

void vnode_put(vnode_t *v) {
    if (__atomic_sub_fetch(&v->v_refcount, 1, __ATOMIC_ACQ_REL) == 0 &&
        v->v_op->vn_inactive) {
        v->v_op->vn_inactive(v);
    }
}

// Takes over the reference on *v, even on failure.
static ngstatus_t vfs_cross_mounts(vnode_t **v) {
    auto node = *v;
    while (node->v_vfsmountedhere) {
        auto vfs = node->v_vfsmountedhere;
        if (!vfs->vfs_op->vfs_root) {
            vnode_put(node);
            return NGS_NOT_IMPLEMENTED;
        }

        vnode_t *root;
        auto status = vfs->vfs_op->vfs_root(vfs, &root);
        vnode_put(node);
        if (status != NGS_OK) return status;
        node = root;
    }

    *v = node;
    return NGS_OK;
}

static ngstatus_t vfs_lookup_step(vnode_t *dir, const char *name,
                                  const cred_t *cred, vnode_t **out) {
    if (dir->v_type != VNODE_DIRECTORY) return NGS_NOT_FOUND;
    if (!dir->v_op->vn_lookup) return NGS_NOT_IMPLEMENTED;

    vnode_t *next;
    auto status = dir->v_op->vn_lookup(dir, name, &next, cred);
    if (status != NGS_OK) return status;

    status = vfs_cross_mounts(&next);
    if (status != NGS_OK) return status;

    *out = next;
    return NGS_OK;
}

ngstatus_t vfs_lookup(vnode_t *parent, const char *path, const cred_t *cred,
                      vnode_t **out) {
    if (!path || !cred || !out) return NGS_INVALID_PARAMETER;
    if (path[0] == VFS_PATH_SEPARATOR) parent = vn_root;
    if (!parent || parent->v_type != VNODE_DIRECTORY) {
        return NGS_INVALID_PARAMETER;
    }
    if (!path[0]) return NGS_NOT_FOUND;

    auto copy = strdup(path);
    if (!copy) return NGS_FAILURE;
    auto copy_size = strlen(path) + 1;
    defer { pmm_free_bytes(physptr(copy), copy_size); }

    auto node = parent;
    vnode_get(node);
    auto status = vfs_cross_mounts(&node);
    if (status != NGS_OK) return status;

    char *save;
    auto name = strtok_r(copy, VFS_PATH_SEPARATOR_STR, &save);
    while (name) {
        vnode_t *next;
        status = vfs_lookup_step(node, name, cred, &next);
        vnode_put(node);
        if (status != NGS_OK) return status;

        node = next;
        name = strtok_r(nullptr, VFS_PATH_SEPARATOR_STR, &save);
    }

    *out = node;
    return NGS_OK;
}

ngstatus_t vfs_open(vnode_t *parent, const char *path, int flags,
                    const cred_t *cred, vnode_t **out) {
    if (!out) return NGS_INVALID_PARAMETER;

    vnode_t *vn;
    auto status = vfs_lookup(parent, path, cred, &vn);
    if (status != NGS_OK) return status;

    if (vn->v_op->vn_open) {
        status = vn->v_op->vn_open(vn, flags, cred);
        if (status != NGS_OK) {
            vnode_put(vn);
            return status;
        }
    }

    *out = vn;
    return NGS_OK;
}
