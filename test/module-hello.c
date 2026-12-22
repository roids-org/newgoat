#include <ng/log.h>
#include <ng/module.h>
#include <ng/status.h>
#include <stdcountof.h>

#define KLOG_COMPONENT "m/module-hello"

static const char *const hello_dependencies[] = { NGMODULE_KERNEL_NAME };

static ngstatus_t hello_init() {
    klinfo("Hello from a dynamic kernel module!");
    return NGS_OK;
}

static void hello_dispose() {
    klinfo("Goodbye from a dynamic kernel module!");
}

NG_MODULE_DESC(hello_module) = {
    .magic            = NGMODULE_DESC_MAGIC,
    .name             = "module-hello",
    .description      = "Test module that says hello",
    .dependencies     = hello_dependencies,
    .dependency_count = countof(hello_dependencies),
    .init             = hello_init,
    .dispose          = hello_dispose,
};
