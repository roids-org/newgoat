#include <ng/log.h>
#include <ng/mm/baseops.h>
#include <ng/mm/pmm.h>
#include <ng/status.h>
#include <ng/sync/spinlock.h>
#include <ng/util/string.h>
#include <ng/vfs.h>
#include <stddefer.h>

#define KLOG_COMPONENT "k/fs/vfs"

#define VFS_SYMLINKS_MAX 40

typedef struct vfs_walk {
    vnode_t *node;
    char    *path;
    size_t   path_size;
    char    *rest; // the part of path that is left to look up
    size_t   symlinks;
} vfs_walk_t;

vnode_t *vn_root;

static vfs_fstype_t *vfs_fstypes_head;
static vfs_fstype_t *vfs_fstypes_tail;

// Protects the file system list and every vnode's v_vfsmountedhere. Never call
// a file system with it held.
static spinlock_t vfs_spinlock = SPINLOCK_INIT;

static ngstatus_t vfs_root_lookup(vnode_t *, const char *, vnode_t **,
                                  const cred_t *) {
    return NGS_NOT_FOUND;
}

static ngstatus_t vfs_root_getattr(vnode_t *, vnode_attrs_t *attrs,
                                   const cred_t *) {
    *attrs = (vnode_attrs_t) {
        .va_type  = VNODE_DIRECTORY,
        .va_perms = 0o755,
        .va_nlink = 1,
    };
    return NGS_OK;
}

static struct vnops vfs_root_ops = {
    .vn_lookup  = vfs_root_lookup,
    .vn_getattr = vfs_root_getattr,
};

static vnode_t vfs_root_vnode = {
    .v_type     = VNODE_DIRECTORY,
    .v_refcount = 1,
    .v_op       = &vfs_root_ops,
};

void vfs_init() {
    vn_root = &vfs_root_vnode;
}

static void vfs_link_fs(vfs_fstype_t *type) {
    scoped_spinlock_irqsr(&vfs_spinlock);

    type->prev = vfs_fstypes_tail;
    type->next = nullptr;

    if (vfs_fstypes_tail) vfs_fstypes_tail->next = type;
    else vfs_fstypes_head = type;
    vfs_fstypes_tail = type;
}

void vfs_register_fs(vfs_fstype_t *type) {
    if (!type) return;

    vfs_link_fs(type);
    klverb("Registered filesystem driver '%s'", type->name);
}

void vfs_unregister_fs(vfs_fstype_t *type) {
    if (!type) return;

    scoped_spinlock_irqsr(&vfs_spinlock);

    if (type->prev) type->prev->next = type->next;
    else vfs_fstypes_head = type->next;

    if (type->next) type->next->prev = type->prev;
    else vfs_fstypes_tail = type->prev;

    type->prev = nullptr;
    type->next = nullptr;
}

static vfs_fstype_t *vfs_find_fs(const char *name) {
    scoped_spinlock_irqsr(&vfs_spinlock);

    for (auto type = vfs_fstypes_head; type; type = type->next) {
        if (!strcmp(type->name, name)) return type;
    }

    return nullptr;
}

void vnode_get(vnode_t *v) {
    __atomic_add_fetch(&v->v_refcount, 1, __ATOMIC_RELAXED);
    if (v->v_vfsparent) {
        __atomic_add_fetch(&v->v_vfsparent->vfs_refcount, 1, __ATOMIC_RELAXED);
    }
}

void vnode_put(vnode_t *v) {
    auto vfs = v->v_vfsparent;

    if (__atomic_sub_fetch(&v->v_refcount, 1, __ATOMIC_ACQ_REL) == 0 &&
        v->v_op->vn_inactive) {
        v->v_op->vn_inactive(v);
    }

    // This has to come last: the file system may be unmounted right after.
    if (vfs) __atomic_sub_fetch(&vfs->vfs_refcount, 1, __ATOMIC_RELEASE);
}

static bool vfs_is_privileged(const cred_t *cred) {
    return cred->uid == cred_root->uid || cred->uid == cred_kern->uid;
}

ngstatus_t vfs_access(vnode_t *v, uint16_t mode, const cred_t *cred) {
    if (!v || !cred || (mode & ~S_IRWXU)) return NGS_INVALID_PARAMETER;
    if (vfs_is_privileged(cred)) return NGS_OK;
    if (v->v_op->vn_access) return v->v_op->vn_access(v, mode, cred);
    if (!v->v_op->vn_getattr) return NGS_NOT_IMPLEMENTED;

    vnode_attrs_t attrs;
    auto status = v->v_op->vn_getattr(v, &attrs, cred);
    if (status != NGS_OK) return status;

    // Only the first matching class counts, even if a later one allows more.
    uint32_t granted = attrs.va_perms;
    if (cred->uid != attrs.va_uid) {
        granted <<= cred->gid == attrs.va_gid ? 3 : 6;
    }

    return (granted & mode) == mode ? NGS_OK : NGS_ACCESS_DENIED;
}

static ngstatus_t vfs_attach(vfs_t *vfs, vnode_t *tgt) {
    scoped_spinlock_irqsr(&vfs_spinlock);

    if (tgt->v_vfsmountedhere) return NGS_BUSY;

    // The mount keeps this reference for as long as it covers the vnode.
    vnode_get(tgt);
    vfs->vfs_vnodecovered = tgt;
    tgt->v_vfsmountedhere = vfs;
    return NGS_OK;
}

static ngstatus_t vfs_detach(vfs_t *vfs) {
    scoped_spinlock_irqsr(&vfs_spinlock);

    // One reference is the mount's, and the other is vfs_unmount's caller's.
    if (__atomic_load_n(&vfs->vfs_refcount, __ATOMIC_ACQUIRE) != 2) {
        return NGS_BUSY;
    }

    vfs->vfs_vnodecovered->v_vfsmountedhere = nullptr;
    return NGS_OK;
}

ngstatus_t vfs_mount(const char *type, vnode_t *tgt,
                     const vfs_source_t *source, const cred_t *cred) {
    if (!type || !tgt || !source || !cred) return NGS_INVALID_PARAMETER;
    if (!strisvalid(type, VFS_FSTYPE_NAME_SIZE)) return NGS_INVALID_PARAMETER;
    if (tgt->v_type != VNODE_DIRECTORY) return NGS_NOT_A_DIRECTORY;
    if (!vfs_is_privileged(cred)) return NGS_ACCESS_DENIED;

    auto fstype = vfs_find_fs(type);
    if (!fstype) return NGS_NOT_FOUND;

    auto ops = fstype->ops;
    if (!ops->vfs_mount || !ops->vfs_unmount || !ops->vfs_root) {
        return NGS_NOT_IMPLEMENTED;
    }

    auto keep = false;

    void *physical;
    auto status = pmm_alloc_bytes(sizeof(vfs_t), &physical);
    if (status != NGS_OK) return status;
    defer { if (!keep) pmm_free_bytes(physical, sizeof(vfs_t)); }

    vfs_t *vfs = hhdmptr(physical);
    *vfs = (vfs_t) { .vfs_op = ops };

    status = ops->vfs_mount(vfs, source);
    if (status != NGS_OK) return status;
    defer { if (!keep) ops->vfs_unmount(vfs); }

    status = ops->vfs_root(vfs, &vfs->vfs_rootvnode);
    if (status != NGS_OK) return status;
    defer { if (!keep) vnode_put(vfs->vfs_rootvnode); }

    status = vfs_attach(vfs, tgt);
    if (status != NGS_OK) return status;

    keep = true;
    return NGS_OK;
}

static bool vfs_is_mount_root(const vnode_t *v) {
    return v->v_vfsparent && v->v_vfsparent->vfs_rootvnode == v;
}

ngstatus_t vfs_unmount(vnode_t *root, const cred_t *cred) {
    if (!root || !cred || !vfs_is_mount_root(root)) {
        return NGS_INVALID_PARAMETER;
    }
    if (!vfs_is_privileged(cred)) return NGS_ACCESS_DENIED;

    auto vfs = root->v_vfsparent;
    if (vfs->vfs_op->vfs_sync) {
        auto status = vfs->vfs_op->vfs_sync(vfs);
        if (status != NGS_OK) return status;
    }

    auto status = vfs_detach(vfs);
    if (status != NGS_OK) return status;

    vnode_put(root);
    vnode_put(vfs->vfs_rootvnode);
    vnode_put(vfs->vfs_vnodecovered);

    vfs->vfs_op->vfs_unmount(vfs);
    pmm_free_bytes(physptr(vfs), sizeof(vfs_t));
    return NGS_OK;
}

static vnode_t *vfs_get_mounted_root(vnode_t *v) {
    scoped_spinlock_irqsr(&vfs_spinlock);

    if (!v->v_vfsmountedhere) return nullptr;

    auto root = v->v_vfsmountedhere->vfs_rootvnode;
    vnode_get(root);
    return root;
}

// Takes over the reference on v, and returns one on the result.
static vnode_t *vfs_cross_mounts(vnode_t *v) {
    for (;;) {
        auto root = vfs_get_mounted_root(v);
        if (!root) return v;

        vnode_put(v);
        v = root;
    }
}

// The result has no reference of its own: the one on v keeps it alive.
static vnode_t *vfs_leave_mounts(vnode_t *v) {
    while (vfs_is_mount_root(v)) v = v->v_vfsparent->vfs_vnodecovered;
    return v;
}

static ngstatus_t vfs_lookup_step(vnode_t *dir, const char *name,
                                  const cred_t *cred, vnode_t **out) {
    if (dir->v_type != VNODE_DIRECTORY) return NGS_NOT_A_DIRECTORY;

    auto status = vfs_access(dir, S_IXUSR, cred);
    if (status != NGS_OK) return status;

    if (!strcmp(name, "..")) {
        auto covered = vfs_leave_mounts(dir);
        if (covered == vn_root) {
            vnode_get(dir);
            *out = dir;
            return NGS_OK;
        }

        dir = covered;
    }

    if (!dir->v_op->vn_lookup) return NGS_NOT_IMPLEMENTED;

    vnode_t *next;
    status = dir->v_op->vn_lookup(dir, name, &next, cred);
    if (status != NGS_OK) return status;

    *out = vfs_cross_mounts(next);
    return NGS_OK;
}

static ngstatus_t vfs_readlink(vnode_t *link, char *out_target, size_t size,
                               const cred_t *cred) {
    if (!link->v_op->vn_readlink) return NGS_NOT_IMPLEMENTED;

    iovec_t vec = { out_target, size };
    iop_t   iop = { .vec = &vec, .veccnt = 1, .remaining = size };
    auto status = link->v_op->vn_readlink(link, &iop, cred);
    if (status != NGS_OK) return status;

    out_target[size - iop.remaining] = '\0';
    return out_target[0] ? NGS_OK : NGS_NOT_FOUND;
}

// Replaces the link's name in the path with its target.
static ngstatus_t vfs_walk_follow(vfs_walk_t *walk, vnode_t *link,
                                  const cred_t *cred) {
    if (walk->symlinks == VFS_SYMLINKS_MAX) return NGS_TOO_MANY_LINKS;
    if (!link->v_op->vn_getattr) return NGS_NOT_IMPLEMENTED;

    vnode_attrs_t attrs;
    auto status = link->v_op->vn_getattr(link, &attrs, cred);
    if (status != NGS_OK) return status;

    auto keep      = false;
    auto rest_size = strlen(walk->rest) + 1;
    auto size      = attrs.va_size + 1 + rest_size;

    void *physical;
    status = pmm_alloc_bytes(size, &physical);
    if (status != NGS_OK) return status;
    defer { if (!keep) pmm_free_bytes(physical, size); }

    char *path = hhdmptr(physical);
    status = vfs_readlink(link, path, attrs.va_size, cred);
    if (status != NGS_OK) return status;

    auto length = strlen(path);
    path[length] = VFS_PATH_SEPARATOR;
    memcpy(path + length + 1, walk->rest, rest_size);

    if (path[0] == VFS_PATH_SEPARATOR) {
        vnode_put(walk->node);
        vnode_get(vn_root);
        walk->node = vfs_cross_mounts(vn_root);
    }

    pmm_free_bytes(physptr(walk->path), walk->path_size);
    walk->path      = path;
    walk->path_size = size;
    walk->rest      = path;
    walk->symlinks++;

    keep = true;
    return NGS_OK;
}

static bool vfs_walk_is_done(const vfs_walk_t *walk) {
    auto rest = walk->rest;
    while (*rest == VFS_PATH_SEPARATOR) rest++;
    return !*rest;
}

static ngstatus_t vfs_walk_next(vfs_walk_t *walk, int flags,
                                const cred_t *cred) {
    auto name = strtok_r(nullptr, VFS_PATH_SEPARATOR_STR, &walk->rest);

    vnode_t *next;
    auto status = vfs_lookup_step(walk->node, name, cred, &next);
    if (status != NGS_OK) return status;

    auto nofollow = (flags & VFS_LOOKUP_NOFOLLOW) && vfs_walk_is_done(walk);
    if (next->v_type == VNODE_SYMLINK && !nofollow) {
        defer { vnode_put(next); }
        return vfs_walk_follow(walk, next, cred);
    }

    vnode_put(walk->node);
    walk->node = next;
    return NGS_OK;
}

ngstatus_t vfs_lookup(vnode_t *parent, const char *path, int flags,
                      const cred_t *cred, vnode_t **out) {
    if (!path || !cred || !out) return NGS_INVALID_PARAMETER;
    if (path[0] == VFS_PATH_SEPARATOR) parent = vn_root;
    if (!parent) return NGS_INVALID_PARAMETER;
    if (parent->v_type != VNODE_DIRECTORY) return NGS_NOT_A_DIRECTORY;
    if (!path[0]) return NGS_NOT_FOUND;

    auto copy = strdup(path);
    if (!copy) return NGS_FAILURE;

    vfs_walk_t walk = {
        .path      = copy,
        .path_size = strlen(path) + 1,
        .rest      = copy,
    };
    defer { pmm_free_bytes(physptr(walk.path), walk.path_size); }

    vnode_get(parent);
    walk.node = vfs_cross_mounts(parent);

    while (!vfs_walk_is_done(&walk)) {
        auto status = vfs_walk_next(&walk, flags, cred);
        if (status != NGS_OK) {
            vnode_put(walk.node);
            return status;
        }
    }

    *out = walk.node;
    return NGS_OK;
}

static ngstatus_t vfs_check_open(vnode_t *vn, int flags, const cred_t *cred) {
    uint16_t mode;
    switch (flags & O_ACCMODE) {
        case O_RDONLY: mode = S_IRUSR; break;
        case O_WRONLY: mode = S_IWUSR; break;
        case O_RDWR:   mode = S_IRUSR | S_IWUSR; break;
        default:       return NGS_INVALID_PARAMETER;
    }

    // Lookup only returns a symbolic link with O_NOFOLLOW.
    if (vn->v_type == VNODE_SYMLINK) return NGS_TOO_MANY_LINKS;

    auto is_directory = vn->v_type == VNODE_DIRECTORY;
    if ((flags & O_DIRECTORY) && !is_directory) return NGS_NOT_A_DIRECTORY;
    if ((mode & S_IWUSR) && is_directory) return NGS_IS_A_DIRECTORY;

    return vfs_access(vn, mode, cred);
}

ngstatus_t vfs_open(vnode_t *parent, const char *path, int flags,
                    const cred_t *cred, vnode_t **out) {
    if (!out) return NGS_INVALID_PARAMETER;
    if (flags & (O_CREAT | O_TRUNC)) return NGS_NOT_IMPLEMENTED;

    auto keep         = false;
    auto lookup_flags = flags & O_NOFOLLOW ? VFS_LOOKUP_NOFOLLOW : 0;

    vnode_t *vn;
    auto status = vfs_lookup(parent, path, lookup_flags, cred, &vn);
    if (status != NGS_OK) return status;
    defer { if (!keep) vnode_put(vn); }

    status = vfs_check_open(vn, flags, cred);
    if (status != NGS_OK) return status;

    if (vn->v_op->vn_open) {
        status = vn->v_op->vn_open(vn, flags, cred);
        if (status != NGS_OK) return status;
    }

    keep = true;
    *out = vn;
    return NGS_OK;
}
