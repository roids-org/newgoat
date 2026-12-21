#include <limine.h>
#include <ng/exec.h>
#include <ng/exec/elf.h>
#include <ng/kimage.h>
#include <ng/status.h>
#include <stdint.h>

[[gnu::used, gnu::section(".limine_requests")]]
static volatile struct limine_executable_file_request executable_file_request = {
    .id = LIMINE_EXECUTABLE_FILE_REQUEST_ID,
    .revision = 0,
};

[[gnu::used, gnu::section(".limine_requests")]]
static volatile struct limine_executable_address_request executable_address_request = {
    .id = LIMINE_EXECUTABLE_ADDRESS_REQUEST_ID,
    .revision = 0,
};

static kimage_t kimage;
static bool     kimage_ready;

ngstatus_t kimage_init() {
    if (kimage_ready) return NGS_OK;

    auto file_response    = executable_file_request.response;
    auto address_response = executable_address_request.response;
    if (!file_response || !file_response->executable_file || !address_response) return NGS_EXPECTATION_FAILED;

    auto file = file_response->executable_file;

    exec_ftype type;
    auto status = elf_gettype(file->address, file->size, &type);
    if (status != NGS_OK) return status;
    if (type != EXEC_KERNEL) return NGS_EXEC_UNSUPPORTED_FMT;

    if ((status = elf_image_open(file->address, file->size, &kimage.elf)) != NGS_OK) return status;

    kimage.vbase = address_response->virtual_base;
    kimage.pbase = address_response->physical_base;
    kimage_ready = true;
    return NGS_OK;
}

const kimage_t *kimage_get() {
    return kimage_ready ? &kimage : nullptr;
}

ngstatus_t kimage_find_symbol(uintptr_t address, const char **out_name, uintptr_t *out_offset) {
    if (!out_name || !out_offset) return NGS_INVALID_PARAMETER;
    if (!kimage_ready) return NGS_NOT_INITIALIZED;

    // An unsized symbol reaches up to the next one, so it would otherwise claim any address above the kernel.
    if (address < kimage.elf.vmin || address - kimage.elf.vmin >= kimage.elf.span) return NGS_NOT_FOUND;

    return elf_image_find_symbol(&kimage.elf, address, out_name, out_offset);
}
