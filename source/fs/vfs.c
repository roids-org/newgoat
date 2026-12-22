#include <ng/mm/baseops.h>
#include <ng/mm/pmm.h>
#include <ng/vfs.h>
#include <ng/util/string.h>
#include <stddefer.h>

#define KLOG_COMPONENT "k/fs/vfs"

vnode_t      *vn_root;
vfs_fstype_t *vfs_fstypes_head;
vfs_fstype_t *vfs_fstypes_tail;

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

ngstatus_t vfs_init() {
    vn_root = &vfs_root_vnode;
    return NGS_OK;
}

void vfs_register_fs(vfs_fstype_t *type) {
    if (!type) return;

    type->prev = vfs_fstypes_tail;
    type->next = nullptr;

    if (!vfs_fstypes_head && !vfs_fstypes_tail) {
        vfs_fstypes_head = type;
        vfs_fstypes_tail = type;
    } else {
        vfs_fstypes_tail->next = type;
        vfs_fstypes_tail = type;
    }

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

ngstatus_t vfs_mount(const char type[15], vnode_t *tgt,
    const vfs_source_t *source, const cred_t *cred) {

    if (!tgt || tgt->v_vfsmountedhere  ||
        tgt->v_type != VNODE_DIRECTORY ||
        !source || !cred || !strisvalid(type, 16))
        return NGS_INVALID_PARAMETER;

    vnode_get(tgt);

    auto t = vfs_fstypes_head;
    auto found = false;
    while (t) {
        if (strcmp(type, t->name) == 0) {
            found = true;
            break;
        }

        t = t->next;
    }

    if (!found) {
        vnode_put(tgt);
        return NGS_NOT_FOUND;
    }

    vfs_t *vfs;
    auto status = pmm_alloc_bytes(sizeof(vfs_t), (void**)&vfs);
    if (status != NGS_OK) {
        vnode_put(tgt);
        return status;
    }
    vfs = hhdmptr(vfs);
    memzero_explicit(vfs, sizeof(vfs_t));
    vfs->vfs_op = t->ops;

    status = vfs->vfs_op->vfs_mount(vfs, source);
    if (status != NGS_OK) {
        vnode_put(tgt);
        pmm_free_bytes(physptr(vfs), sizeof(vfs_t));
        return status;
    }

    tgt->v_vfsmountedhere = vfs;
    vfs->vfs_vnodecovered = tgt;

    return NGS_OK;
}

void vnode_get(vnode_t *v) {
    __atomic_add_fetch(&v->v_refcount, 1, __ATOMIC_RELAXED);
}

void vnode_put(vnode_t *v) {
    if (__atomic_sub_fetch(&v->v_refcount, 1, __ATOMIC_ACQ_REL) == 0 &&
        v->v_op->vn_inactive)
        v->v_op->vn_inactive(v);
}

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

static ngstatus_t vfs_lookup_step(vnode_t *dir,
    const char *name,
    const cred_t *cred,
    vnode_t **out) {

    if (dir->v_type != VNODE_DIRECTORY) return NGS_NOT_FOUND;
    if (!dir->v_op->vn_lookup) return NGS_NOT_IMPLEMENTED;

    vnode_t *next;
    auto status =dir->v_op->vn_lookup(dir,
        name, &next,
        cred);
    if (status != NGS_OK)
        return status;

    status = vfs_cross_mounts(&next);
    if (status != NGS_OK)
        return status;

    *out = next;
    return NGS_OK;
}

ngstatus_t vfs_lookup(vnode_t *parent, const char *path, const cred_t *cred,
                      vnode_t **out) {
    if (!path || !cred || !out) return NGS_INVALID_PARAMETER;
    if (!path[0]) return NGS_NOT_FOUND;
    if (path[0] == VFS_PATH_SEPARATOR) parent = vn_root;
    if (!parent) return NGS_INVALID_PARAMETER;

    auto copy = strdup(path);
    if (!copy)
        return NGS_FAILURE;
    auto copy_size = strlen(path) + 1;
    defer { pmm_free_bytes(physptr(copy), copy_size); }

    vnode_get(parent);
    auto node = parent;
    auto cross_status = vfs_cross_mounts(&node);
    if (cross_status != NGS_OK) return cross_status;

    auto save = (char*)nullptr;
    auto name = strtok_r(copy,
        VFS_PATH_SEPARATOR_STR,
        &save);

    for (;name;) {
        vnode_t *next;
        auto status = vfs_lookup_step(node,
            name, cred,
            &next);
        vnode_put(node);

        if (status != NGS_OK)
            return status;

        node = next;
        name = strtok_r(nullptr,
            VFS_PATH_SEPARATOR_STR,
            &save);
    }

    *out = node;
    return NGS_OK;
}

ngstatus_t vfs_open(vnode_t *parent,
    const char   *path,
    int           flags,
    const cred_t *cred,
    vnode_t     **out) {

    if (!path || !cred || !out)
        return NGS_INVALID_PARAMETER;

    if (path[0] == VFS_PATH_SEPARATOR) parent = vn_root;

    if (!parent || parent->v_type != VNODE_DIRECTORY)
        return NGS_INVALID_PARAMETER;

    auto vn = (vnode_t*)nullptr;
    auto status = vfs_lookup(parent, path, cred, &vn);
    if (status != NGS_OK)
        return status;

    if (!vn->v_op->vn_open) goto end;

    status = vn->v_op->vn_open(vn, flags, cred);
    if (status != NGS_OK) {
        vnode_put(vn);
        return status;
    }

end:
    *out = vn;
    return NGS_OK;
}
