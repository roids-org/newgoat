#include <limine.h>
#include <ng/abort.h>
#include <ng/arch.h>
#include <ng/date.h>
#include <ng/dev/acpi.h>
#include <ng/dev/vt/vt.h>
#include <ng/limine.h>
#include <ng/log.h>
#include <ng/mm/baseops.h>
#include <ng/mm/pmm.h>
#include <ng/mm.h>
#include <ng/module.h>
#include <ng/mp.h>
#include <ng/status.h>
#include <ng/sec/rng.h>
#include <ng/sec/rng_epool.h>
#include <ng/time.h>
#include <ng/trap.h>
#include <ng/vfs.h>
#include <printf.h>
#include <stdint.h>

#define KLOG_COMPONENT "k/main"

#define KINIT(name, call) do { \
    ngstatus_t status = (call); \
    if (status != NGS_OK) \
        kabort("Couldn't initialize " name ": %s", ngstatus_string(status)); \
} while (0)

[[gnu::used, gnu::section(".limine_requests")]]
static volatile uint64_t limine_base_revision[] = LIMINE_BASE_REVISION(6);

[[gnu::used, gnu::section(".limine_requests_start")]]
static volatile uint64_t limine_requests_start_marker[] =
    LIMINE_REQUESTS_START_MARKER;

[[gnu::used, gnu::section(".limine_requests_end")]]
static volatile uint64_t limine_requests_end_marker[] =
    LIMINE_REQUESTS_END_MARKER;

static void vfs_test() {
    const void *base = nullptr;
    size_t      size = 0;
    for (size_t i = 0; i < limine_boot_file_count(); i++) {
        limine_boot_file_t file;
        if (limine_boot_file(i, &file) != NGS_OK || file.size < 6) continue;

        if (!memcmp(file.address, "070701", 6) ||
            !memcmp(file.address, "070702", 6)) {
            base = file.address;
            size = file.size;
            break;
        }
    }

    if (!base) {
        klwarn("VFS test: no ramdisk");
        return;
    }

    vfs_source_t source = { .type = VFS_SOURCE_MEMORY,
                            .memory = { base, size } };
    auto status = vfs_mount("cpio", vn_root, &source, cred_kern);
    if (status != NGS_OK) {
        klerrr("VFS test: couldn't mount the ramdisk: %s",
               ngstatus_string(status));
        return;
    }

    vnode_t *vn;
    status = vfs_open(vn_root, "/etc/hello.txt", O_RDONLY, cred_kern, &vn);
    if (status != NGS_OK) {
        klerrr("VFS test: couldn't open /etc/hello.txt: %s",
               ngstatus_string(status));
        return;
    }

    vnode_attrs_t attrs;
    status = vn->v_op->vn_getattr(vn, &attrs, cred_kern);
    if (status != NGS_OK) {
        klerrr("VFS test: couldn't get the attributes: %s",
               ngstatus_string(status));
        vnode_put(vn);
        return;
    }

    void *physical;
    status = pmm_alloc_bytes(attrs.va_size + 1, &physical);
    if (status != NGS_OK) {
        klerrr("VFS test: couldn't allocate %zu bytes: %s", attrs.va_size + 1,
               ngstatus_string(status));
        vnode_put(vn);
        return;
    }

    char *text = hhdmptr(physical);
    memset(text, 0, attrs.va_size + 1);

    iovec_t vec = { text, attrs.va_size };
    iop_t iop = { .vec = &vec, .veccnt = 1, .remaining = vec.length };
    status = vn->v_op->vn_rdwr(vn, &iop, 0, cred_kern);

    if (status != NGS_OK) {
        klerrr("VFS test: couldn't read /etc/hello.txt: %s",
               ngstatus_string(status));
    } else {
        klinfo("VFS test: /etc/hello.txt contains '%s'", text);
    }

    pmm_free_bytes(physical, attrs.va_size + 1);
    vnode_put(vn);
}

void kmain() {
    if (LIMINE_BASE_REVISION_SUPPORTED(limine_base_revision) == false) {
        while (1);
    }

    vt_init();

    klinfo("Newgoat 0.0-milestone4. Copyright (C) Roids contributors :)");

    KINIT("memory management", mm_init());
    KINIT("ACPI", acpi_init());
    KINIT("interrupt controller", arch_irq_init());
    KINIT("MP manager", mp_init());
    KINIT("time", time_init());

    auto date_status = date_init();
    if (date_status != NGS_OK) {
        klwarn("Couldn't initialize the date: %s",
               ngstatus_string(date_status));
    }

    KINIT("secondary HARTs", mp_bringup_harts());

    rng_init();
    vfs_init();

    KINIT("module manager", module_init());

    vfs_test();

    klinfo("We have nothing to do.");

    trap_enable();
    for (;;) arch_halt();
}
