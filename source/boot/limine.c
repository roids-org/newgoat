#include <limine.h>
#include <ng/module.h>
#include <ng/status.h>
#include <stddef.h>

[[gnu::used, gnu::section(".limine_requests")]]
static volatile struct limine_module_request module_request = {
    .id = LIMINE_MODULE_REQUEST_ID,
    .revision = 0,
};

size_t module_boot_file_count() {
    auto response = module_request.response;
    return response ? response->module_count : 0;
}

ngstatus_t module_boot_file(size_t index, module_boot_file_t *out) {
    if (!out) return NGS_INVALID_PARAMETER;
    if (index >= module_boot_file_count()) return NGS_NOT_FOUND;

    auto file = module_request.response->modules[index];
    *out = (module_boot_file_t) {
        .address = file->address,
        .size    = file->size,
        .path    = file->path ? file->path : "(unknown)",
    };
    return NGS_OK;
}
