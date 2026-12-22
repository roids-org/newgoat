#pragma once

#include <ng/date.h>
#include <ng/status.h>
#include <ng/util/iop.h>
#include <ng/util/cred.h>
#include <stddef.h>
#include <stdint.h>

// Based on Sun Solaris's vnode model.

#define VFS_PATH_SEPARATOR     '/'
#define VFS_PATH_SEPARATOR_STR "/"

#define VFS_FSTYPE_NAME_SIZE 16

// POSIX mode flags
#define S_ISUID 0o4000
#define S_ISGID 0o2000
#define S_ISVTX 0o1000

#define S_IRWXU 0o0700
#define S_IRUSR 0o0400
#define S_IWUSR 0o0200
#define S_IXUSR 0o0100

#define S_IRWXG 0o0070
#define S_IRGRP 0o0040
#define S_IWGRP 0o0020
#define S_IXGRP 0o0010

#define S_IRWXO 0o0007
#define S_IROTH 0o0004
#define S_IWOTH 0o0002
#define S_IXOTH 0o0001

// POSIX open flags, with FreeBSD's values
#define O_RDONLY    0x0
#define O_WRONLY    0x1
#define O_RDWR      0x2
#define O_ACCMODE   0x3

#define O_NONBLOCK  0x4
#define O_APPEND    0x8
#define O_NOFOLLOW  0x100
#define O_CREAT     0x200
#define O_TRUNC     0x400
#define O_EXCL      0x800
#define O_NOCTTY    0x8000
#define O_DIRECTORY 0x2'0000
#define O_CLOEXEC   0x10'0000

// Don't follow the path's last component if it's a symbolic link.
#define VFS_LOOKUP_NOFOLLOW 0x1

struct vnode;
struct vnops;
struct vfs;
struct vfsops;

typedef struct vfs {
    struct vfs    *vfs_next;
    struct vfsops *vfs_op;
    struct vnode  *vfs_vnodecovered;
    struct vnode  *vfs_rootvnode;
    uint64_t       vfs_refcount; // references to the file system's vnodes
    int            vfs_flag;
    int            vfs_bsize;
    void          *vfs_pdata;
} vfs_t;

typedef struct vfs_fileid {
    uint16_t length;
    char     data[1]; // variable length
} vfs_fileid_t;

typedef struct statfs {
    uint64_t f_type;
    uint64_t f_blksize;
    uint64_t f_blks;
    uint64_t f_blks_free;
    uint64_t f_blks_available;
    uint64_t f_inos;
    uint64_t f_inos_free;
    uint64_t f_fsid;
} statfs_t;

typedef enum vfs_source_type {
    VFS_SOURCE_NONE,
    VFS_SOURCE_MEMORY,
    VFS_SOURCE_BLOCKDEV,
} vfs_source_type_t;

// Where a mounted file system reads its data from. File systems reject the
// types they can't use.
typedef struct vfs_source {
    vfs_source_type_t type;
    union {
        struct {
            const void *address;
            size_t      size;
        } memory;

        struct vnode *blockdev;
    };
} vfs_source_t;

typedef struct vfsops {
    ngstatus_t (*vfs_mount)(vfs_t *vfs, const vfs_source_t *source);
    void       (*vfs_unmount)(vfs_t *vfs);
    ngstatus_t (*vfs_root)(vfs_t *vfs, struct vnode **out);
    ngstatus_t (*vfs_statfs)(vfs_t *vfs, statfs_t *out);
    ngstatus_t (*vfs_sync)(vfs_t *vfs);
    ngstatus_t (*vfs_fid)(vfs_t *vfs, struct vnode *v, vfs_fileid_t *out);
    ngstatus_t (*vfs_vget)(vfs_t *vfs, vfs_fileid_t *fid, struct vnode **out);
} vfsops_t;

typedef enum vnode_type {
    VNODE_NONE,
    VNODE_REGULAR,
    VNODE_DIRECTORY,
    VNODE_BLKDEV,
    VNODE_CHRDEV,
    VNODE_SYMLINK,
    VNODE_SOCKET,
    VNODE_BAD
} vnode_type_t;

typedef struct vnode {
    vnode_type_t  v_type;
    uint64_t      v_flags;
    uint64_t      v_refcount;
    vfs_t        *v_vfsmountedhere;
    struct vnops *v_op;
    struct vfs   *v_vfsparent;
    void         *vn_pdata;

    //uint64_t v_shlockc; /* # of shared locks */
    //uint64_t v_exlockc; /* # of exclusive locks */
    /*
    union {
        struct socket *v_Socket;
    };
    */
} vnode_t;

typedef struct vfs_dirent {
    uint64_t ino;
    uint16_t reclen;
    uint8_t  type;
    char     name[];
} vfs_dirent_t;

static inline size_t vfs_dirent_size(size_t name_length) {
    return (offsetof(vfs_dirent_t, name) + name_length + 1 + 7) & ~(size_t)7;
}

// TODO: move this somewhere else.

typedef struct vnode_attrs {
    vnode_type_t va_type;
    uint16_t     va_perms;
    uint32_t     va_uid;
    uint32_t     va_gid;
    int64_t      va_fsid;
    int64_t      va_ino;
    uint32_t     va_nlink;
    size_t       va_size;
    long         va_prefblocksize;
    long         va_blocks;    /* space used */
    date_ns_t    va_lastaccess_time;
    date_ns_t    va_lastmod_time;
    date_ns_t    va_lastchg_time;
    //dev_t va_rdev; useless
} vnode_attrs_t;

/**
 * @brief Operations a file system implements on its vnodes.
 *
 * A null operation makes the VFS return NGS_NOT_IMPLEMENTED.
 */
struct vnops {
    /**
     * @brief Runs any open-time work for an already looked-up vnode, such as
     *        starting a device.
     * @param v     The vnode being opened.
     * @param flags The open() flags.
     * @param cred  The opener's credentials.
     */
    ngstatus_t (*vn_open)(
        vnode_t      *v,
        int           flags,
        const cred_t *cred
    );

    /**
     * @brief Undoes what vn_open did, when an open of the vnode is closed.
     * @param v     The vnode being closed.
     * @param flags The flags the vnode was opened with.
     * @param cred  The closer's credentials.
     */
    ngstatus_t (*vn_close)(
        vnode_t      *v,
        int           flags,
        const cred_t *cred
    );

    /**
     * @brief Reads or writes bytes at the offset given by iop.
     * @param v     The vnode to read from or write to.
     * @param iop   The I/O request; advanced past the bytes transferred.
     * @param flags The I/O flags.
     * @param cred  The caller's credentials.
     */
    ngstatus_t (*vn_rdwr)(
        vnode_t      *v,
        iop_t        *iop,
        uint64_t      flags,
        const cred_t *cred
    );
    /**
     * @brief Performs a device-specific control command.
     * @param v     The vnode to control.
     * @param com   The command.
     * @param data  The command's argument.
     * @param flags The flags the vnode was opened with.
     * @param cred  The caller's credentials.
     */
    ngstatus_t (*vn_ioctl)(
        vnode_t      *v,
        uint64_t      com,
        void         *data,
        uint64_t      flags,
        const cred_t *cred
    );

    /** @brief Tells whether the vnode is ready for reading or writing. */
    ngstatus_t (*vn_select)();

    /**
     * @brief Gets the vnode's attributes.
     * @param v     The vnode.
     * @param attrs Filled with the attributes.
     * @param cred  The caller's credentials.
     */
    ngstatus_t (*vn_getattr)(
        vnode_t       *v,
        vnode_attrs_t *attrs,
        const cred_t  *cred
    );

    /** @brief Sets the vnode's mode, owner, size or times. */
    ngstatus_t (*vn_setattr)();

    /**
     * @brief Checks whether the credentials may access the vnode.
     * @param v    The vnode.
     * @param mode The access to check, as S_IRUSR, S_IWUSR and S_IXUSR bits.
     * @param cred The credentials to check, never root's or the kernel's.
     * @return NGS_ACCESS_DENIED if access is denied.
     */
    ngstatus_t (*vn_access)(
        vnode_t      *v,
        uint16_t      mode,
        const cred_t *cred
    );

    /**
     * @brief Looks up a single name in a directory.
     * @param v    The directory.
     * @param name The name, without separators.
     * @param out  Set to the found vnode, with a reference the caller must
     *             drop.
     * @param cred The caller's credentials.
     * @return NGS_NOT_FOUND if the directory has no such name.
     */
    ngstatus_t (*vn_lookup)(
        vnode_t      *v,
        const char   *name,
        vnode_t     **out,
        const cred_t *cred
    );

    /** @brief Creates a file in a directory. */
    ngstatus_t (*vn_create)();
    /** @brief Removes a file from a directory. */
    ngstatus_t (*vn_remove)();
    /** @brief Adds a hard link to a vnode in a directory. */
    ngstatus_t (*vn_link)();
    /** @brief Renames a file, possibly into another directory. */
    ngstatus_t (*vn_rename)();
    /** @brief Creates a directory in a directory. */
    ngstatus_t (*vn_mkdir)();
    /** @brief Removes an empty directory from a directory. */
    ngstatus_t (*vn_rmdir)();

    /**
     * @brief Reads directory entries in a file system independent format.
     * @param v    The directory.
     * @param iop  The I/O request
     * @param cred The caller's credentials.
     */
    ngstatus_t (*vn_readdir)(
        vnode_t      *v,
        iop_t        *iop,
        const cred_t *cred
    );

    /** @brief Creates a symbolic link in a directory. */
    ngstatus_t (*vn_symlink)();
    /**
     * @brief Reads a symbolic link's target, whose length is va_size.
     * @param v    The symbolic link.
     * @param iop  The I/O request; advanced past the bytes read.
     * @param cred The caller's credentials.
     */
    ngstatus_t (*vn_readlink)(
        vnode_t      *v,
        iop_t        *iop,
        const cred_t *cred
    );
    /** @brief Writes the vnode's cached data out, and waits until it's done. */
    ngstatus_t (*vn_fsync)();
    /**
     * @brief Tells the file system the vnode's last reference is gone, so it
     *        may free or cache it.
     * @param v The vnode.
     */
    ngstatus_t (*vn_inactive)(vnode_t *v);
};

typedef struct vfs_fstype {
    char               name[VFS_FSTYPE_NAME_SIZE];
    vfsops_t          *ops;
    struct vfs_fstype *prev;
    struct vfs_fstype *next;
} vfs_fstype_t;

extern vnode_t *vn_root;

void vfs_init();

void vfs_register_fs(vfs_fstype_t *type);
void vfs_unregister_fs(vfs_fstype_t *type);

ngstatus_t vfs_mount(const char *type, vnode_t *tgt,
                     const vfs_source_t *source, const cred_t *cred);

/**
 * @brief Unmounts a file system.
 * @param root The mounted file system's root. The caller's reference is dropped
 *             on success.
 * @param cred The caller's credentials.
 * @return NGS_BUSY if any other reference to the file system's vnodes remains.
 */
ngstatus_t vfs_unmount(vnode_t *root, const cred_t *cred);

// File systems must hand out their vnodes with vnode_get, as it also counts the
// references that keep them mounted.
void vnode_get(vnode_t *v);
void vnode_put(vnode_t *v);

/**
 * @brief Checks whether the credentials may access the vnode.
 * @param v    The vnode.
 * @param mode The access to check, as S_IRUSR, S_IWUSR and S_IXUSR bits.
 * @param cred The credentials to check.
 * @return NGS_ACCESS_DENIED if access is denied.
 */
ngstatus_t vfs_access(vnode_t *v, uint16_t mode, const cred_t *cred);

ngstatus_t vfs_lookup(vnode_t *parent, const char *path, int flags,
                      const cred_t *cred, vnode_t **out);

ngstatus_t vfs_open(vnode_t *parent, const char *path, int flags,
                    const cred_t *cred, vnode_t **out);
