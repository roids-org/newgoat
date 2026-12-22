#include <ng/mm/baseops.h>
#include <ng/mm/pmm.h>
#include <ng/module.h>
#include <ng/util/string.h>
#include <ng/vfs.h>
#include <stdcountof.h>
#include <stddefer.h>
#include <stddef.h>
#include <stdint.h>

#define CPIO_HEADER_SIZE 110
#define CPIO_TRAILER     "TRAILER!!!"

#define CPIO_TYPE_MASK      0o170000
#define CPIO_TYPE_REGULAR   0o100000
#define CPIO_TYPE_DIRECTORY 0o040000
#define CPIO_TYPE_SYMLINK   0o120000

typedef struct cpio_node {
    vnode_t       vnode;
    vnode_attrs_t attrs;

    // Names point into the archive and aren't 0-terminated.
    const char *name;
    size_t      name_length;

    const uint8_t *data;

    struct cpio_node *parent;
    struct cpio_node *child;
    struct cpio_node *sibling;
    struct cpio_node *next;
} cpio_node_t;

typedef struct cpio_entry {
    uint32_t       ino;
    uint32_t       mode;
    uint32_t       uid;
    uint32_t       gid;
    uint32_t       nlink;
    uint32_t       mtime;
    uint32_t       size;
    const char    *path;
    const uint8_t *data;
} cpio_entry_t;

typedef struct cpio_mount {
    vfs_t       *vfs;
    cpio_node_t *root;
    cpio_node_t *all;
} cpio_mount_t;

static struct vnops cpio_vnops;

static size_t cpio_align4(size_t n) {
    return (n + 3) & ~(size_t)3;
}

static bool cpio_hex(const char *s, uint32_t *out) {
    uint32_t value = 0;
    for (size_t i = 0; i < 8; i++) {
        auto c = s[i];
        uint32_t digit;
        if (c >= '0' && c <= '9') digit = c - '0';
        else if (c >= 'a' && c <= 'f') digit = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F') digit = c - 'A' + 10;
        else return false;
        value = value << 4 | digit;
    }

    *out = value;
    return true;
}

static ngstatus_t cpio_alloc(size_t size, void **out) {
    void *physical;
    auto status = pmm_alloc_bytes(size, &physical);
    if (status != NGS_OK) return status;

    *out = hhdmptr(physical);
    memset(*out, 0, size);
    return NGS_OK;
}

static ngstatus_t cpio_node_new(cpio_mount_t *mount, cpio_node_t *parent,
                                const char *name, size_t name_length,
                                cpio_node_t **out) {
    cpio_node_t *node;
    auto status = cpio_alloc(sizeof(cpio_node_t), (void **)&node);
    if (status != NGS_OK) return status;

    node->vnode = (vnode_t) {
        .v_type      = VNODE_DIRECTORY,
        .v_refcount  = 1,
        .v_op        = &cpio_vnops,
        .v_vfsparent = mount->vfs,
        .vn_pdata    = node,
    };
    node->attrs = (vnode_attrs_t) {
        .va_type          = VNODE_DIRECTORY,
        .va_perms         = 0o755,
        .va_nlink         = 1,
        .va_prefblocksize = PMM_PAGE_SIZE,
    };
    node->name        = name;
    node->name_length = name_length;
    node->parent      = parent ? parent : node;
    node->next        = mount->all;
    mount->all        = node;

    if (parent) {
        node->sibling = parent->child;
        parent->child = node;
    }

    *out = node;
    return NGS_OK;
}

static void cpio_mount_free(cpio_mount_t *mount) {
    for (auto node = mount->all; node;) {
        auto next = node->next;
        pmm_free_bytes(physptr(node), sizeof(cpio_node_t));
        node = next;
    }

    pmm_free_bytes(physptr(mount), sizeof(cpio_mount_t));
}

static cpio_node_t *cpio_find_child(cpio_node_t *dir, const char *name,
                                    size_t name_length) {
    for (auto child = dir->child; child; child = child->sibling) {
        if (child->name_length == name_length &&
            !memcmp(child->name, name, name_length)) {
            return child;
        }
    }

    return nullptr;
}

static ngstatus_t cpio_parse_entry(const uint8_t *archive, size_t size,
                                   size_t offset, cpio_entry_t *out,
                                   size_t *out_next) {
    // The previous entry's padding may be cut off, which puts offset past size.
    if (offset > size || size - offset < CPIO_HEADER_SIZE) return NGS_CORRUPT;

    auto header = (const char *)archive + offset;
    if (memcmp(header, "070701", 6) && memcmp(header, "070702", 6)) {
        return NGS_CORRUPT;
    }

    uint32_t fields[13];
    for (size_t i = 0; i < countof(fields); i++) {
        if (!cpio_hex(header + 6 + i * 8, &fields[i])) return NGS_CORRUPT;
    }

    uint32_t name_size = fields[11];
    if (!name_size || name_size > size - offset - CPIO_HEADER_SIZE) {
        return NGS_CORRUPT;
    }

    auto path = header + CPIO_HEADER_SIZE;
    if (path[name_size - 1] != '\0') return NGS_CORRUPT;

    auto data_offset = cpio_align4(offset + CPIO_HEADER_SIZE + name_size);
    uint32_t file_size = fields[6];
    if (data_offset > size || file_size > size - data_offset) {
        return NGS_CORRUPT;
    }

    *out = (cpio_entry_t) {
        .ino   = fields[0],
        .mode  = fields[1],
        .uid   = fields[2],
        .gid   = fields[3],
        .nlink = fields[4],
        .mtime = fields[5],
        .size  = file_size,
        .path  = path,
        .data  = archive + data_offset,
    };
    *out_next = cpio_align4(data_offset + file_size);
    return NGS_OK;
}

static void cpio_set_attrs(cpio_node_t *node, const cpio_entry_t *entry,
                           vnode_type_t type) {
    auto time = (date_ns_t) { .seconds = entry->mtime };

    node->vnode.v_type = type;
    node->attrs = (vnode_attrs_t) {
        .va_type            = type,
        .va_perms           = entry->mode & 0o7777,
        .va_uid             = entry->uid,
        .va_gid             = entry->gid,
        .va_ino             = entry->ino,
        .va_nlink           = entry->nlink,
        .va_size            = entry->size,
        .va_prefblocksize   = PMM_PAGE_SIZE,
        .va_blocks          = entry->size,
        .va_lastaccess_time = time,
        .va_lastmod_time    = time,
        .va_lastchg_time    = time,
    };
    node->data = entry->data;
}

// One link of a set carries the data and the others have a size of 0. Which one
// depends on the archiver.
static void cpio_share_hard_links(cpio_mount_t *mount) {
    for (auto node = mount->all; node; node = node->next) {
        if (node->attrs.va_type != VNODE_REGULAR || node->attrs.va_size ||
            node->attrs.va_nlink < 2) {
            continue;
        }

        for (auto other = mount->all; other; other = other->next) {
            if (other->attrs.va_type != VNODE_REGULAR ||
                other->attrs.va_ino != node->attrs.va_ino) {
                continue;
            }
            if (!other->attrs.va_size) continue;

            node->data            = other->data;
            node->attrs.va_size   = other->attrs.va_size;
            node->attrs.va_blocks = other->attrs.va_blocks;
            break;
        }
    }
}

static vnode_type_t cpio_vnode_type(uint32_t mode) {
    switch (mode & CPIO_TYPE_MASK) {
        case CPIO_TYPE_REGULAR:   return VNODE_REGULAR;
        case CPIO_TYPE_DIRECTORY: return VNODE_DIRECTORY;
        case CPIO_TYPE_SYMLINK:   return VNODE_SYMLINK;
        default:                  return VNODE_NONE;
    }
}

static const char *cpio_skip_slashes(const char *path) {
    while (*path == '/') path++;
    return path;
}

static size_t cpio_component_length(const char *path) {
    size_t length = 0;
    while (path[length] && path[length] != '/') length++;
    return length;
}

static ngstatus_t cpio_insert(cpio_mount_t *mount, const cpio_entry_t *entry) {
    auto type = cpio_vnode_type(entry->mode);
    if (type == VNODE_NONE) return NGS_OK;

    auto dir  = mount->root;
    auto path = cpio_skip_slashes(entry->path);

    for (;;) {
        auto length = cpio_component_length(path);
        auto next   = cpio_skip_slashes(path + length);
        auto last   = !*next;

        if (!length || (length == 1 && path[0] == '.')) {
            if (!last) {
                path = next;
                continue;
            }

            if (type != VNODE_DIRECTORY) return NGS_CORRUPT;
            cpio_set_attrs(dir, entry, type);
            return NGS_OK;
        }

        if (length == 2 && path[0] == '.' && path[1] == '.') return NGS_CORRUPT;

        // Only a directory can appear twice: as a parent, then as an entry.
        auto node = cpio_find_child(dir, path, length);
        if (node && (node->attrs.va_type != VNODE_DIRECTORY ||
                     (last && type != VNODE_DIRECTORY))) {
            return NGS_CORRUPT;
        }

        if (!node) {
            auto status = cpio_node_new(mount, dir, path, length, &node);
            if (status != NGS_OK) return status;
        }

        if (last) {
            cpio_set_attrs(node, entry, type);
            return NGS_OK;
        }

        dir  = node;
        path = next;
    }
}

static ngstatus_t cpio_mount(vfs_t *vfs, const vfs_source_t *source) {
    if (!vfs || !source) return NGS_INVALID_PARAMETER;
    if (source->type != VFS_SOURCE_MEMORY) return NGS_UNSUPPORTED;
    if (!source->memory.address) return NGS_INVALID_PARAMETER;

    auto keep = false;

    cpio_mount_t *mount;
    auto status = cpio_alloc(sizeof(cpio_mount_t), (void **)&mount);
    if (status != NGS_OK) return status;
    defer { if (!keep) cpio_mount_free(mount); }

    mount->vfs = vfs;

    status = cpio_node_new(mount, nullptr, "", 0, &mount->root);
    if (status != NGS_OK) return status;

    const uint8_t *archive = source->memory.address;
    for (size_t offset = 0;;) {
        cpio_entry_t entry;
        status = cpio_parse_entry(archive, source->memory.size, offset, &entry,
                                  &offset);
        if (status != NGS_OK) return status;
        if (!strcmp(entry.path, CPIO_TRAILER)) break;

        status = cpio_insert(mount, &entry);
        if (status != NGS_OK) return status;
    }

    cpio_share_hard_links(mount);

    keep = true;
    vfs->vfs_pdata = mount;
    return NGS_OK;
}

static void cpio_unmount(vfs_t *vfs) {
    cpio_mount_free(vfs->vfs_pdata);
}

static ngstatus_t cpio_root(vfs_t *vfs, vnode_t **out) {
    if (!vfs || !vfs->vfs_pdata || !out) return NGS_INVALID_PARAMETER;

    cpio_mount_t *mount = vfs->vfs_pdata;
    vnode_get(&mount->root->vnode);
    *out = &mount->root->vnode;
    return NGS_OK;
}

static ngstatus_t cpio_lookup(vnode_t *v, const char *name, vnode_t **out,
                              const cred_t *) {
    cpio_node_t *dir = v->vn_pdata;
    cpio_node_t *node;

    if (!strcmp(name, ".")) node = dir;
    else if (!strcmp(name, "..")) node = dir->parent;
    else node = cpio_find_child(dir, name, strlen(name));

    if (!node) return NGS_NOT_FOUND;

    vnode_get(&node->vnode);
    *out = &node->vnode;
    return NGS_OK;
}

static ngstatus_t cpio_getattr(vnode_t *v, vnode_attrs_t *attrs,
                               const cred_t *) {
    cpio_node_t *node = v->vn_pdata;
    *attrs = node->attrs;
    return NGS_OK;
}

// Copies into the buffers after the part already filled, and moves remaining
// but not off.
static void cpio_iop_copy(iop_t *iop, const void *src, size_t count) {
    size_t total = 0;
    for (size_t i = 0; i < iop->veccnt; i++) total += iop->vec[i].length;
    size_t skip = total - iop->remaining;

    size_t done = 0;
    for (size_t i = 0; i < iop->veccnt && done < count; i++) {
        auto vec = &iop->vec[i];
        if (skip >= vec->length) {
            skip -= vec->length;
            continue;
        }

        size_t chunk = vec->length - skip;
        if (chunk > count - done) chunk = count - done;
        memcpy((uint8_t *)vec->base + skip, (const uint8_t *)src + done, chunk);
        done += chunk;
        skip  = 0;
    }

    iop->remaining -= done;
}

static ngstatus_t cpio_read(const cpio_node_t *node, iop_t *iop) {
    if (iop->userland) return NGS_NOT_IMPLEMENTED;

    auto size = node->attrs.va_size;
    if (iop->off >= size) return NGS_OK;

    size_t count = size - iop->off;
    if (count > iop->remaining) count = iop->remaining;

    cpio_iop_copy(iop, node->data + iop->off, count);
    iop->off += count;
    return NGS_OK;
}

static ngstatus_t cpio_rdwr(vnode_t *v, iop_t *iop, uint64_t, const cred_t *) {
    if (v->v_type == VNODE_DIRECTORY) return NGS_IS_A_DIRECTORY;
    if (v->v_type != VNODE_REGULAR) return NGS_INVALID_PARAMETER;
    if (iop->write) return NGS_ACCESS_DENIED;

    return cpio_read(v->vn_pdata, iop);
}

static ngstatus_t cpio_readlink(vnode_t *v, iop_t *iop, const cred_t *) {
    if (v->v_type != VNODE_SYMLINK) return NGS_INVALID_PARAMETER;
    if (iop->write) return NGS_INVALID_PARAMETER;

    return cpio_read(v->vn_pdata, iop);
}

static void cpio_copy_dirent(iop_t *iop, const cpio_node_t *node,
                             const char *name, size_t name_length) {
    static const uint8_t zeros[8] = {};

    vfs_dirent_t header = {
        .ino    = node->attrs.va_ino,
        .reclen = vfs_dirent_size(name_length),
        .type   = node->attrs.va_type,
    };
    auto padding = header.reclen - offsetof(vfs_dirent_t, name) - name_length;

    cpio_iop_copy(iop, &header, offsetof(vfs_dirent_t, name));
    cpio_iop_copy(iop, name, name_length);
    cpio_iop_copy(iop, zeros, padding);
}

// Entry 0 is ".", entry 1 is "..", and the children follow. iop->off is the
// index of the next entry.
static ngstatus_t cpio_readdir(vnode_t *v, iop_t *iop, const cred_t *) {
    if (v->v_type != VNODE_DIRECTORY) return NGS_NOT_A_DIRECTORY;
    if (iop->write) return NGS_INVALID_PARAMETER;
    if (iop->userland) return NGS_NOT_IMPLEMENTED;

    cpio_node_t *dir = v->vn_pdata;
    auto child = dir->child;
    for (uint64_t i = 2; child && i < iop->off; i++) child = child->sibling;

    for (auto written = false;; written = true) {
        const cpio_node_t *node;
        const char *name;
        size_t name_length;

        if (iop->off == 0) {
            node = dir;
            name = ".";
            name_length = 1;
        } else if (iop->off == 1) {
            node = dir->parent;
            name = "..";
            name_length = 2;
        } else if (child) {
            node = child;
            name = child->name;
            name_length = child->name_length;
        } else {
            return NGS_OK;
        }

        size_t record = vfs_dirent_size(name_length);
        if (record > iop->remaining) {
            return written ? NGS_OK : NGS_INVALID_PARAMETER;
        }

        cpio_copy_dirent(iop, node, name, name_length);
        if (iop->off >= 2) child = child->sibling;
        iop->off++;
    }
}

static struct vnops cpio_vnops = {
    .vn_lookup   = cpio_lookup,
    .vn_getattr  = cpio_getattr,
    .vn_rdwr     = cpio_rdwr,
    .vn_readdir  = cpio_readdir,
    .vn_readlink = cpio_readlink,
};

static vfsops_t cpio_vfsops = {
    .vfs_mount   = cpio_mount,
    .vfs_unmount = cpio_unmount,
    .vfs_root    = cpio_root,
};

static vfs_fstype_t cpio_fstype = {
    .name = "cpio",
    .ops  = &cpio_vfsops,
};

static ngstatus_t cpio_init() {
    vfs_register_fs(&cpio_fstype);
    return NGS_OK;
}

static void cpio_dispose() {
    vfs_unregister_fs(&cpio_fstype);
}

static const char *const cpio_dependencies[] = { NGMODULE_KERNEL_NAME };

static const ngmodule_desc_t cpio_module = {
    .magic            = NGMODULE_DESC_MAGIC,
    .name             = "cpio",
    .description      = "CPIO filesystem driver",
    .dependencies     = cpio_dependencies,
    .dependency_count = countof(cpio_dependencies),
    .init             = cpio_init,
    .dispose          = cpio_dispose,
};

NG_MODULE_BUILTIN(cpio_module);
